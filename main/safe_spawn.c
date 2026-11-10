/*
 * Asterisk -- An open source telephony toolkit.
 *
 * Copyright (C) 2026, Ben Kolodny
 *
 * Ben Kolodny <3232963@gmail.com>
 *
 * See http://www.asterisk.org for more information about
 * the Asterisk project. Please do not directly contact
 * any of the maintainers of this project for assistance;
 * the project provides a web site, mailing lists and IRC
 * channels for your use.
 *
 * This program is free software, distributed under the terms of
 * the GNU General Public License Version 2. See the LICENSE file
 * at the top of the source tree.
 */

/*! \file
 *
 * \brief Opt-in posix_spawn() for starting external programs
 *
 * fork() copies the page tables of the whole Asterisk process while holding
 * its mm lock, which on large processes delays other threads (timing
 * included) for tens of milliseconds.  With the asterisk.conf option
 * use_posix_spawn, ast_safe_system() and the callers of ast_safe_spawn()
 * start their child with posix_spawn() instead (glibc >= 2.34).
 */

/*** MODULEINFO
	<support_level>core</support_level>
 ***/

#include "asterisk.h"

#include <sched.h>
#include <signal.h>
#include <unistd.h>

#include "asterisk/_private.h"
#include "asterisk/app.h"
#include "asterisk/lock.h"
#include "asterisk/logger.h"
#include "asterisk/options.h"
#include "asterisk/utils.h"

#if defined(__linux__) && defined(__GLIBC__) && \
	(__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 34))
/*
 * glibc's posix_spawn() has been clone(CLONE_VM|CLONE_VFORK) based since 2.24,
 * so it does not copy our page tables.  2.34 is required for
 * posix_spawn_file_actions_addclosefrom_np(), needed to close inherited fds
 * the way the fork() paths do.
 */
#define AST_SAFE_SPAWN 1
#include <spawn.h>
#ifdef HAVE_CAP
#include <sys/capability.h>
#include <sys/prctl.h>
#include <linux/securebits.h>
#endif
#endif

/*!
 * \brief Held for reading while a spawn reads Asterisk's environment, and for
 * writing by ast_setenv() and ast_unsetenv()
 *
 * With glibc, setenv() and unsetenv() in another thread can move or rewrite
 * the environ array while it is being read: before 2.41 the old array can be
 * freed, and in any version a new process can miss variables.  A spawn
 * reads the array in this process (posix_spawn() starts the child in our
 * memory), so changes must wait until the child has started.
 */
AST_RWLOCK_DEFINE_STATIC(env_lock);

#ifdef AST_SAFE_SPAWN

extern char **environ;

/*! \brief Set if capabilities could not be restored after a spawn: fork() is used from then on */
static int spawn_disabled;

/*! \brief What spawn_caps_clear() changed, for spawn_caps_restore() */
struct spawn_caps {
#ifdef HAVE_CAP
	/*! The thread's capabilities before the change, NULL if nothing was changed */
	cap_t saved;
	/*! The thread's ambient capabilities before the change, one bit each */
	uint64_t ambient;
#else
	char unused;
#endif
};

#ifdef HAVE_CAP
/*! \brief Capabilities are numbered 0-63 in the kernel ABI and are kept one bit each */
#define SPAWN_MAX_CAPS 64

/*!
 * \internal
 * \brief Clear the calling thread's inheritable (and so ambient) capabilities.
 *
 * The fork() paths (safe_exec_prep() and ast_safe_fork()) drop every
 * capability in the child before execve() (child_cap is the empty set).
 * posix_spawn() cannot do that in the child.
 * Of the capability sets only the inheritable and ambient ones carry into
 * the executed program, and they are per thread on Linux: cap_set_proc()
 * changes the calling thread only.  (This relies on Asterisk not being
 * linked with libpsx, which makes libcap apply changes to all threads.)
 * So the spawning thread clears its own inheritable set for the duration
 * of posix_spawn(), which gives the child the same capabilities after
 * execve() as the fork() paths and touches no other thread.  Clearing the
 * inheritable set also clears the ambient set.
 *
 * Asterisk itself makes CAP_NET_ADMIN inheritable when it changes to a run
 * user; a service manager may set others, and ambient capabilities.
 *
 * Only done when spawn_caps_restore() is expected to be able to put
 * everything back: each inheritable capability must also be permitted and
 * in the bounding set, and ambient capabilities must be raisable.
 *
 * \retval 0 done, or nothing to do
 * \retval -1 nothing was changed: use the fork() path
 */
static int spawn_caps_clear(struct spawn_caps *caps)
{
	cap_t cur;
	cap_t tmp;
	cap_t checked = NULL;
	cap_value_t cap;
	int res = -1;

	caps->saved = NULL;
	caps->ambient = 0;

	/*
	 * The fork() paths also drop the permitted and effective sets, which
	 * cannot be done here.  Normally that makes no difference, because
	 * execve() works both sets out again from scratch.  With no_new_privs
	 * it only lets the program keep what the caller still had, so the
	 * result can differ: leave that to the fork() path.
	 */
	if (prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) != 0) {
		return -1;
	}

	cur = cap_get_proc();
	tmp = cur ? cap_dup(cur) : NULL;
	if (!tmp || cap_clear_flag(tmp, CAP_INHERITABLE)) {
		goto done;
	}
	if (!cap_compare(cur, tmp)) {
		/* Nothing inheritable, so nothing ambient either */
		res = 0;
		goto done;
	}

	/* The capabilities without the inheritable ones, which are added back as they are checked */
	checked = cap_dup(tmp);
	if (!checked) {
		goto done;
	}
	for (cap = 0; cap < SPAWN_MAX_CAPS; cap++) {
		cap_flag_value_t inheritable;
		cap_flag_value_t permitted;

		if (cap_get_flag(cur, cap, CAP_INHERITABLE, &inheritable)) {
			/* Past the last capability libcap knows */
			break;
		}
		if (inheritable != CAP_SET) {
			continue;
		}
		if (cap_get_flag(cur, cap, CAP_PERMITTED, &permitted) || permitted != CAP_SET
			|| cap_get_bound(cap) != 1) {
			/* Could not be made inheritable again */
			goto done;
		}
		if (cap_set_flag(checked, CAP_INHERITABLE, 1, &cap, CAP_SET)) {
			goto done;
		}
		switch (prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_IS_SET, cap, 0, 0)) {
		case 0:
			break;
		case 1:
			caps->ambient |= 1ULL << cap;
			break;
		default:
			/* Not known whether it is ambient, so it could not be put back */
			goto done;
		}
	}
	if (cap_compare(cur, checked)) {
		/* An inheritable capability that could not be checked */
		goto done;
	}
	if (caps->ambient && (prctl(PR_GET_SECUREBITS, 0, 0, 0, 0) & SECBIT_NO_CAP_AMBIENT_RAISE)) {
		/* Could not be made ambient again */
		goto done;
	}

	if (cap_set_proc(tmp)) {
		goto done;
	}
	caps->saved = cur;
	cur = NULL;
	res = 0;

done:
	if (checked) {
		cap_free(checked);
	}
	if (tmp) {
		cap_free(tmp);
	}
	if (cur) {
		cap_free(cur);
	}
	return res;
}

/*!
 * \internal
 * \brief Undo spawn_caps_clear() on the calling thread
 *
 * \retval 0 restored, or nothing to restore
 * \retval -1 failed; not expected, spawn_caps_clear() checks first
 */
static int spawn_caps_restore(struct spawn_caps *caps)
{
	cap_value_t cap;
	int res = 0;

	if (!caps->saved) {
		return 0;
	}

	if (cap_set_proc(caps->saved)) {
		ast_log(LOG_ERROR, "Unable to restore capabilities after spawn: %s\n", strerror(errno));
		res = -1;
	}
	for (cap = 0; !res && cap < SPAWN_MAX_CAPS; cap++) {
		if ((caps->ambient & (1ULL << cap)) && prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_RAISE, cap, 0, 0)) {
			ast_log(LOG_ERROR, "Unable to restore ambient capability %d after spawn: %s\n", cap, strerror(errno));
			res = -1;
		}
	}
	cap_free(caps->saved);

	return res;
}
#else
static int spawn_caps_clear(struct spawn_caps *caps)
{
	return 0;
}

static int spawn_caps_restore(struct spawn_caps *caps)
{
	return 0;
}
#endif

/*! \brief How the child's signals are set up */
enum spawn_signals {
	/*!
	 * As ast_safe_system(): the calling thread's signal mask.  Signal
	 * dispositions are as after execve(): caught signals back to their
	 * default, ignored signals stay ignored.
	 */
	SPAWN_SIGNALS_SYSTEM,
	/*!
	 * As ast_safe_fork(): the signals it resets are at their default and
	 * no signals are blocked.  Other ignored signals stay ignored.
	 */
	SPAWN_SIGNALS_FORK,
};

/*!
 * \internal
 * \brief Free what spawn_env_build() returned
 */
static void spawn_env_free(char **envp, size_t added)
{
	size_t i;

	for (i = added; envp[i]; i++) {
		ast_free(envp[i]);
	}
	ast_free(envp);
}

/*!
 * \internal
 * \brief Asterisk's environment with variables set as setenv() would
 *
 * Call with env_lock held for reading.
 *
 * \param env NULL terminated name, value pairs
 * \param[out] added Index of the first entry allocated here; the ones
 *             before it belong to environ
 *
 * \return environment for posix_spawn(), free with spawn_env_free()
 * \retval NULL on failure
 */
static char **spawn_env_build(const char *const env[], size_t *added)
{
	char **cur = environ;
	size_t count = 0;
	size_t pairs = 0;
	size_t kept = 0;
	size_t i;
	size_t j;
	char **envp;

	for (i = 0; cur[i]; i++) {
		count++;
	}
	for (j = 0; env[j] && env[j + 1]; j += 2) {
		pairs++;
	}
	envp = ast_calloc(count + pairs + 1, sizeof(*envp));
	if (!envp) {
		return NULL;
	}

	/* The entries that are not replaced (the NULL check is for writers that bypass env_lock) */
	for (i = 0; i < count && cur[i]; i++) {
		int replaced = 0;

		for (j = 0; env[j] && env[j + 1]; j += 2) {
			size_t len = strlen(env[j]);

			if (!strncmp(cur[i], env[j], len) && cur[i][len] == '=') {
				replaced = 1;
				break;
			}
		}
		if (!replaced) {
			envp[kept++] = cur[i];
		}
	}

	*added = kept;
	for (j = 0; env[j] && env[j + 1]; j += 2) {
		if (ast_asprintf(&envp[kept], "%s=%s", env[j], env[j + 1]) < 0) {
			envp[kept] = NULL;
			spawn_env_free(envp, *added);
			return NULL;
		}
		kept++;
	}

	return envp;
}

/*!
 * \internal
 * \brief Start a program with posix_spawn() instead of fork().
 *
 * The child is set up the way the fork() paths set up a forked one: the
 * descriptors are moved and closed as given (see ast_safe_spawn()), the
 * scheduling policy is reset as the flags say, and it has the same
 * capabilities after execve() (see spawn_caps_clear()).  For the signals see
 * enum spawn_signals; signals glibc reserves for itself may differ from the
 * fork() paths.
 *
 * As in ast_safe_fork(), all signals are blocked on this thread around the
 * spawn, so no signal handler runs while its capabilities are changed.
 * Cancellation is disabled meanwhile: music on hold calls this from a thread
 * that can be cancelled.
 *
 * The child gets Asterisk's environment, with env set in it (see
 * ast_safe_spawn()).  The environment is read with env_lock held, until
 * posix_spawn() returns, which is after the child's execve().
 *
 * \return pid of the child; with AST_SPAWN_STOP_REAPER ast_replace_sigchld()
 *         has been called (the caller waits)
 * \retval -1 not started, the caller uses the fork() path
 */
static pid_t spawn_child(const char *path, char *const argv[], const char *const env[],
	const int *fds, int nfds, const char *dir, unsigned int flags, enum spawn_signals signals)
{
	posix_spawn_file_actions_t actions;
	posix_spawnattr_t attr;
	struct spawn_caps caps;
	sigset_t all;
	sigset_t old_mask;
	short spawn_flags = POSIX_SPAWN_SETSIGMASK;
	pid_t pid = -1;
	int old_cancel;
	int res;
	int sigmask_res;
	int i;

	if (ast_atomic_fetch_add(&spawn_disabled, 0, __ATOMIC_RELAXED)) {
		return -1;
	}

	if (posix_spawn_file_actions_init(&actions)) {
		return -1;
	}
	if (posix_spawnattr_init(&attr)) {
		posix_spawn_file_actions_destroy(&actions);
		return -1;
	}

	pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &old_cancel);
	sigfillset(&all);
	if (pthread_sigmask(SIG_BLOCK, &all, &old_mask)) {
		pthread_setcancelstate(old_cancel, NULL);
		posix_spawnattr_destroy(&attr);
		posix_spawn_file_actions_destroy(&actions);
		return -1;
	}

	res = 0;
	for (i = 0; !res && fds && i < nfds; i++) {
		if (fds[i] >= 0) {
			res = posix_spawn_file_actions_adddup2(&actions, fds[i], i);
		}
	}
	if (!res) {
		res = posix_spawn_file_actions_addclosefrom_np(&actions, nfds);
	}
	if (!res && dir) {
		res = posix_spawn_file_actions_addchdir_np(&actions, dir);
	}
	if (!res && signals == SPAWN_SIGNALS_FORK) {
		sigset_t dfl;
		sigset_t none;

		/* The signals ast_safe_fork() resets before it unblocks everything */
		sigemptyset(&dfl);
		sigaddset(&dfl, SIGHUP);
		sigaddset(&dfl, SIGCHLD);
		sigaddset(&dfl, SIGINT);
		sigaddset(&dfl, SIGURG);
		sigaddset(&dfl, SIGTERM);
		sigaddset(&dfl, SIGPIPE);
		sigaddset(&dfl, SIGXFSZ);
		sigemptyset(&none);
		res = posix_spawnattr_setsigdefault(&attr, &dfl);
		if (!res) {
			res = posix_spawnattr_setsigmask(&attr, &none);
		}
		spawn_flags |= POSIX_SPAWN_SETSIGDEF;
	} else if (!res) {
		/* The child gets this thread's original signal mask, as with fork() */
		res = posix_spawnattr_setsigmask(&attr, &old_mask);
	}
	if (!res && ((flags & AST_SPAWN_PRIO_ALWAYS)
		|| ((flags & AST_SPAWN_PRIO_IF_HIGH) && ast_opt_high_priority))) {
		struct sched_param sched = { .sched_priority = 0, };

		res = posix_spawnattr_setschedpolicy(&attr, SCHED_OTHER);
		if (!res) {
			res = posix_spawnattr_setschedparam(&attr, &sched);
		}
		spawn_flags |= POSIX_SPAWN_SETSCHEDULER;
	}
	if (!res && (flags & AST_SPAWN_NEW_PGROUP)) {
		/* 0: a new process group, with the child's pid as its id */
		res = posix_spawnattr_setpgroup(&attr, 0);
		spawn_flags |= POSIX_SPAWN_SETPGROUP;
	}
	if (!res) {
		res = posix_spawnattr_setflags(&attr, spawn_flags);
	}
	if (!res && spawn_caps_clear(&caps)) {
		res = EPERM;
	}

	if (!res) {
		char **envp;
		size_t added = 0;

		/* environ itself is read under the lock too: a writer may replace the array */
		ast_rwlock_rdlock(&env_lock);
		envp = env ? spawn_env_build(env, &added) : environ;
		if (!envp) {
			res = ENOMEM;
		} else {
			if (flags & AST_SPAWN_STOP_REAPER) {
				ast_replace_sigchld();
			}
			if (flags & AST_SPAWN_SEARCH_PATH) {
				res = posix_spawnp(&pid, path, &actions, &attr, argv, envp);
			} else {
				res = posix_spawn(&pid, path, &actions, &attr, argv, envp);
			}
			if (res && (flags & AST_SPAWN_STOP_REAPER)) {
				ast_unreplace_sigchld();
			}
		}
		ast_rwlock_unlock(&env_lock);
		if (env && envp) {
			spawn_env_free(envp, added);
		}
		if (spawn_caps_restore(&caps)) {
			/* The child, if any, is already running: this is not a spawn failure */
			ast_atomic_fetch_or(&spawn_disabled, 1, __ATOMIC_RELAXED);
			ast_log(LOG_ERROR, "Using fork() instead of posix_spawn() from now on\n");
		}
		if (res) {
			pid = -1;
		}
	}
	sigmask_res = pthread_sigmask(SIG_SETMASK, &old_mask, NULL);
	if (sigmask_res) {
		ast_log(LOG_ERROR, "Unable to restore the signal mask after spawn: %s\n", strerror(sigmask_res));
	}
	pthread_setcancelstate(old_cancel, NULL);

	if (res) {
		ast_debug(1, "posix_spawn() of '%s' not done: %s\n", path, strerror(res));
	}

	posix_spawnattr_destroy(&attr);
	posix_spawn_file_actions_destroy(&actions);

	return pid;
}

/*!
 * \internal
 * \brief Start "/bin/sh -c s" with posix_spawn() instead of fork().
 *
 * Set up as safe_exec_prep() sets up a forked child: descriptors above
 * stderr closed, with high priority (-p) the scheduling policy reset, the
 * same capabilities after execve(), and this thread's signal mask.
 */
static pid_t safe_system_spawn(const char *s)
{
	char *argv[] = { "/bin/sh", "-c", (char *) s, NULL };

	return spawn_child("/bin/sh", argv, NULL, NULL, STDERR_FILENO + 1, NULL,
		AST_SPAWN_STOP_REAPER | AST_SPAWN_PRIO_IF_HIGH, SPAWN_SIGNALS_SYSTEM);
}

/*!
 * \internal
 * \brief ast_safe_spawn() when posix_spawn() is used
 */
static pid_t safe_spawn(const char *path, char *const argv[], const char *const env[],
	const int *fds, int nfds, const char *dir, unsigned int flags)
{
	pid_t pid;

	pid = spawn_child(path, argv, env, fds, nfds, dir, flags, SPAWN_SIGNALS_FORK);

	if (pid > 0 && !(flags & AST_SPAWN_STOP_REAPER)) {
		ast_safe_fork_add_zombie(pid);
	}

	return pid;
}

#endif /* AST_SAFE_SPAWN */

const char *ast_safe_spawn_status(void)
{
	if (!ast_opt_use_posix_spawn) {
		return "Disabled";
	}
#ifdef AST_SAFE_SPAWN
	if (ast_atomic_fetch_add(&spawn_disabled, 0, __ATOMIC_RELAXED)) {
		return "Enabled, but fork() forced after a capability restore failure";
	}
	return "Enabled (fork() still used when a spawn cannot be set up)";
#else
	return "Enabled, but not supported here (fork() used)";
#endif
}

pid_t ast_safe_system_spawn(const char *s)
{
	if (!ast_opt_use_posix_spawn) {
		return -1;
	}
#ifdef AST_SAFE_SPAWN
	return safe_system_spawn(s);
#else
	return -1;
#endif
}

pid_t ast_safe_spawn(const char *path, char *const argv[], const char *const env[],
	const int *fds, int nfds, const char *dir, unsigned int flags)
{
	if (!ast_opt_use_posix_spawn || !path) {
		return -1;
	}
#ifdef AST_SAFE_SPAWN
	return safe_spawn(path, argv, env, fds, nfds, dir, flags);
#else
	return -1;
#endif
}

int ast_setenv(const char *name, const char *value, int overwrite)
{
	int res;

	ast_rwlock_wrlock(&env_lock);
	res = setenv(name, value, overwrite);
	ast_rwlock_unlock(&env_lock);

	return res;
}

int ast_unsetenv(const char *name)
{
	int res;

	ast_rwlock_wrlock(&env_lock);
	res = unsetenv(name);
	ast_rwlock_unlock(&env_lock);

	return res;
}
