/*
 * Asterisk -- An open source telephony toolkit.
 *
 * Copyright (C) 2025, Sangoma Technologies Corporation
 *
 * Joshua Colp <jcolp@sangoma.com>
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


#include "asterisk.h"

#include "asterisk/_private.h"
#include "asterisk/taskpool.h"
#include "asterisk/taskprocessor.h"
#include "asterisk/astobj2.h"
#include "asterisk/serializer_shutdown_group.h"
#include "asterisk/utils.h"
#include "asterisk/time.h"
#include "asterisk/sched.h"

/*!
 * \brief A taskpool taskprocessor
 */
struct taskpool_taskprocessor {
	/*! The underlying taskprocessor */
	struct ast_taskprocessor *taskprocessor;
	/*! The last time a task was pushed to this taskprocessor */
	struct timeval last_pushed;
	/*! The number of tasks it had processed at the last stall check */
	unsigned long last_processed;
	/*! It was executing a task at the last stall check */
	unsigned int was_executing:1;
	/*! It has been executing the same task across stall checks */
	unsigned int stalled:1;
};

/*!
 * \brief A container of taskprocessors
 */
struct taskpool_taskprocessors {
	/*! A vector of taskprocessors */
	AST_VECTOR(, struct taskpool_taskprocessor *) taskprocessors;
	/*! The next taskprocessor to use for pushing */
	unsigned int taskprocessor_num;
};

typedef void (*taskpool_selector)(struct ast_taskpool *pool, struct taskpool_taskprocessors *taskprocessors,
	struct taskpool_taskprocessor **taskprocessor, unsigned int *growth_threshold_reached);

/*!
 * \brief An opaque taskpool structure
 *
 * A taskpool is a collection of taskprocessors that
 * execute tasks, each from their own queue. A selector
 * determines which taskprocessor to queue to at push
 * time.
 */
struct ast_taskpool {
	/*! The static taskprocessors, those which will always exist */
	struct taskpool_taskprocessors static_taskprocessors;
	/*! The dynamic taskprocessors, those which will be created as needed */
	struct taskpool_taskprocessors dynamic_taskprocessors;
	/*! True if the taskpool is in the process of shutting down */
	int shutting_down;
	/*! Taskpool-specific options */
	struct ast_taskpool_options options;
	/*! Dynamic pool shrinking scheduled item */
	int shrink_sched_id;
	/*! Stalled taskprocessor check scheduled item */
	int stall_sched_id;
	/*! The taskprocessor selector to use */
	taskpool_selector selector;
	/*! The name of the taskpool */
	char name[0];
};

/*! \brief The threshold for a taskprocessor at which we consider the pool needing to grow (50% of high water threshold) */
#define TASKPOOL_GROW_THRESHOLD (AST_TASKPROCESSOR_HIGH_WATER_LEVEL * 5) / 10

/*!
 * \brief How often, in milliseconds, a taskpool is checked for stalled taskprocessors
 *
 * A taskprocessor is stalled once it has been executing the same task across
 * two checks, so between one and two times this interval.
 */
#define TASKPOOL_STALL_CHECK_INTERVAL 100

/*!
 * \brief The most queued tasks moved away from stalled taskprocessors in one check
 *
 * Moving is done with the pool locked, this keeps a large backlog from holding up
 * pushes for long. Whatever is left is moved by the next checks.
 */
#define TASKPOOL_STALL_MOVE_BUDGET 256

/*!
 * \internal
 * \brief Effective load of a pool taskprocessor
 *
 * The queue size alone does not account for the task currently being executed,
 * so a taskprocessor inside a long running task reports the same load as an
 * idle one.
 */
static long taskpool_taskprocessor_load(struct taskpool_taskprocessor *tp)
{
	return ast_taskprocessor_size(tp->taskprocessor)
		+ ast_taskprocessor_is_executing(tp->taskprocessor);
}

/*! \brief Scheduler used for dynamic pool shrinking and stalled taskprocessor checks */
static struct ast_sched_context *sched;

static int taskpool_stall_check(const void *data);

/*! \brief Thread storage for the current taskpool */
AST_THREADSTORAGE_RAW(current_taskpool_pool);

/*!
 * \internal
 * \brief Get the current taskpool associated with this thread.
 */
static struct ast_taskpool *ast_taskpool_get_current(void)
{
	return ast_threadstorage_get_ptr(&current_taskpool_pool);
}

/*!
 * \internal
 * \brief Shutdown task for taskpool taskprocessor
 */
 static int taskpool_taskprocessor_stop(void *data)
 {
	struct ast_taskpool *pool = ast_taskpool_get_current();

	/* If a thread stop callback is set on the options, call it */
	if (pool->options.thread_end) {
		pool->options.thread_end();
	}

	ao2_cleanup(pool);

	 return 0;
 }

/*! \internal */
static void taskpool_taskprocessor_dtor(void *obj)
{
	struct taskpool_taskprocessor *taskprocessor = obj;

	if (taskprocessor->taskprocessor && ast_taskprocessor_push(taskprocessor->taskprocessor, taskpool_taskprocessor_stop, NULL)) {
		/* We can't actually do anything if this fails, so just accept reality */
	}

	ast_taskprocessor_unreference(taskprocessor->taskprocessor);
}

/*!
 * \internal
 * \brief Startup task for taskpool taskprocessor
 */
static int taskpool_taskprocessor_start(void *data)
{
	struct ast_taskpool *pool = data;

	/* Set the pool on the thread for this taskprocessor, inheriting the
	 * reference passed to the task itself.
	 */
	ast_threadstorage_set_ptr(&current_taskpool_pool, pool);

	/* If a thread start callback is set on the options, call it */
	if (pool->options.thread_start) {
		pool->options.thread_start();
	}

	return 0;
}

/*!
 * \internal
 * \brief Allocate a taskpool specific taskprocessor
 */
static struct taskpool_taskprocessor *taskpool_taskprocessor_alloc(struct ast_taskpool *pool, char type)
{
	struct taskpool_taskprocessor *taskprocessor;
	char tps_name[AST_TASKPROCESSOR_MAX_NAME + 1];

	/* We don't actually need locking for each pool taskprocessor, as the only thing
	 * mutable is the underlying taskprocessor which has its own internal locking.
	 */
	taskprocessor = ao2_alloc_options(sizeof(*taskprocessor), taskpool_taskprocessor_dtor, AO2_ALLOC_OPT_LOCK_NOLOCK);
	if (!taskprocessor) {
		return NULL;
	}

	/* Create name with seq number appended. */
	ast_taskprocessor_build_name(tps_name, sizeof(tps_name), "taskpool/%c:%s", type, pool->name);

	taskprocessor->taskprocessor = ast_taskprocessor_get(tps_name, TPS_REF_DEFAULT);
	if (!taskprocessor->taskprocessor) {
		ao2_ref(taskprocessor, -1);
		return NULL;
	}

	taskprocessor->last_pushed = ast_tvnow();

	if (ast_taskprocessor_push(taskprocessor->taskprocessor, taskpool_taskprocessor_start, ao2_bump(pool))) {
		ao2_ref(pool, -1);
		/* Prevent the taskprocessor from queueing the stop task by explicitly unreferencing and setting it to
		 * NULL here.
		 */
		ast_taskprocessor_unreference(taskprocessor->taskprocessor);
		taskprocessor->taskprocessor = NULL;
		return NULL;
	}

	return taskprocessor;
}

/*!
 * \internal
 * \brief Initialize the taskpool taskprocessors structure
 */
static int taskpool_taskprocessors_init(struct taskpool_taskprocessors *taskprocessors, unsigned int size)
{
	if (AST_VECTOR_INIT(&taskprocessors->taskprocessors, size)) {
		return -1;
	}

	return 0;
}

/*!
 * \internal
 * \brief Clean up the taskpool taskprocessors structure
 */
static void taskpool_taskprocessors_cleanup(struct taskpool_taskprocessors *taskprocessors)
{
	/* Access/manipulation of taskprocessors is done with the lock held, and
	 * with a check of the shutdown flag done. This means that outside of holding
	 * the lock we can safely muck with it. Pushing to the taskprocessor is done
	 * outside of the lock, but with a reference to the taskprocessor held.
	 */
	AST_VECTOR_CALLBACK_VOID(&taskprocessors->taskprocessors, ao2_cleanup);
	AST_VECTOR_FREE(&taskprocessors->taskprocessors);
}

/*!
 * \internal
 * \brief Determine if a taskpool taskprocessor is idle
 *
 * Nothing may have been pushed to it within the timeout, and it must neither be
 * executing a task nor have any queued. Not having been pushed to alone is not
 * enough, as one that is stalled in a task is passed over by the selectors and
 * so not pushed to either. Removing such a taskprocessor would wait for that
 * task to finish.
 *
 * \note The pool must be locked.
 */
static int taskpool_taskprocessor_is_idle(struct taskpool_taskprocessor *tp, int timeout)
{
	unsigned long processed;
	unsigned int executing;
	long queued;

	if (ast_tvdiff_ms(ast_tvnow(), tp->last_pushed) <= timeout) {
		return 0;
	}

	/* The pool holds the only reference to a taskpool taskprocessor, except while a
	 * push holds one: it is taken with the pool locked when the taskprocessor is
	 * selected, and released once the task has been queued on it, without the pool
	 * locked. So another reference means a push may have selected it, however long
	 * ago, and not queued its task yet, which would then go to a taskprocessor being
	 * stopped. With the pool locked no new push can select it meanwhile, and a push
	 * that has released its reference has already queued its task, which the
	 * snapshot below then sees.
	 */
	if (ao2_ref(tp, 0) != 1) {
		return 0;
	}

	ast_taskprocessor_get_activity(tp->taskprocessor, &processed, &executing, &queued);

	return !executing && !queued;
}

/*! \internal
 * \brief Taskpool dynamic pool shrink function
 */
static int taskpool_dynamic_pool_shrink(const void *data)
{
	struct ast_taskpool *pool = (struct ast_taskpool *)data;
	struct taskpool_taskprocessors *dynamic = &pool->dynamic_taskprocessors;
	AST_VECTOR(, struct taskpool_taskprocessor *) retired;
	int num_removed = 0;
	int i;

	ao2_lock(pool);

	/* If the pool is shutting down, do nothing and don't reschedule */
	if (pool->shutting_down) {
		ao2_unlock(pool);
		ao2_ref(pool, -1);
		return 0;
	}

	AST_VECTOR_INIT(&retired, 0);

	/* Go through the dynamic taskprocessors and find any which have been idle long enough and remove them */
	for (i = AST_VECTOR_SIZE(&dynamic->taskprocessors) - 1; i >= 0; i--) {
		struct taskpool_taskprocessor *tp = AST_VECTOR_GET(&dynamic->taskprocessors, i);

		if (!taskpool_taskprocessor_is_idle(tp, pool->options.idle_timeout * 1000)) {
			continue;
		}

		/* Stopping its thread waits for that thread, which is not done with the
		 * pool locked. If it can't be put aside it stays in the pool for now.
		 */
		if (AST_VECTOR_APPEND(&retired, tp)) {
			break;
		}
		AST_VECTOR_REMOVE_UNORDERED(&dynamic->taskprocessors, i);
		num_removed++;
	}

	if (num_removed) {
		/* If we've removed any taskprocessors the taskprocessor_num may no longer be valid, so update it */
		if (dynamic->taskprocessor_num >= AST_VECTOR_SIZE(&dynamic->taskprocessors)) {
			dynamic->taskprocessor_num = 0;
		}
	}

	ao2_unlock(pool);

	AST_VECTOR_CALLBACK_VOID(&retired, ao2_cleanup);
	AST_VECTOR_FREE(&retired);

	/* It is possible for the pool to have been shut down between unlocking and returning, this is
	 * inherently a race condition we can't eliminate so we will catch it on the next iteration.
	 */
	return pool->options.idle_timeout * 1000;
}

/*!
 * \internal
 * \brief Sequential taskprocessor selector
 */
 static void taskpool_sequential_selector(struct ast_taskpool *pool, struct taskpool_taskprocessors *taskprocessors,
	struct taskpool_taskprocessor **taskprocessor, unsigned int *growth_threshold_reached)
{
	struct taskpool_taskprocessor *next = NULL;
	unsigned int i;

	if (!AST_VECTOR_SIZE(&taskprocessors->taskprocessors)) {
		*growth_threshold_reached = 1;
		return;
	}

	/* Take the next taskprocessor in sequence, passing over stalled ones */
	for (i = 0; i < AST_VECTOR_SIZE(&taskprocessors->taskprocessors); i++) {
		unsigned int taskprocessor_num = taskprocessors->taskprocessor_num;
		struct taskpool_taskprocessor *tp;

		taskprocessors->taskprocessor_num++;
		if (taskprocessors->taskprocessor_num == AST_VECTOR_SIZE(&taskprocessors->taskprocessors)) {
			taskprocessors->taskprocessor_num = 0;
		}

		tp = AST_VECTOR_GET(&taskprocessors->taskprocessors, taskprocessor_num);
		if (!next) {
			/* Used if every taskprocessor turns out to be stalled */
			next = tp;
		}
		if (!tp->stalled) {
			next = tp;
			break;
		}
	}

	if (next->stalled) {
		/* All of the taskprocessors are stalled, so nothing here is going to
		 * execute the task for now. This calls for growth just like having
		 * none, and one of them is only used if there is nothing else.
		 */
		*growth_threshold_reached = 1;
		if (!*taskprocessor) {
			*taskprocessor = next;
		}
		return;
	}

	*taskprocessor = next;

	/* Check to see if this has reached the growth threshold */
	*growth_threshold_reached = (taskpool_taskprocessor_load(*taskprocessor) >= pool->options.growth_threshold) ? 1 : 0;
}

/*!
 * \interal
 * \brief Least full taskprocessor selector
 */
static void taskpool_least_full_selector(struct ast_taskpool *pool, struct taskpool_taskprocessors *taskprocessors,
	struct taskpool_taskprocessor **taskprocessor, unsigned int *growth_threshold_reached)
{
	struct taskpool_taskprocessor *least_full = NULL;
	struct taskpool_taskprocessor *least_full_stalled = NULL;
	long least_full_load = 0;
	long least_full_stalled_load = 0;
	unsigned int i;

	if (!AST_VECTOR_SIZE(&taskprocessors->taskprocessors)) {
		*growth_threshold_reached = 1;
		return;
	}

	/* We assume that the growth threshold has not yet been reached, until proven otherwise */
	*growth_threshold_reached = 0;

	for (i = 0; i < AST_VECTOR_SIZE(&taskprocessors->taskprocessors); i++) {
		struct taskpool_taskprocessor *tp = AST_VECTOR_GET(&taskprocessors->taskprocessors, i);
		long load = taskpool_taskprocessor_load(tp);

		/* If this taskprocessor has nothing queued and nothing in flight, it is the best choice.
		 * A stalled one is always executing a task, so this never picks one.
		 */
		if (!load) {
			*taskprocessor = tp;
			return;
		}

		/* A stalled taskprocessor is only used if there is nothing else, as
		 * the task would have to wait for the one it is stuck in.
		 */
		if (tp->stalled) {
			if (!least_full_stalled || load < least_full_stalled_load) {
				least_full_stalled = tp;
				least_full_stalled_load = load;
			}
			continue;
		}

		/* If any of the taskprocessors have reached the growth threshold then we should grow the pool */
		if (load >= pool->options.growth_threshold) {
			*growth_threshold_reached = 1;
		}

		/* The taskprocessor with the lowest load should be used */
		if (!least_full || load < least_full_load) {
			least_full = tp;
			least_full_load = load;
		}
	}

	if (!least_full) {
		/* All of the taskprocessors are stalled, so nothing here is going to
		 * execute the task for now. This calls for growth just like having
		 * none, and one of them is only used if there is nothing else.
		 */
		*growth_threshold_reached = 1;
		if (!*taskprocessor) {
			*taskprocessor = least_full_stalled;
		}
		return;
	}

	*taskprocessor = least_full;
}

struct ast_taskpool *ast_taskpool_create(const char *name,
		const struct ast_taskpool_options *options)
{
	struct ast_taskpool *pool;

	/* Enforce versioning on the passed-in options */
	if (options->version != AST_TASKPOOL_OPTIONS_VERSION) {
		return NULL;
	}

	pool = ao2_alloc(sizeof(*pool) + strlen(name) + 1, NULL);
	if (!pool) {
		return NULL;
	}

	strcpy(pool->name, name); /* Safe */
	memcpy(&pool->options, options, sizeof(pool->options));
	pool->shrink_sched_id = -1;
	pool->stall_sched_id = -1;

	/* Verify the passed-in options are valid, and adjust if needed */
	if (options->initial_size < options->minimum_size) {
		pool->options.initial_size = options->minimum_size;
		ast_log(LOG_WARNING, "Taskpool '%s' has an initial size of %d, which is less than the minimum size of %d. Adjusting to %d.\n",
			name, options->initial_size, options->minimum_size, options->minimum_size);
	}

	if (options->max_size && pool->options.initial_size > options->max_size) {
		pool->options.max_size = pool->options.initial_size;
		ast_log(LOG_WARNING, "Taskpool '%s' has a max size of %d, which is less than the initial size of %d. Adjusting to %d.\n",
			name, options->max_size, pool->options.initial_size, pool->options.initial_size);
	}

	if (!options->auto_increment) {
		if (!pool->options.minimum_size) {
			pool->options.minimum_size = 1;
			ast_log(LOG_WARNING, "Taskpool '%s' has a minimum size of 0, which is not valid without auto increment. Adjusting to 1.\n", name);
		}
		if (!pool->options.max_size) {
			pool->options.max_size = pool->options.minimum_size;
			ast_log(LOG_WARNING, "Taskpool '%s' has a max size of 0, which is not valid without auto increment. Adjusting to %d.\n", name, pool->options.minimum_size);
		}
		if (pool->options.minimum_size != pool->options.max_size) {
			pool->options.minimum_size = pool->options.max_size;
			pool->options.initial_size = pool->options.max_size;
			ast_log(LOG_WARNING, "Taskpool '%s' has a minimum size of %d, while max size is %d. Adjusting all sizes to %d due to lack of auto increment.\n",
				name, options->minimum_size, pool->options.max_size, pool->options.max_size);
		}
	} else if (!options->growth_threshold) {
		pool->options.growth_threshold = TASKPOOL_GROW_THRESHOLD;
	}

	if (options->selector == AST_TASKPOOL_SELECTOR_DEFAULT || options->selector == AST_TASKPOOL_SELECTOR_LEAST_FULL) {
		pool->selector = taskpool_least_full_selector;
	} else if (options->selector == AST_TASKPOOL_SELECTOR_SEQUENTIAL) {
		pool->selector = taskpool_sequential_selector;
	} else {
		ast_log(LOG_WARNING, "Taskpool '%s' has an invalid selector of %d. Adjusting to default selector.\n",
			name, options->selector);
		pool->selector = taskpool_least_full_selector;
	}

	if (taskpool_taskprocessors_init(&pool->static_taskprocessors, pool->options.minimum_size)) {
		ao2_ref(pool, -1);
		return NULL;
	}

	/* Create the static taskprocessors based on the passed-in options */
	for (int i = 0; i < pool->options.minimum_size; i++) {
		struct taskpool_taskprocessor *taskprocessor;

		taskprocessor = taskpool_taskprocessor_alloc(pool, 's');
		if (!taskprocessor) {
			/* The reference to pool is passed to ast_taskpool_shutdown */
			ast_taskpool_shutdown(pool);
			return NULL;
		}

		if (AST_VECTOR_APPEND(&pool->static_taskprocessors.taskprocessors, taskprocessor)) {
			ao2_ref(taskprocessor, -1);
			/* The reference to pool is passed to ast_taskpool_shutdown */
			ast_taskpool_shutdown(pool);
			return NULL;
		}
	}

	if (taskpool_taskprocessors_init(&pool->dynamic_taskprocessors,
		pool->options.initial_size - pool->options.minimum_size)) {
		ast_taskpool_shutdown(pool);
		return NULL;
	}

	/* Create the dynamic taskprocessor based on the passed-in options */
	for (int i = 0; i < (pool->options.initial_size - pool->options.minimum_size); i++) {
		struct taskpool_taskprocessor *taskprocessor;

		taskprocessor = taskpool_taskprocessor_alloc(pool, 'd');
		if (!taskprocessor) {
			/* The reference to pool is passed to ast_taskpool_shutdown */
			ast_taskpool_shutdown(pool);
			return NULL;
		}

		if (AST_VECTOR_APPEND(&pool->dynamic_taskprocessors.taskprocessors, taskprocessor)) {
			ao2_ref(taskprocessor, -1);
			/* The reference to pool is passed to ast_taskpool_shutdown */
			ast_taskpool_shutdown(pool);
			return NULL;
		}
	}

	/* If idle timeout support is enabled kick off a scheduled task to shrink the dynamic pool periodically, we do
	 * this no matter if there are dynamic taskprocessor present to reduce the work needed within the push function
	 * and to reduce complexity.
	 */
	if (options->idle_timeout && options->auto_increment) {
		pool->shrink_sched_id = ast_sched_add(sched, options->idle_timeout * 1000, taskpool_dynamic_pool_shrink, ao2_bump(pool));
		if (pool->shrink_sched_id < 0) {
			ao2_ref(pool, -1);
			/* The second reference to pool is passed to ast_taskpool_shutdown */
			ast_taskpool_shutdown(pool);
			return NULL;
		}
	}

	/* Kick off the scheduled check for taskprocessors which are stalled in a task */
	pool->stall_sched_id = ast_sched_add(sched, TASKPOOL_STALL_CHECK_INTERVAL, taskpool_stall_check, ao2_bump(pool));
	if (pool->stall_sched_id < 0) {
		ao2_ref(pool, -1);
		/* The second reference to pool is passed to ast_taskpool_shutdown */
		ast_taskpool_shutdown(pool);
		return NULL;
	}

	return pool;
}

size_t ast_taskpool_taskprocessors_count(struct ast_taskpool *pool)
{
	size_t count;

	ao2_lock(pool);
	count = AST_VECTOR_SIZE(&pool->static_taskprocessors.taskprocessors) + AST_VECTOR_SIZE(&pool->dynamic_taskprocessors.taskprocessors);
	ao2_unlock(pool);

	return count;
}

#define TASKPOOL_QUEUE_SIZE_ADD(tps, size) (size += ast_taskprocessor_size(tps->taskprocessor))

long ast_taskpool_queue_size(struct ast_taskpool *pool)
{
	long queue_size = 0;

	ao2_lock(pool);
	AST_VECTOR_CALLBACK_VOID(&pool->static_taskprocessors.taskprocessors, TASKPOOL_QUEUE_SIZE_ADD, queue_size);
	AST_VECTOR_CALLBACK_VOID(&pool->dynamic_taskprocessors.taskprocessors, TASKPOOL_QUEUE_SIZE_ADD, queue_size);
	ao2_unlock(pool);

	return queue_size;
}

/*! \internal
 * \brief Taskpool dynamic pool grow function
 */
static void taskpool_dynamic_pool_grow(struct ast_taskpool *pool, struct taskpool_taskprocessor **taskprocessor)
{
	unsigned int num_to_add = pool->options.auto_increment;
	int i;

	if (!num_to_add) {
		return;
	}

	/* If a maximum size is enforced, then determine if we have to limit how many taskprocessors we add */
	if (pool->options.max_size) {
		unsigned int current_size = AST_VECTOR_SIZE(&pool->dynamic_taskprocessors.taskprocessors) + AST_VECTOR_SIZE(&pool->static_taskprocessors.taskprocessors);

		if (current_size + num_to_add > pool->options.max_size) {
			num_to_add = pool->options.max_size - current_size;
		}
	}

	for (i = 0; i < num_to_add; i++) {
		struct taskpool_taskprocessor *new_taskprocessor;

		new_taskprocessor = taskpool_taskprocessor_alloc(pool, 'd');
		if (!new_taskprocessor) {
			return;
		}

		if (AST_VECTOR_APPEND(&pool->dynamic_taskprocessors.taskprocessors, new_taskprocessor)) {
			ao2_ref(new_taskprocessor, -1);
			return;
		}

		if (i == 0) {
			/* On the first iteration we return the taskprocessor we just added */
			*taskprocessor = new_taskprocessor;
			/* We assume we will be going back to the first taskprocessor, since we are at the end of the vector */
			pool->dynamic_taskprocessors.taskprocessor_num = 0;
		} else if (i == 1) {
			/* On the second iteration we update the next taskprocessor to use to be this one */
			pool->dynamic_taskprocessors.taskprocessor_num = AST_VECTOR_SIZE(&pool->dynamic_taskprocessors.taskprocessors) - 1;
		}
	}
}

/*!
 * \internal
 * \brief Select the taskprocessor to push a task to, growing the pool if needed
 *
 * \note The pool must be locked.
 *
 * \return The taskprocessor, without a reference of its own
 * \retval NULL if the pool has no taskprocessors
 */
static struct taskpool_taskprocessor *taskpool_select(struct ast_taskpool *pool)
{
	struct taskpool_taskprocessor *taskprocessor = NULL;
	unsigned int growth_threshold_reached = 0;

	/* A selector doesn't set taskprocessor to NULL, it will only change the value if a better
	 * taskprocessor is found. This means that even if the selector for a dynamic taskprocessor
	 * fails for some reason, it will still fall back to the initially found static one if
	 * it is present.
	 */
	pool->selector(pool, &pool->static_taskprocessors, &taskprocessor, &growth_threshold_reached);
	if (pool->options.auto_increment && growth_threshold_reached) {
		/* If we need to grow then try dynamic taskprocessors */
		pool->selector(pool, &pool->dynamic_taskprocessors, &taskprocessor, &growth_threshold_reached);
		if (growth_threshold_reached) {
			/* If we STILL need to grow then grow the dynamic taskprocessor pool if allowed */
			taskpool_dynamic_pool_grow(pool, &taskprocessor);
		}

		/* If a dynamic taskprocessor was used update its last push time */
		if (taskprocessor) {
			taskprocessor->last_pushed = ast_tvnow();
		}
	}

	return taskprocessor;
}

/*!
 * \internal
 * \brief Determine if a queued task can be executed by another taskprocessor of the pool
 */
static int taskpool_task_is_movable(int (*task_exe)(void *data), void *data, void *arg)
{
	/* These set up and tear down the thread of the taskprocessor they are queued on */
	return task_exe != taskpool_taskprocessor_start && task_exe != taskpool_taskprocessor_stop;
}

/*!
 * \internal
 * \brief Update the stalled state of the taskprocessors
 *
 * A taskprocessor is stalled if it has been executing the same task since the
 * previous check. This only reads state from the taskprocessors, the tasks
 * themselves pay nothing for it.
 */
static void taskpool_stall_update(struct taskpool_taskprocessors *taskprocessors)
{
	unsigned int i;

	for (i = 0; i < AST_VECTOR_SIZE(&taskprocessors->taskprocessors); i++) {
		struct taskpool_taskprocessor *tp = AST_VECTOR_GET(&taskprocessors->taskprocessors, i);
		unsigned long processed;
		unsigned int executing;
		long queued;

		ast_taskprocessor_get_activity(tp->taskprocessor, &processed, &executing, &queued);

		/* The count goes up each time a task returns, so if it has not moved and
		 * a task was executing both times then it is the same task.
		 */
		tp->stalled = executing && tp->was_executing && processed == tp->last_processed;
		tp->was_executing = executing;
		tp->last_processed = processed;
	}
}

/*!
 * \internal
 * \brief Move the tasks queued behind stalled taskprocessors to ones that are not
 */
static void taskpool_stall_requeue(struct ast_taskpool *pool, struct taskpool_taskprocessors *taskprocessors,
	long *budget)
{
	unsigned int i;

	for (i = 0; i < AST_VECTOR_SIZE(&taskprocessors->taskprocessors) && *budget > 0; i++) {
		struct taskpool_taskprocessor *tp = AST_VECTOR_GET(&taskprocessors->taskprocessors, i);
		long queued;
		long moved = 0;

		if (!tp->stalled) {
			continue;
		}

		/* Each task gets the taskprocessor a new push would get right now, so
		 * they are spread out and the pool grows for them if it has to.
		 */
		for (queued = ast_taskprocessor_size(tp->taskprocessor); queued > 0 && *budget > 0; queued--) {
			struct taskpool_taskprocessor *target = taskpool_select(pool);

			if (!target || target->stalled) {
				/* Nothing in the pool is able to execute them sooner */
				break;
			}

			if (!ast_taskprocessor_move_tasks(tp->taskprocessor, target->taskprocessor,
				taskpool_task_is_movable, NULL, 1)) {
				break;
			}
			moved++;
			(*budget)--;
		}

		if (moved) {
			ast_log(LOG_NOTICE, "Taskpool '%s': taskprocessor '%s' is held up by the task it is executing, "
				"moved %ld queued task%s to other taskprocessors\n", pool->name,
				ast_taskprocessor_name(tp->taskprocessor), moved, moved == 1 ? "" : "s");
		}
	}
}

/*!
 * \internal
 * \brief Scheduled check for stalled taskprocessors
 *
 * A task is queued on the taskprocessor chosen when it is pushed. If the task
 * that taskprocessor is executing then takes a long time, or blocks, everything
 * queued behind it waits even while other taskprocessors of the pool are idle.
 * This finds such taskprocessors so that the selectors pass over them, and hands
 * what is already queued behind them to the rest of the pool.
 */
static int taskpool_stall_check(const void *data)
{
	struct ast_taskpool *pool = (struct ast_taskpool *)data;

	ao2_lock(pool);

	/* If the pool is shutting down its taskprocessors are being cleaned up, so
	 * leave them alone. This stays scheduled, ast_taskpool_shutdown always removes
	 * it and releases its reference to the pool.
	 */
	if (!pool->shutting_down) {
		long budget = TASKPOOL_STALL_MOVE_BUDGET;

		taskpool_stall_update(&pool->static_taskprocessors);
		taskpool_stall_update(&pool->dynamic_taskprocessors);

		taskpool_stall_requeue(pool, &pool->static_taskprocessors, &budget);
		taskpool_stall_requeue(pool, &pool->dynamic_taskprocessors, &budget);
	}

	ao2_unlock(pool);

	return TASKPOOL_STALL_CHECK_INTERVAL;
}

#undef ast_taskpool_push
#define ast_taskpool_push_internal(pool, task, data) \
	__ast_taskpool_push(pool, task, data, __FILE__, __LINE__, __PRETTY_FUNCTION__)
int ast_taskpool_push(struct ast_taskpool *pool, int (*task)(void *data), void *data);

int __ast_taskpool_push(struct ast_taskpool *pool, int (*task)(void *data), void *data,
	const char *file, int line, const char *function)
{
	RAII_VAR(struct taskpool_taskprocessor *, taskprocessor, NULL, ao2_cleanup);

	/* Select the taskprocessor in the pool to use for pushing this task */
	ao2_lock(pool);
	if (!pool->shutting_down) {
		taskprocessor = ao2_bump(taskpool_select(pool));
	}
	ao2_unlock(pool);

	if (!taskprocessor) {
		return -1;
	}

	if (__ast_taskprocessor_push(taskprocessor->taskprocessor, task, data, file, line, function)) {
		return -1;
	}

	return 0;
}

/* ABI compatibility: Provide actual function symbol for external modules */
int ast_taskpool_push(struct ast_taskpool *pool, int (*task)(void *data), void *data)
{
	return __ast_taskpool_push(pool, task, data, NULL, 0, NULL);
}

/*!
 * \internal Structure used for synchronous task
 */
struct taskpool_sync_task {
	ast_mutex_t lock;
	ast_cond_t cond;
	int complete;
	int fail;
	int (*task)(void *);
	void *task_data;
};

/*!
 * \internal Initialization function for synchronous task
 */
static int taskpool_sync_task_init(struct taskpool_sync_task *sync_task, int (*task)(void *), void *data)
{
	ast_mutex_init(&sync_task->lock);
	ast_cond_init(&sync_task->cond, NULL);
	sync_task->complete = 0;
	sync_task->fail = 0;
	sync_task->task = task;
	sync_task->task_data = data;
	return 0;
}

/*!
 * \internal Cleanup function for synchronous task
 */
static void taskpool_sync_task_cleanup(struct taskpool_sync_task *sync_task)
{
	ast_mutex_destroy(&sync_task->lock);
	ast_cond_destroy(&sync_task->cond);
}

/*!
 * \internal Function for executing a sychronous task
 */
static int taskpool_sync_task(void *data)
{
	struct taskpool_sync_task *sync_task = data;
	int ret;

	sync_task->fail = sync_task->task(sync_task->task_data);

	/*
	 * Once we unlock sync_task->lock after signaling, we cannot access
	 * sync_task again.  The thread waiting within ast_taskpool_push_wait()
	 * is free to continue and release its local variable (sync_task).
	 */
	ast_mutex_lock(&sync_task->lock);
	sync_task->complete = 1;
	ast_cond_signal(&sync_task->cond);
	ret = sync_task->fail;
	ast_mutex_unlock(&sync_task->lock);
	return ret;
}

int __ast_taskpool_push_wait(struct ast_taskpool *pool, int (*task)(void *data), void *data,
	const char *file, int line, const char *function)
{
	struct taskpool_sync_task sync_task;

	/* If we are already executing within a taskpool taskprocessor then
	 * don't bother pushing a new task, just directly execute the task.
	 */
	if (ast_taskpool_get_current()) {
		return task(data);
	}

	if (taskpool_sync_task_init(&sync_task, task, data)) {
		return -1;
	}

	if (__ast_taskpool_push(pool, taskpool_sync_task, &sync_task, file, line, function)) {
		taskpool_sync_task_cleanup(&sync_task);
		return -1;
	}

	ast_mutex_lock(&sync_task.lock);
	while (!sync_task.complete) {
		ast_cond_wait(&sync_task.cond, &sync_task.lock);
	}
	ast_mutex_unlock(&sync_task.lock);

	taskpool_sync_task_cleanup(&sync_task);
	return sync_task.fail;
}

/* ABI compatibility: Provide actual function symbol for external modules */
#undef ast_taskpool_push_wait
int ast_taskpool_push_wait(struct ast_taskpool *pool, int (*task)(void *data), void *data);

int ast_taskpool_push_wait(struct ast_taskpool *pool, int (*task)(void *data), void *data)
{
	return __ast_taskpool_push_wait(pool, task, data, NULL, 0, NULL);
}

void ast_taskpool_shutdown(struct ast_taskpool *pool)
{
	if (!pool) {
		return;
	}

	/* Mark this pool as shutting down so nothing new is pushed */
	ao2_lock(pool);
	pool->shutting_down = 1;
	ao2_unlock(pool);

	/* Stop the shrink scheduled item if present */
	AST_SCHED_DEL_UNREF(sched, pool->shrink_sched_id, ao2_ref(pool, -1));

	/* Stop the stall check scheduled item if present */
	AST_SCHED_DEL_UNREF(sched, pool->stall_sched_id, ao2_ref(pool, -1));

	/* Clean up all the taskprocessors */
	taskpool_taskprocessors_cleanup(&pool->static_taskprocessors);
	taskpool_taskprocessors_cleanup(&pool->dynamic_taskprocessors);

	ao2_ref(pool, -1);
}

enum serializer_suspension {
	SERIALIZER_UNSUSPENDED = 0,	/* The serializer is unsuspended */
	SERIALIZER_SUSPENDED,		/* The serializer is suspended */
};

struct serializer {
	/*! Taskpool the serializer will use to process the jobs. */
	struct ast_taskpool *pool;
	/*! Which group will wait for this serializer to shutdown. */
	struct ast_serializer_shutdown_group *shutdown_group;
	/*! Condition for synchronization during suspension. */
	ast_cond_t cond;
	/*! Serializer suspension status. */
	enum serializer_suspension suspended;
	/*! execute_tasks ran while suspended, unsuspending must queue it again. */
	unsigned int execute_on_unsuspend:1;
};

static void serializer_dtor(void *obj)
{
	struct serializer *ser = obj;

	ao2_cleanup(ser->pool);
	ao2_cleanup(ser->shutdown_group);
	ast_cond_destroy(&ser->cond);
}

static struct serializer *serializer_create(struct ast_taskpool *pool,
	struct ast_serializer_shutdown_group *shutdown_group)
{
	struct serializer *ser;

	/* This object has a lock so it can be used to ensure exclusive access
	 * to the execution of tasks within the serializer.
	 */
	ser = ao2_alloc(sizeof(*ser), serializer_dtor);
	if (!ser) {
		return NULL;
	}
	ser->pool = ao2_bump(pool);
	ser->shutdown_group = ao2_bump(shutdown_group);
	ast_cond_init(&ser->cond, NULL);
	return ser;
}

AST_THREADSTORAGE_RAW(current_taskpool_serializer);

static int execute_tasks(void *data)
{
	struct ast_taskpool *pool = ast_taskpool_get_current();
	struct ast_taskprocessor *tps = data;
	struct ast_taskprocessor_listener *listener = ast_taskprocessor_listener(tps);
	struct serializer *ser = ast_taskprocessor_listener_get_user_data(listener);
	size_t remaining, requeue = 0;

	/* In a normal scenario this lock will not be in contention with
	 * anything else. It is only if a synchronous task is pushed to
	 * the serializer that it may be blocked on the synchronous
	 * task thread. This is done to ensure that only one thread is executing
	 * tasks from the serializer at a given time, and not out of order
	 * either.
	 */
	ao2_lock(ser);

	/* Suspended while this taskpool task was waiting to run: execute nothing,
	 * unsuspending queues it again. */
	if (ser->suspended == SERIALIZER_SUSPENDED) {
		ser->execute_on_unsuspend = 1;
		ao2_unlock(ser);
		ast_taskprocessor_unreference(tps);
		return 0;
	}

	ast_threadstorage_set_ptr(&current_taskpool_serializer, tps);
	for (remaining = ast_taskprocessor_size(tps); remaining > 0; remaining--) {
		requeue = ast_taskprocessor_execute(tps);
	}
	ast_threadstorage_set_ptr(&current_taskpool_serializer, NULL);

	ao2_unlock(ser);

	/* If there are remaining tasks we requeue, this way the serializer
	 * does not hold exclusivity of the taskpool taskprocessor.
	 *
	 * The serializer can be suspended now that it is unlocked, before or after
	 * the taskpool task is requeued. This is fine: the requeued taskpool task
	 * will find the serializer suspended when it runs, execute nothing and
	 * leave it to the unsuspension to queue a new taskpool task. If the
	 * serializer is unsuspended before the requeued taskpool task runs, then
	 * that task just executes the queued tasks as usual.
	 */
	if (requeue) {
		/* Ownership passes to the new task */
		if (ast_taskpool_push(pool, execute_tasks, tps)) {
			ast_taskprocessor_unreference(tps);
		}
	} else {
		ast_taskprocessor_unreference(tps);
	}

	return 0;
}

static void serializer_task_pushed(struct ast_taskprocessor_listener *listener, int was_empty)
{
	if (was_empty) {
		struct serializer *ser = ast_taskprocessor_listener_get_user_data(listener);
		struct ast_taskprocessor *tps = ast_taskprocessor_listener_get_tps(listener);

		if (ast_taskpool_push(ser->pool, execute_tasks, tps)) {
			ast_taskprocessor_unreference(tps);
		}
	}
}

static int serializer_start(struct ast_taskprocessor_listener *listener)
{
	/* No-op */
	return 0;
}

static void serializer_shutdown(struct ast_taskprocessor_listener *listener)
{
	struct serializer *ser = ast_taskprocessor_listener_get_user_data(listener);

	if (ser->shutdown_group) {
		ast_serializer_shutdown_group_dec(ser->shutdown_group);
	}
	ao2_cleanup(ser);
}

static struct ast_taskprocessor_listener_callbacks serializer_tps_listener_callbacks = {
	.task_pushed = serializer_task_pushed,
	.start = serializer_start,
	.shutdown = serializer_shutdown,
};

struct ast_taskprocessor *ast_taskpool_serializer_get_current(void)
{
	return ast_threadstorage_get_ptr(&current_taskpool_serializer);
}

struct ast_taskprocessor *ast_taskpool_serializer_group(const char *name,
	struct ast_taskpool *pool, struct ast_serializer_shutdown_group *shutdown_group)
{
	struct serializer *ser;
	struct ast_taskprocessor_listener *listener;
	struct ast_taskprocessor *tps;

	ser = serializer_create(pool, shutdown_group);
	if (!ser) {
		return NULL;
	}

	listener = ast_taskprocessor_listener_alloc(&serializer_tps_listener_callbacks, ser);
	if (!listener) {
		ao2_ref(ser, -1);
		return NULL;
	}

	tps = ast_taskprocessor_create_with_listener(name, listener);
	if (!tps) {
		/* ser ref transferred to listener but not cleaned without tps */
		ao2_ref(ser, -1);
	} else if (shutdown_group) {
		ast_serializer_shutdown_group_inc(shutdown_group);
	}

	ao2_ref(listener, -1);
	return tps;
}

struct ast_taskprocessor *ast_taskpool_serializer(const char *name, struct ast_taskpool *pool)
{
	return ast_taskpool_serializer_group(name, pool, NULL);
}

/*!
 * \internal An empty task callback, used to ensure the serializer does not
 * go empty. */
static int taskpool_serializer_empty_task(void *data)
{
	return 0;
}

/* ABI compatibility: Provide actual function symbol for external modules */
#undef ast_taskpool_serializer_push_wait
int ast_taskpool_serializer_push_wait(struct ast_taskprocessor *serializer, int (*task)(void *data), void *data);

int ast_taskpool_serializer_push_wait(struct ast_taskprocessor *serializer, int (*task)(void *data), void *data)
{
	return __ast_taskpool_serializer_push_wait(serializer, task, data, NULL, 0, NULL);
}

int __ast_taskpool_serializer_push_wait(struct ast_taskprocessor *serializer, int (*task)(void *data), void *data,
	const char *file, int line, const char *function)
{
	struct ast_taskprocessor_listener *listener = ast_taskprocessor_listener(serializer);
	struct serializer *ser = ast_taskprocessor_listener_get_user_data(listener);
	struct ast_taskprocessor *prior_serializer;
	struct taskpool_sync_task sync_task;

	/* If not in a taskpool taskprocessor we can just queue the task like normal and
	 * wait. */
	if (!ast_taskpool_get_current()) {
		if (taskpool_sync_task_init(&sync_task, task, data)) {
			return -1;
		}

		if (__ast_taskprocessor_push(serializer, taskpool_sync_task, &sync_task, file, line, function)) {
			taskpool_sync_task_cleanup(&sync_task);
			return -1;
		}

		ast_mutex_lock(&sync_task.lock);
		while (!sync_task.complete) {
			ast_cond_wait(&sync_task.cond, &sync_task.lock);
		}
		ast_mutex_unlock(&sync_task.lock);

		taskpool_sync_task_cleanup(&sync_task);
		return sync_task.fail;
	}

	/* It is possible that we are already executing within a serializer, so stash the existing
	 * away so we can restore it.
	 */
	prior_serializer = ast_taskpool_serializer_get_current();

	ao2_lock(ser);

	/* There are two cases where we can or have to directly execute this task:
	 * 1. There are no other tasks in the serializer
	 * 2. We are already in the serializer
	 * In the second case if we don't execute the task now, we will deadlock waiting
	 * on it as it will never occur.
	 */
	if (!ast_taskprocessor_size(serializer) || prior_serializer == serializer) {
		ast_threadstorage_set_ptr(&current_taskpool_serializer, serializer);
		sync_task.fail = task(data);
		ao2_unlock(ser);
		ast_threadstorage_set_ptr(&current_taskpool_serializer, prior_serializer);
		return sync_task.fail;
	}

	if (taskpool_sync_task_init(&sync_task, task, data)) {
		ao2_unlock(ser);
		return -1;
	}

	/* First we queue the serialized task */
	if (__ast_taskprocessor_push(serializer, taskpool_sync_task, &sync_task, file, line, function)) {
		taskpool_sync_task_cleanup(&sync_task);
		ao2_unlock(ser);
		return -1;
	}

	/* Next we queue the empty task to ensure the serializer doesn't reach empty, this
	 * stops two tasks from being queued for the same serializer at the same time.
	 */
	if (ast_taskprocessor_push(serializer, taskpool_serializer_empty_task, NULL)) {
		taskpool_sync_task_cleanup(&sync_task);
		ao2_unlock(ser);
		return -1;
	}

	/* Now we execute the tasks on the serializer until our sync task is complete */
	ast_threadstorage_set_ptr(&current_taskpool_serializer, serializer);
	while (!sync_task.complete) {
		/* If the serializer is suspended wait until it unsuspends */
		while (ser->suspended == SERIALIZER_SUSPENDED) {
			ast_cond_wait(&ser->cond,  ao2_object_get_lockaddr(ser));
		}

		/* The sync task is guaranteed to be executed, so doing a while loop on the complete
		 * flag is safe.
		 */
		ast_taskprocessor_execute(serializer);
	}
	taskpool_sync_task_cleanup(&sync_task);
	ao2_unlock(ser);

	ast_threadstorage_set_ptr(&current_taskpool_serializer, prior_serializer);

	return sync_task.fail;
}

int ast_taskpool_serializer_suspend(struct ast_taskprocessor *serializer)
{
	struct ast_taskprocessor_listener *listener = ast_taskprocessor_listener(serializer);
	struct serializer *ser = ast_taskprocessor_listener_get_user_data(listener);

	/* This suspension process works by marking the serializer as suspended while
	 * holding its lock. Tasks of the serializer are only ever executed with this
	 * lock held, both by the taskpool task handling its queue (execute_tasks) and
	 * by a synchronous task wait, so once we hold it no thread is executing them
	 * and none will until the serializer is unsuspended. No taskpool taskprocessor
	 * is needed to suspend, so this can not block on a busy taskpool.
	 *
	 * Tasks already queued are not executed first, they stay queued along with any
	 * queued afterwards. If a taskpool task handling the queue is waiting to run
	 * it will find the serializer suspended, execute nothing and not get requeued.
	 * For the case where a synchronous task wait is in progress it is instead
	 * paused temporarily. Once the serializer is unsuspended a new execution task
	 * is queued into the taskpool to resume execution, if the previous one is gone,
	 * and any paused synchronous task waits are awoken to resume their own
	 * execution as well. This approach minimizes the number of threads that are
	 * paused waiting, nominally to 0.
	 */

	if (ast_taskpool_get_current()) {
		return -1;
	}

	ao2_lock(ser);

	/* If the serializer is already suspended, just return immediately.
	 * This mirrors the original behavior from PJSIP.
	 */
	if (ser->suspended != SERIALIZER_UNSUSPENDED) {
		ao2_unlock(ser);
		return 0;
	}

	/* We queue the empty task to ensure the serializer doesn't reach empty, this
	 * prevents any threads from queueing up a taskpool task that executes the
	 * serializer while it is suspended. If the serializer was empty then queueing
	 * the empty task queues a taskpool task itself, which is handled like one
	 * that was already waiting to run.
	 */
	if (ast_taskprocessor_push(serializer, taskpool_serializer_empty_task, NULL)) {
		ao2_unlock(ser);
		return -1;
	}

	ser->suspended = SERIALIZER_SUSPENDED;

	ao2_unlock(ser);

	return 0;
}

int ast_taskpool_serializer_unsuspend(struct ast_taskprocessor *serializer)
{
	struct ast_taskprocessor_listener *listener = ast_taskprocessor_listener(serializer);
	struct serializer *ser = ast_taskprocessor_listener_get_user_data(listener);

	if (ast_taskpool_get_current()) {
		return -1;
	}

	ao2_lock(ser);

	if (ser->suspended != SERIALIZER_SUSPENDED) {
		ao2_unlock(ser);
		return 0;
	}

	ser->suspended = SERIALIZER_UNSUSPENDED;

	/* Notify any other interested threads that this one has awoken */
	ast_cond_broadcast(&ser->cond);

	/* And now we kick off handling of the queued tasks once again, but only if
	 * no taskpool task is going to do it.
	 *
	 * The serializer was suspended without waiting for the taskpool task
	 * (execute_tasks) handling its queue, and the empty task queued by the
	 * suspension ensured there was one. There are two cases:
	 * 1. It ran while the serializer was suspended. It executed nothing, was
	 *    not requeued and set execute_on_unsuspend, so we queue a new one.
	 * 2. It has not run yet, as the taskpool taskprocessor it is queued on is
	 *    busy. It will execute the queued tasks when it runs. Queueing another
	 *    one would leave two taskpool tasks for the same serializer, each of
	 *    them getting requeued for as long as tasks remain.
	 */
	if (ser->execute_on_unsuspend) {
		ser->execute_on_unsuspend = 0;
		if (ast_taskpool_push(ser->pool, execute_tasks, ao2_bump(serializer))) {
			ast_taskprocessor_unreference(serializer);
		}
	}

	ao2_unlock(ser);

	return 0;
}

/*!
 * \internal
 * \brief Clean up resources on Asterisk shutdown
 */
static void taskpool_shutdown(void)
{
	if (sched) {
		ast_sched_context_destroy(sched);
		sched = NULL;
	}
}

int ast_taskpool_init(void)
{
	sched = ast_sched_context_create();
	if (!sched) {
		return -1;
	}

	if (ast_sched_start_thread(sched)) {
		return -1;
	}

	ast_register_cleanup(taskpool_shutdown);

	return 0;
}
