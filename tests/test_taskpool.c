/*
 * Asterisk -- An open source telephony toolkit.
 *
 * Copyright (C) 2025, Sangoma Technologies Inc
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

/*!
 * \file
 * \brief taskpool unit tests
 *
 * \author Joshua Colp <jcolp@sangoma.com>
 *
 */

/*** MODULEINFO
	<depend>TEST_FRAMEWORK</depend>
	<support_level>core</support_level>
 ***/

#include "asterisk.h"

#include "asterisk/astobj2.h"
#include "asterisk/lock.h"
#include "asterisk/logger.h"
#include "asterisk/module.h"
#include "asterisk/taskprocessor.h"
#include "asterisk/test.h"
#include "asterisk/taskpool.h"
#include "asterisk/cli.h"

struct test_data {
	ast_mutex_t lock;
	ast_cond_t cond;
	int executed;
	struct ast_taskprocessor *taskprocessor;
	void *test_specific_data;
};

static struct test_data *test_alloc(void)
{
	struct test_data *td = ast_calloc(1, sizeof(*td));
	if (!td) {
		return NULL;
	}
	ast_mutex_init(&td->lock);
	ast_cond_init(&td->cond, NULL);
	return td;
}

static void test_destroy(struct test_data *td)
{
	ast_mutex_destroy(&td->lock);
	ast_cond_destroy(&td->cond);
	ast_free(td);
}

static int simple_task(void *data)
{
	struct test_data *td = data;
	SCOPED_MUTEX(lock, &td->lock);
	td->taskprocessor = ast_taskpool_serializer_get_current();
	td->executed = 1;
	ast_cond_signal(&td->cond);
	return 0;
}

AST_TEST_DEFINE(taskpool_push)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 1,
		.initial_size = 1,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct timeval start;
	struct timespec end;

	switch (cmd) {
	case TEST_INIT:
		info->name = "push";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool pushing test";
		info->description =
			"Pushes a single task into a taskpool asynchronously and ensures it is executed.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	if (ast_taskpool_push(pool, simple_task, td)) {
		goto end;
	}

	/* It should not take more than 5 seconds for a single simple task to execute */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

end:
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

AST_TEST_DEFINE(taskpool_push_synchronous)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 1,
		.initial_size = 1,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;

	switch (cmd) {
	case TEST_INIT:
		info->name = "push_synchronous";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool synchronous pushing test";
		info->description =
			"Pushes a single task into a taskpool synchronously and ensures it is executed.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	if (ast_taskpool_push_wait(pool, simple_task, td)) {
		goto end;
	}

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

end:
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

AST_TEST_DEFINE(taskpool_push_serializer)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 1,
		.initial_size = 1,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct ast_taskprocessor *serializer = NULL;
	struct timeval start;
	struct timespec end;

	switch (cmd) {
	case TEST_INIT:
		info->name = "push_serializer";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool serializer pushing test";
		info->description =
			"Pushes a single task into a taskpool serializer and ensures it is executed.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	serializer = ast_taskpool_serializer("serializer", pool);
	if (!serializer) {
		goto end;
	}

	if (ast_taskprocessor_push(serializer, simple_task, td)) {
		goto end;
	}

	/* It should not take more than 5 seconds for a single simple task to execute */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

	if (td->taskprocessor != serializer) {
		ast_test_status_update(test, "Expected taskprocessor to be same as serializer but it was not\n");
		res = AST_TEST_FAIL;
	}

end:
	ast_taskprocessor_unreference(serializer);
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

AST_TEST_DEFINE(taskpool_push_serializer_synchronous)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 1,
		.initial_size = 1,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct ast_taskprocessor *serializer = NULL;

	switch (cmd) {
	case TEST_INIT:
		info->name = "push_serializer_synchronous";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool serializer synchronous pushing test";
		info->description =
			"Pushes a single task into a taskpool serializer synchronously and ensures it is executed.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	serializer = ast_taskpool_serializer("serializer", pool);
	if (!serializer) {
		goto end;
	}

	if (ast_taskpool_serializer_push_wait(serializer, simple_task, td)) {
		goto end;
	}

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

	if (td->taskprocessor != serializer) {
		ast_test_status_update(test, "Expected taskprocessor to be same as serializer but it was not\n");
		res = AST_TEST_FAIL;
	}

end:
	ast_taskprocessor_unreference(serializer);
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

static int requeue_task(void *data)
{
	return ast_taskpool_serializer_push_wait(ast_taskpool_serializer_get_current(), simple_task, data);
}

AST_TEST_DEFINE(taskpool_push_serializer_synchronous_requeue)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 1,
		.initial_size = 1,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct ast_taskprocessor *serializer = NULL;

	switch (cmd) {
	case TEST_INIT:
		info->name = "push_serializer_synchronous_requeue";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool serializer synchronous requeueing test";
		info->description =
			"Pushes a single task into a taskpool serializer synchronously and ensures it is requeued and executed.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	serializer = ast_taskpool_serializer("serializer", pool);
	if (!serializer) {
		goto end;
	}

	if (ast_taskpool_serializer_push_wait(serializer, requeue_task, td)) {
		goto end;
	}

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

	if (td->taskprocessor != serializer) {
		ast_test_status_update(test, "Expected taskprocessor to be same as serializer but it was not\n");
		res = AST_TEST_FAIL;
	}

end:
	ast_taskprocessor_unreference(serializer);
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

AST_TEST_DEFINE(taskpool_push_grow)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 1,
		.minimum_size = 0,
		.initial_size = 0,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct timeval start;
	struct timespec end;

	switch (cmd) {
	case TEST_INIT:
		info->name = "push_grow";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool pushing test with auto-grow enabled";
		info->description =
			"Pushes a single task into a taskpool asynchronously, ensures it is executed and the pool grows.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	if (ast_taskpool_taskprocessors_count(pool) != 0) {
		ast_test_status_update(test, "Expected taskpool to have 0 taskprocessors but it has %zu\n", ast_taskpool_taskprocessors_count(pool));
		res = AST_TEST_FAIL;
		goto end;
	}

	if (ast_taskpool_push(pool, simple_task, td)) {
		goto end;
	}

	if (ast_taskpool_taskprocessors_count(pool) != 1) {
		ast_test_status_update(test, "Expected taskpool to have 1 taskprocessor but it has %zu\n", ast_taskpool_taskprocessors_count(pool));
		res = AST_TEST_FAIL;
		goto end;
	}

	/* It should not take more than 5 seconds for a single simple task to execute */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

end:
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

AST_TEST_DEFINE(taskpool_push_shrink)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 1,
		.auto_increment = 1,
		.minimum_size = 0,
		.initial_size = 0,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct timeval start;
	struct timespec end;
	int iterations = 0;

	switch (cmd) {
	case TEST_INIT:
		info->name = "push_shrink";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool pushing test with auto-shrink enabled";
		info->description =
			"Pushes a single task into a taskpool asynchronously, ensures it is executed and the pool shrinks.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	if (ast_taskpool_taskprocessors_count(pool) != 0) {
		ast_test_status_update(test, "Expected taskpool to have 0 taskprocessors but it has %zu\n", ast_taskpool_taskprocessors_count(pool));
		res = AST_TEST_FAIL;
		goto end;
	}

	if (ast_taskpool_push(pool, simple_task, td)) {
		res = AST_TEST_FAIL;
		goto end;
	}

	if (ast_taskpool_taskprocessors_count(pool) != 1) {
		ast_test_status_update(test, "Expected taskpool to have 1 taskprocessor but it has %zu\n", ast_taskpool_taskprocessors_count(pool));
		res = AST_TEST_FAIL;
		goto end;
	}

	/* We give 10 seconds for the pool to shrink back to normal, but if it happens earlier we
	 * stop our check early.
	 */
	ast_mutex_lock(&td->lock);
	do {
		start = ast_tvnow();
		end.tv_sec = start.tv_sec + 1;
		end.tv_nsec = start.tv_usec * 1000;

		if (ast_cond_timedwait(&td->cond, &td->lock, &end) == ETIMEDOUT) {
			iterations++;
		}
	} while (ast_taskpool_taskprocessors_count(pool) != 0 && iterations != 10);

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

	if (ast_taskpool_taskprocessors_count(pool) != 0) {
		ast_test_status_update(test, "Expected taskpool to have 0 taskprocessors but it has %zu\n", ast_taskpool_taskprocessors_count(pool));
		res = AST_TEST_FAIL;
		goto end;
	}

end:
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

static int noop_task(void *data)
{
	return 0;
}

/*! \brief Outlives idle_timeout on a dynamic taskprocessor, then pushes to the pool like execute_tasks does */
static int push_after_idle_timeout_task(void *data)
{
	struct test_data *td = data;
	int res;

	sleep(3);

	/* Takes the pool lock, so this deadlocks if the shrink is joining this thread */
	if (ast_taskpool_taskprocessors_count(td->test_specific_data) != 1) {
		/* The shrink removed this taskprocessor while it was executing */
		res = -2;
	} else {
		res = ast_taskpool_push(td->test_specific_data, noop_task, NULL) ? -1 : 1;
	}

	ast_mutex_lock(&td->lock);
	td->executed = res;
	ast_cond_signal(&td->cond);
	ast_mutex_unlock(&td->lock);
	return 0;
}

AST_TEST_DEFINE(taskpool_push_shrink_while_executing)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 1,
		.auto_increment = 1,
		.minimum_size = 0,
		.initial_size = 0,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct timeval start;
	struct timespec end;

	switch (cmd) {
	case TEST_INIT:
		info->name = "push_shrink_while_executing";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool shrink does not remove a taskprocessor executing a task";
		info->description =
			"Runs a task on a dynamic taskprocessor for longer than the idle timeout, then\n"
			"has the task push to the pool. The shrink must not remove the taskprocessor\n"
			"while it is executing, and the push must not deadlock against the shrink.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		res = AST_TEST_FAIL;
		goto end;
	}
	td->test_specific_data = pool;

	if (ast_taskpool_push(pool, push_after_idle_timeout_task, td)) {
		res = AST_TEST_FAIL;
		goto end;
	}

	/* The task sleeps 3 seconds, so 10 seconds is plenty unless it is deadlocked */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 10;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (td->executed != 1) {
		ast_test_status_update(test, "Task running past the idle timeout %s\n",
			!td->executed ? "deadlocked against the pool shrink" :
			td->executed == -2 ? "was removed by the shrink while executing" : "failed to push");
		if (!td->executed) {
			/* The pool and its threads are deadlocked, shutting it down would hang the test run */
			return AST_TEST_FAIL;
		}
		res = AST_TEST_FAIL;
	}

end:
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

AST_TEST_DEFINE(taskpool_serializer_suspension)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskprocessor *serializer = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 1,
		.initial_size = 1,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct timeval start;
	struct timespec end;

	switch (cmd) {
	case TEST_INIT:
		info->name = "serializer_suspension";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool serializer suspension test";
		info->description =
			"Pushes a single task into a taskpool serializer asynchronously while suspended, and ensures it only executes after unsuspension.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	serializer = ast_taskpool_serializer("serializer", pool);
	if (!serializer) {
		goto end;
	}

	ast_taskpool_serializer_suspend(serializer);

	if (ast_taskprocessor_push(serializer, simple_task, td)) {
		goto end;
	}

	/* Give 5 seconds to ensure the task isn't executed */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (td->executed) {
		ast_test_status_update(test, "Expected simple task to not be executed but it was\n");
		res = AST_TEST_FAIL;
	}

	ast_taskpool_serializer_unsuspend(serializer);

	/* Give 5 seconds to ensure the task is executed */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

end:
	ast_taskprocessor_unreference(serializer);
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

AST_TEST_DEFINE(taskpool_serializer_multiple_suspension)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskprocessor *serializer = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 1,
		.initial_size = 1,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct timeval start;
	struct timespec end;

	switch (cmd) {
	case TEST_INIT:
		info->name = "serializer_multiple_suspension";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool serializer multiple suspension test";
		info->description =
			"Pushes a single task into a taskpool serializer asynchronously while suspended multiple times, and ensures it only executes after unsuspension.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	serializer = ast_taskpool_serializer("serializer", pool);
	if (!serializer) {
		goto end;
	}

	ast_taskpool_serializer_suspend(serializer);
	ast_taskpool_serializer_suspend(serializer);

	if (ast_taskprocessor_push(serializer, simple_task, td)) {
		goto end;
	}

	/* Give 5 seconds to ensure the task isn't executed */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (td->executed) {
		ast_test_status_update(test, "Expected simple task to not be executed but it was\n");
		res = AST_TEST_FAIL;
	}

	ast_taskpool_serializer_unsuspend(serializer);
	ast_taskpool_serializer_unsuspend(serializer);

	/* Give 5 seconds to ensure the task is executed */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

end:
	ast_taskprocessor_unreference(serializer);
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

static int cascade_task(void *data)
{
	struct test_data *td = data;

	if (ast_taskpool_serializer_push_wait(td->test_specific_data, simple_task, td)) {
		return -1;
	}

	return 0;
}

AST_TEST_DEFINE(taskpool_serializer_push_wait_while_suspended_from_other_serializer)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskprocessor *suspended_serializer = NULL;
	struct ast_taskprocessor *push_serializer = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 1,
		.initial_size = 1,
		.max_size = 1,
	};
	enum ast_test_result_state res = AST_TEST_PASS;
	struct timeval start;
	struct timespec end;

	switch (cmd) {
	case TEST_INIT:
		info->name = "serializer_push_wait_while_suspended_from_other_serializer";
		info->category = "/main/taskpool/";
		info->summary = "Taskpool serializer push wait while suspended from other serializer test";
		info->description =
			"Pushes a single task into a taskpool serializer synchronously from another serializer while suspended, and ensures it only executes after unsuspension.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}
	td = test_alloc();
	if (!td) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto end;
	}

	suspended_serializer = ast_taskpool_serializer("suspended_serializer", pool);
	if (!suspended_serializer) {
		goto end;
	}

	td->test_specific_data = suspended_serializer;

	push_serializer = ast_taskpool_serializer("push_serializer", pool);
	if (!push_serializer) {
		goto end;
	}

	ast_taskpool_serializer_suspend(suspended_serializer);

	/* We push a task to the unsuspended serializer which will push a task to the suspended serializer
	 * in a synchronous fashion. That task can not execute until the suspended serializer becomes
	 * unsuspended.
	 */
	if (ast_taskprocessor_push(push_serializer, cascade_task, td)) {
		goto end;
	}

	/* Give 5 seconds to ensure the task isn't executed */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (td->executed) {
		ast_test_status_update(test, "Expected simple task to not be executed but it was\n");
		res = AST_TEST_FAIL;
	}

	ast_taskpool_serializer_unsuspend(suspended_serializer);

	/* Give 5 seconds to ensure the task is executed */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (!td->executed && ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	if (!td->executed) {
		ast_test_status_update(test, "Expected simple task to be executed but it was not\n");
		res = AST_TEST_FAIL;
	}

end:
	ast_taskprocessor_unreference(suspended_serializer);
	ast_taskprocessor_unreference(push_serializer);
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return res;
}

struct efficiency_task_data {
	struct ast_taskpool *pool;
	int num_tasks_executed;
	int shutdown;
};

static int efficiency_task(void *data)
{
	struct efficiency_task_data *etd = data;

	if (etd->shutdown) {
		ao2_ref(etd->pool, -1);
		return 0;
	}

	ast_atomic_fetchadd_int(&etd->num_tasks_executed, +1);

	if (ast_taskpool_push(etd->pool, efficiency_task, etd)) {
		ao2_ref(etd->pool, -1);
		return -1;
	}

	return 0;
}

static char *handle_cli_taskpool_push_efficiency(struct ast_cli_entry *e, int cmd, struct ast_cli_args *a)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 5,
		.initial_size = 5,
		.max_size = 5,
	};
	struct efficiency_task_data etd = {
		.pool = NULL,
		.num_tasks_executed = 0,
		.shutdown = 0,
	};
	struct timeval start;
	struct timespec end;
	int i;

	switch (cmd) {
	case CLI_INIT:
		e->command = "taskpool push efficiency";
		e->usage =
			"Usage: taskpool push efficiency\n"
			"       Pushes 200 tasks to a taskpool and measures\n"
			"       the number of tasks executed within 30 seconds.\n";
		return NULL;
	case CLI_GENERATE:
		return NULL;
	}

	td = test_alloc();
	if (!td) {
		return CLI_SUCCESS;
	}

	pool = ast_taskpool_create("taskpool_push_efficiency", &options);
	if (!pool) {
		goto end;
	}

	etd.pool = pool;

	/* Push in 200 tasks, cause why not */
	for (i = 0; i < 200; i++) {
		/* Ensure that the task has a reference to the pool */
		ao2_bump(pool);
		if (ast_taskpool_push(pool, efficiency_task, &etd)) {
			goto end;
		}
	}

	/* Wait for 30 seconds */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 30;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	/* Give the total tasks executed, and tell each task to not requeue */
	ast_cli(a->fd, "Total tasks executed in 30 seconds: %d (%d per second)\n", etd.num_tasks_executed, etd.num_tasks_executed / 30);

end:
	etd.shutdown = 1;
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return CLI_SUCCESS;
}

struct serializer_efficiency_task_data {
	struct ast_taskprocessor *serializer[2];
	int *num_tasks_executed;
	int *shutdown;
};

static int serializer_efficiency_task(void *data)
{
	struct serializer_efficiency_task_data *etd = data;
	struct ast_taskprocessor *taskprocessor = etd->serializer[0];

	if (*etd->shutdown) {
		return 0;
	}

	ast_atomic_fetchadd_int(etd->num_tasks_executed, +1);

	/* We ping pong a task between a pair of taskprocessors to ensure that
	 * a single taskprocessor does not receive a thread from the threadpool
	 * exclusively.
	 */
	if (taskprocessor == ast_taskpool_serializer_get_current()) {
		taskprocessor = etd->serializer[1];
	}

	if (ast_taskprocessor_push(taskprocessor,
		serializer_efficiency_task, etd)) {
		return -1;
	}

	return 0;
}

static char *handle_cli_taskpool_push_serializer_efficiency(struct ast_cli_entry *e, int cmd, struct ast_cli_args *a)
{
	struct ast_taskpool *pool = NULL;
	struct test_data *td = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = 5,
		.initial_size = 5,
		.max_size = 5,
	};
	struct serializer_efficiency_task_data etd[200];
	struct timeval start;
	struct timespec end;
	int i;
	int num_tasks_executed = 0;
	int shutdown = 0;

	switch (cmd) {
	case CLI_INIT:
		e->command = "taskpool push serializer efficiency";
		e->usage =
			"Usage: taskpool push serializer efficiency\n"
			"       Pushes 200 tasks to a taskpool in serializers and measures\n"
			"       the number of tasks executed within 30 seconds.\n";
		return NULL;
	case CLI_GENERATE:
		return NULL;
	}
	td = test_alloc();
	if (!td) {
		return CLI_SUCCESS;
	}

	memset(&etd, 0, sizeof(etd));

	pool = ast_taskpool_create("taskpool_push_serializer_efficiency", &options);
	if (!pool) {
		goto end;
	}

	/* We create 400 (200 pairs) of serializers */
	for (i = 0; i < 200; i++) {
		char serializer_name[AST_TASKPROCESSOR_MAX_NAME + 1];

		ast_taskprocessor_build_name(serializer_name, sizeof(serializer_name), "serializer%d", i);
		etd[i].serializer[0] = ast_taskpool_serializer(serializer_name, pool);
		if (!etd[i].serializer[0]) {
			goto end;
		}

		ast_taskprocessor_build_name(serializer_name, sizeof(serializer_name), "serializer%d", i);
		etd[i].serializer[1] = ast_taskpool_serializer(serializer_name, pool);
		if (!etd[i].serializer[1]) {
			goto end;
		}

		etd[i].num_tasks_executed = &num_tasks_executed;
		etd[i].shutdown = &shutdown;
	}

	/* And once created we push in 200 tasks */
	for (i = 0; i < 200; i++) {
		if (ast_taskprocessor_push(etd[i].serializer[0], serializer_efficiency_task, &etd[i])) {
			goto end;
		}
	}

	/* Wait for 30 seconds */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 30;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&td->lock);
	while (ast_cond_timedwait(&td->cond, &td->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&td->lock);

	/* Give the total tasks executed, and tell each task to not requeue */
	ast_cli(a->fd, "Total tasks executed in 30 seconds: %d (%d per second)\n", num_tasks_executed, num_tasks_executed / 30);
	shutdown = 1;

end:
	/* We need to unreference each serializer */
	for (i = 0; i < 200; i++) {
		ast_taskprocessor_unreference(etd[i].serializer[0]);
		ast_taskprocessor_unreference(etd[i].serializer[1]);
	}
	ast_taskpool_shutdown(pool);
	test_destroy(td);
	return CLI_SUCCESS;
}

#define SEL_POOL 4

struct sel_data {
	ast_mutex_t lock;
	ast_cond_t cond;
	int blocker_running;
	int blocker_release;
	int blocker_done;
	int probe_ran;
};

static int sel_blocking_task(void *data)
{
	struct sel_data *sd = data;

	ast_mutex_lock(&sd->lock);
	sd->blocker_running = 1;
	ast_cond_broadcast(&sd->cond);
	while (!sd->blocker_release) {
		ast_cond_wait(&sd->cond, &sd->lock);
	}
	sd->blocker_done = 1;
	ast_cond_broadcast(&sd->cond);
	ast_mutex_unlock(&sd->lock);
	return 0;
}

static int sel_probe_task(void *data)
{
	struct sel_data *sd = data;

	ast_mutex_lock(&sd->lock);
	sd->probe_ran = 1;
	ast_cond_broadcast(&sd->cond);
	ast_mutex_unlock(&sd->lock);
	return 0;
}

/*!
 * \internal
 * \brief Run the scenario once.
 *
 * \param test The test being run.
 * \param probe_first Create the probe serializer before the blocking task runs.
 * \param label Description of the scenario, used in the test output.
 * \retval 1 the probe task ran
 * \retval 0 the probe task did not run within the timeout
 */
static int sel_run_case(struct ast_test *test, int probe_first, const char *label)
{
	struct ast_taskpool *pool = NULL;
	struct sel_data *sd = NULL;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = SEL_POOL,
		.initial_size = SEL_POOL,
		.max_size = SEL_POOL,
	};
	struct ast_taskprocessor *blocker_ser = NULL;
	struct ast_taskprocessor *probe_ser = NULL;
	int ran = 0;
	int running;
	struct timeval start;
	struct timespec end;

	sd = ast_calloc(1, sizeof(*sd));
	if (!sd) {
		return 0;
	}
	ast_mutex_init(&sd->lock);
	ast_cond_init(&sd->cond, NULL);

	pool = ast_taskpool_create(label, &options);
	if (!pool) {
		ast_test_status_update(test, "%s: could not create pool\n", label);
		goto cleanup;
	}

	blocker_ser = ast_taskpool_serializer("blocker", pool);
	if (!blocker_ser) {
		goto cleanup;
	}

	if (probe_first) {
		probe_ser = ast_taskpool_serializer("probe", pool);
		if (!probe_ser) {
			goto cleanup;
		}
	}

	if (ast_taskprocessor_push(blocker_ser, sel_blocking_task, sd)) {
		goto cleanup;
	}

	/* Wait until the blocker is definitely inside its task. */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 5;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&sd->lock);
	while (!sd->blocker_running
		&& ast_cond_timedwait(&sd->cond, &sd->lock, &end) != ETIMEDOUT) {
	}
	running = sd->blocker_running;
	ast_mutex_unlock(&sd->lock);

	if (!running) {
		ast_test_status_update(test, "%s: blocking task never started\n", label);
		goto release;
	}

	/*
	 * With probe_first == 0 the probe serializer is created here, while one
	 * executor is already busy and three are free.
	 */
	if (!probe_first) {
		probe_ser = ast_taskpool_serializer("probe", pool);
		if (!probe_ser) {
			goto release;
		}
	}

	if (ast_taskprocessor_push(probe_ser, sel_probe_task, sd)) {
		goto release;
	}

	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 3;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&sd->lock);
	while (!sd->probe_ran
		&& ast_cond_timedwait(&sd->cond, &sd->lock, &end) != ETIMEDOUT) {
	}
	ran = sd->probe_ran;
	ast_mutex_unlock(&sd->lock);

	ast_test_status_update(test,
		"%s: one executor busy, %d of %d free -> probe %s\n",
		label, SEL_POOL - 1, SEL_POOL,
		ran ? "ran on a free executor" : "did NOT run within 3s");

release:
	/* Wait for the blocking task to leave so the pool is idle before shutdown */
	start = ast_tvnow();
	end.tv_sec = start.tv_sec + 3;
	end.tv_nsec = start.tv_usec * 1000;

	ast_mutex_lock(&sd->lock);
	sd->blocker_release = 1;
	ast_cond_broadcast(&sd->cond);
	while (!sd->blocker_done
		&& ast_cond_timedwait(&sd->cond, &sd->lock, &end) != ETIMEDOUT) {
	}
	ast_mutex_unlock(&sd->lock);

cleanup:
	ast_taskprocessor_unreference(blocker_ser);
	ast_taskprocessor_unreference(probe_ser);
	if (pool) {
		ast_taskpool_shutdown(pool);
	}
	if (sd) {
		ast_mutex_destroy(&sd->lock);
		ast_cond_destroy(&sd->cond);
		ast_free(sd);
	}
	return ran;
}

AST_TEST_DEFINE(taskpool_selector_skips_busy_executor)
{
	int ran_after;
	int ran_before;

	switch (cmd) {
	case TEST_INIT:
		info->name = "selector_skips_busy_executor";
		info->category = "/main/taskpool/";
		info->summary = "A task should not be assigned to an executor that is busy";
		info->description =
			"Occupies one executor of a four-executor pool with a task that "
			"blocks until released, then pushes a trivial task on a different "
			"serializer while three executors are free. Runs the scenario "
			"twice: once with the second serializer created after the blocking "
			"task is already running, and once with it created beforehand, so "
			"the result cannot be attributed to both serializers having been "
			"created while the pool was idle.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	ran_after = sel_run_case(test, 0, "serializer created while an executor is busy");
	ran_before = sel_run_case(test, 1, "serializer created while the pool is idle");

	if (!ran_after || !ran_before) {
		ast_test_status_update(test,
			"a trivial task was queued behind the blocked executor while %d "
			"executors were free\n", SEL_POOL - 1);
		return AST_TEST_FAIL;
	}

	return AST_TEST_PASS;
}

/*! Number of blocking tasks, and of taskprocessors of the requeue taskpools */
#define STALL_BLOCKERS 3
#define STALL_PROBES 2
#define STALL_PROBE_TASKS 6
/*! How long, in seconds, the tests wait for tasks that should execute */
#define STALL_WAIT 3
/*! How long, in microseconds, a probe task stays inside its task */
#define STALL_PROBE_ACTIVE_US 2000

struct stall_data {
	ast_mutex_t lock;
	ast_cond_t cond;
	/*! Number of blocking tasks that are inside their task */
	int blockers_running;
	/*! Number of blocking tasks that have returned */
	int blockers_done;
	/*! Which blocking tasks have been told to return */
	int release[STALL_BLOCKERS];
	/*! The watchdog thread has been told to stop */
	int watchdog_stop;
	/*! Number of probe tasks that have executed */
	int probes_ran;
	/*! For each serializer, the sequence number of the task expected next */
	int next_seq[STALL_PROBES];
	/*! For each serializer, a task of it is executing */
	int running[STALL_PROBES];
	/*! How many times each probe task executed */
	int executed[STALL_PROBES][STALL_PROBE_TASKS];
	/*! Number of probe tasks that executed out of order for their serializer */
	int out_of_order;
	/*! Number of probe tasks that executed while another of their serializer was */
	int overlapped;
};

struct stall_blocker {
	struct stall_data *sd;
	int id;
};

struct stall_probe {
	struct stall_data *sd;
	/*! The serializer it belongs to */
	int ser;
	/*! Its position among the tasks of that serializer */
	int seq;
};

static struct stall_data *stall_data_alloc(void)
{
	struct stall_data *sd = ast_calloc(1, sizeof(*sd));

	if (sd) {
		ast_mutex_init(&sd->lock);
		ast_cond_init(&sd->cond, NULL);
	}
	return sd;
}

static void stall_data_free(struct stall_data *sd)
{
	if (sd) {
		ast_mutex_destroy(&sd->lock);
		ast_cond_destroy(&sd->cond);
		ast_free(sd);
	}
}

static int stall_blocking_task(void *data)
{
	struct stall_blocker *blocker = data;
	struct stall_data *sd = blocker->sd;

	ast_mutex_lock(&sd->lock);
	sd->blockers_running++;
	ast_cond_broadcast(&sd->cond);
	while (!sd->release[blocker->id]) {
		ast_cond_wait(&sd->cond, &sd->lock);
	}
	sd->blockers_done++;
	ast_cond_broadcast(&sd->cond);
	ast_mutex_unlock(&sd->lock);
	return 0;
}

static int stall_probe_task(void *data)
{
	struct stall_probe *probe = data;
	struct stall_data *sd = probe->sd;

	ast_mutex_lock(&sd->lock);
	if (sd->running[probe->ser]) {
		sd->overlapped++;
	}
	sd->running[probe->ser] = 1;
	if (sd->next_seq[probe->ser] != probe->seq) {
		sd->out_of_order++;
	}
	sd->next_seq[probe->ser] = probe->seq + 1;
	sd->executed[probe->ser][probe->seq]++;
	ast_mutex_unlock(&sd->lock);

	/* Stay inside the task for a moment, so that if another task of the same
	 * serializer were wrongly executed at the same time it would be seen.
	 */
	usleep(STALL_PROBE_ACTIVE_US);

	ast_mutex_lock(&sd->lock);
	sd->running[probe->ser] = 0;
	sd->probes_ran++;
	ast_cond_broadcast(&sd->cond);
	ast_mutex_unlock(&sd->lock);
	return 0;
}

/*!
 * \internal
 * \brief Wait up to the given number of seconds for a counter to reach a value
 *
 * \note The lock of the stall data must not be held.
 *
 * \return The value of the counter when the wait ended
 */
static int stall_wait_for(struct stall_data *sd, int *counter, int expected, int seconds)
{
	struct timeval start = ast_tvnow();
	struct timespec end = {
		.tv_sec = start.tv_sec + seconds,
		.tv_nsec = start.tv_usec * 1000,
	};
	int value;

	ast_mutex_lock(&sd->lock);
	while (*counter < expected
		&& ast_cond_timedwait(&sd->cond, &sd->lock, &end) != ETIMEDOUT) {
	}
	value = *counter;
	ast_mutex_unlock(&sd->lock);

	return value;
}

static void stall_release(struct stall_data *sd, int id)
{
	ast_mutex_lock(&sd->lock);
	sd->release[id] = 1;
	ast_cond_broadcast(&sd->cond);
	ast_mutex_unlock(&sd->lock);
}

/*!
 * \internal
 * \brief Release the blocking tasks and wait for them to return
 */
static void stall_release_all(struct stall_data *sd, int blockers_pushed)
{
	int i;

	for (i = 0; i < STALL_BLOCKERS; i++) {
		stall_release(sd, i);
	}
	stall_wait_for(sd, &sd->blockers_done, blockers_pushed, 5);
}

/*!
 * \internal
 * \brief Check that each probe task executed exactly once, in order for its serializer
 *
 * \note To also catch late duplicates this is done once the taskpool is shut down,
 * so all of its threads have finished.
 */
static enum ast_test_result_state stall_check_probes(struct ast_test *test, struct stall_data *sd,
	int sers, int tasks)
{
	enum ast_test_result_state res = AST_TEST_PASS;
	int ser;
	int seq;

	for (ser = 0; ser < sers; ser++) {
		for (seq = 0; seq < tasks; seq++) {
			if (sd->executed[ser][seq] != 1) {
				ast_test_status_update(test, "Task %d of serializer %d executed %d times\n",
					seq, ser, sd->executed[ser][seq]);
				res = AST_TEST_FAIL;
			}
		}
	}
	if (sd->out_of_order) {
		ast_test_status_update(test, "%d tasks executed out of order for their serializer\n",
			sd->out_of_order);
		res = AST_TEST_FAIL;
	}
	if (sd->overlapped) {
		ast_test_status_update(test, "%d tasks executed while another task of their serializer was executing\n",
			sd->overlapped);
		res = AST_TEST_FAIL;
	}

	return res;
}

static enum ast_test_result_state stall_requeue_run(struct ast_test *test, const char *name,
	enum ast_taskpool_selector selector)
{
	struct ast_taskpool *pool = NULL;
	struct stall_data *sd;
	struct stall_blocker blockers[STALL_BLOCKERS];
	struct stall_probe probes[STALL_PROBES][STALL_PROBE_TASKS];
	struct ast_taskprocessor *probe_ser[STALL_PROBES] = { NULL, };
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 0,
		.minimum_size = STALL_BLOCKERS,
		.initial_size = STALL_BLOCKERS,
		.max_size = STALL_BLOCKERS,
		.selector = selector,
	};
	enum ast_test_result_state res = AST_TEST_FAIL;
	int total = STALL_PROBES * STALL_PROBE_TASKS;
	int blockers_pushed = 0;
	int ran;
	int i;
	int seq;

	sd = stall_data_alloc();
	if (!sd) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(name, &options);
	if (!pool) {
		goto cleanup;
	}

	for (i = 0; i < STALL_PROBES; i++) {
		char ser_name[AST_TASKPROCESSOR_MAX_NAME + 1];

		ast_taskprocessor_build_name(ser_name, sizeof(ser_name), "stall/probe%d", i);
		probe_ser[i] = ast_taskpool_serializer(ser_name, pool);
		if (!probe_ser[i]) {
			goto cleanup;
		}
	}

	for (i = 0; i < STALL_BLOCKERS; i++) {
		blockers[i].sd = sd;
		blockers[i].id = i;
		if (ast_taskpool_push(pool, stall_blocking_task, &blockers[i])) {
			goto release;
		}
		blockers_pushed++;
	}

	/* Each blocking task should start on its own taskprocessor. If one was
	 * queued behind another it waits for it, while a taskprocessor is idle,
	 * unless it is moved.
	 */
	ran = stall_wait_for(sd, &sd->blockers_running, STALL_BLOCKERS, STALL_WAIT);
	if (ran != STALL_BLOCKERS) {
		ast_test_status_update(test, "Only %d of %d blocking tasks started, the rest stayed queued "
			"behind the blocked taskprocessor while another taskprocessor was idle\n",
			ran, STALL_BLOCKERS);
		goto release;
	}

	/* Every taskprocessor is busy, so these end up queued behind all of them.
	 * Each serializer gets several tasks, which must still execute in order and
	 * one at a time once they are moved.
	 */
	for (seq = 0; seq < STALL_PROBE_TASKS; seq++) {
		for (i = 0; i < STALL_PROBES; i++) {
			probes[i][seq].sd = sd;
			probes[i][seq].ser = i;
			probes[i][seq].seq = seq;
			if (ast_taskprocessor_push(probe_ser[i], stall_probe_task, &probes[i][seq])) {
				goto release;
			}
		}
	}

	/* Free up all but one taskprocessor, the first one stays blocked. With more
	 * than one free, tasks of the same serializer could wrongly execute at the
	 * same time, which the probes check for.
	 */
	for (i = 1; i < STALL_BLOCKERS; i++) {
		stall_release(sd, i);
	}

	ran = stall_wait_for(sd, &sd->probes_ran, total, STALL_WAIT);
	if (ran != total) {
		ast_test_status_update(test, "Only %d of %d tasks executed while a taskprocessor was free, "
			"the rest stayed queued behind the blocked taskprocessor\n", ran, total);
		goto release;
	}

	res = AST_TEST_PASS;

release:
	/* Let the blocking tasks return so the taskpool is idle before it is shut down */
	stall_release_all(sd, blockers_pushed);

cleanup:
	for (i = 0; i < STALL_PROBES; i++) {
		ast_taskprocessor_unreference(probe_ser[i]);
	}
	ast_taskpool_shutdown(pool);
	if (res == AST_TEST_PASS) {
		res = stall_check_probes(test, sd, STALL_PROBES, STALL_PROBE_TASKS);
	}
	stall_data_free(sd);
	return res;
}

AST_TEST_DEFINE(taskpool_stalled_taskprocessor_requeue)
{
	switch (cmd) {
	case TEST_INIT:
		info->name = "stalled_taskprocessor_requeue";
		info->category = "/main/taskpool/";
		info->summary = "Tasks queued behind a stalled taskprocessor should not wait for it";
		info->description =
			"Occupies all three taskprocessors of a taskpool with tasks that block "
			"until released, then pushes several tasks to each of a few serializers so "
			"that they are queued behind all of them. Two of the blocking tasks are "
			"then released. All of the serializer tasks must execute on the "
			"taskprocessors that became free, including the ones that were queued "
			"behind the taskprocessor that is still blocked, each exactly once, in "
			"order and one at a time for their serializer.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	return stall_requeue_run(test, info->name, AST_TASKPOOL_SELECTOR_LEAST_FULL);
}

AST_TEST_DEFINE(taskpool_stalled_taskprocessor_requeue_sequential)
{
	switch (cmd) {
	case TEST_INIT:
		info->name = "stalled_taskprocessor_requeue_sequential";
		info->category = "/main/taskpool/";
		info->summary = "Tasks queued behind a stalled taskprocessor should not wait for it, sequential selector";
		info->description =
			"The same as stalled_taskprocessor_requeue, with the taskpool using the "
			"sequential selector.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	return stall_requeue_run(test, info->name, AST_TASKPOOL_SELECTOR_SEQUENTIAL);
}

AST_TEST_DEFINE(taskpool_stalled_taskprocessor_grow)
{
	struct ast_taskpool *pool = NULL;
	struct stall_data *sd;
	struct stall_blocker blocker;
	struct stall_probe probes[STALL_PROBES];
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 0,
		.auto_increment = 1,
		.minimum_size = 1,
		.initial_size = 1,
		.max_size = 2,
	};
	enum ast_test_result_state res = AST_TEST_FAIL;
	int blockers_pushed = 0;
	int ran;
	int i;

	switch (cmd) {
	case TEST_INIT:
		info->name = "stalled_taskprocessor_grow";
		info->category = "/main/taskpool/";
		info->summary = "A taskpool with only stalled taskprocessors should grow";
		info->description =
			"Occupies the only taskprocessor of a taskpool, which is allowed to grow, "
			"with a task that blocks until released, then pushes tasks which end up "
			"queued behind it. The taskpool must grow and execute those tasks, each "
			"exactly once, even though the growth threshold was not reached.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	sd = stall_data_alloc();
	if (!sd) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto cleanup;
	}

	blocker.sd = sd;
	blocker.id = 0;
	if (ast_taskpool_push(pool, stall_blocking_task, &blocker)) {
		goto release;
	}
	blockers_pushed++;

	if (stall_wait_for(sd, &sd->blockers_running, 1, STALL_WAIT) != 1) {
		ast_test_status_update(test, "The blocking task did not start\n");
		goto release;
	}

	/* Not in serializers, so each is its own */
	for (i = 0; i < STALL_PROBES; i++) {
		probes[i].sd = sd;
		probes[i].ser = i;
		probes[i].seq = 0;
		if (ast_taskpool_push(pool, stall_probe_task, &probes[i])) {
			goto release;
		}
	}

	ran = stall_wait_for(sd, &sd->probes_ran, STALL_PROBES, STALL_WAIT);
	if (ran != STALL_PROBES) {
		ast_test_status_update(test, "Only %d of %d tasks executed, the rest stayed queued "
			"behind the blocked taskprocessor\n", ran, STALL_PROBES);
		goto release;
	}

	if (ast_taskpool_taskprocessors_count(pool) != 2) {
		ast_test_status_update(test, "Expected the taskpool to have grown to 2 taskprocessors\n");
		goto release;
	}

	res = AST_TEST_PASS;

release:
	stall_release_all(sd, blockers_pushed);

cleanup:
	ast_taskpool_shutdown(pool);
	if (res == AST_TEST_PASS) {
		res = stall_check_probes(test, sd, STALL_PROBES, 1);
	}
	stall_data_free(sd);
	return res;
}

/*! How long, in seconds, the watchdog lets a blocking task block at most */
#define STALL_WATCHDOG 6

/*!
 * \internal
 * \brief Release the blocking tasks after a while, so a test can't hang on them
 */
static void *stall_watchdog_thread(void *data)
{
	struct stall_data *sd = data;
	struct timeval start = ast_tvnow();
	struct timespec end = {
		.tv_sec = start.tv_sec + STALL_WATCHDOG,
		.tv_nsec = start.tv_usec * 1000,
	};
	int i;

	ast_mutex_lock(&sd->lock);
	while (!sd->watchdog_stop
		&& ast_cond_timedwait(&sd->cond, &sd->lock, &end) != ETIMEDOUT) {
	}
	for (i = 0; i < STALL_BLOCKERS; i++) {
		sd->release[i] = 1;
	}
	ast_cond_broadcast(&sd->cond);
	ast_mutex_unlock(&sd->lock);

	return NULL;
}

AST_TEST_DEFINE(taskpool_stalled_taskprocessor_shrink)
{
	struct ast_taskpool *pool = NULL;
	struct stall_data *sd;
	struct stall_blocker blocker;
	struct stall_probe probe;
	struct ast_taskpool_options options = {
		.version = AST_TASKPOOL_OPTIONS_VERSION,
		.idle_timeout = 1,
		.auto_increment = 1,
		.minimum_size = 0,
		.initial_size = 0,
		.max_size = 2,
	};
	pthread_t watchdog = AST_PTHREADT_NULL;
	enum ast_test_result_state res = AST_TEST_FAIL;
	struct timeval start;
	long elapsed;
	int blockers_pushed = 0;
	int ran;

	switch (cmd) {
	case TEST_INIT:
		info->name = "stalled_taskprocessor_shrink";
		info->category = "/main/taskpool/";
		info->summary = "A stalled taskprocessor should not be removed as idle";
		info->description =
			"Keeps the only, dynamic, taskprocessor of a taskpool blocked in a task "
			"for longer than the idle timeout of the pool, so that nothing is pushed "
			"to it for that long. It must not be removed as idle, as removing it "
			"waits for the blocked task. A task pushed meanwhile must execute "
			"promptly on a new taskprocessor.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	sd = stall_data_alloc();
	if (!sd) {
		return AST_TEST_FAIL;
	}

	pool = ast_taskpool_create(info->name, &options);
	if (!pool) {
		goto cleanup;
	}

	/* If the taskpool waits for the blocking task this releases it, so the test fails
	 * instead of hanging.
	 */
	if (ast_pthread_create(&watchdog, NULL, stall_watchdog_thread, sd)) {
		watchdog = AST_PTHREADT_NULL;
		goto cleanup;
	}

	blocker.sd = sd;
	blocker.id = 0;
	if (ast_taskpool_push(pool, stall_blocking_task, &blocker)) {
		goto release;
	}
	blockers_pushed++;

	if (stall_wait_for(sd, &sd->blockers_running, 1, STALL_WAIT) != 1) {
		ast_test_status_update(test, "The blocking task did not start\n");
		goto release;
	}

	/* Let the taskprocessor go unpushed for longer than the idle timeout, the pool
	 * checks for idle taskprocessors every idle timeout.
	 */
	usleep((options.idle_timeout * 2000 + 500) * 1000);

	start = ast_tvnow();
	probe.sd = sd;
	probe.ser = 0;
	probe.seq = 0;
	if (ast_taskpool_push(pool, stall_probe_task, &probe)) {
		goto release;
	}
	ran = stall_wait_for(sd, &sd->probes_ran, 1, STALL_WAIT);
	elapsed = ast_tvdiff_ms(ast_tvnow(), start);
	if (ran != 1 || elapsed > 1000) {
		ast_test_status_update(test, "A task pushed while a taskprocessor was blocked for longer than "
			"the idle timeout took %ld ms to execute, the taskpool waited for the blocked task\n",
			elapsed);
		goto release;
	}

	if (ast_taskpool_taskprocessors_count(pool) != 2) {
		ast_test_status_update(test, "Expected the blocked taskprocessor to still be in the taskpool\n");
		goto release;
	}

	res = AST_TEST_PASS;

release:
	stall_release_all(sd, blockers_pushed);

cleanup:
	if (watchdog != AST_PTHREADT_NULL) {
		ast_mutex_lock(&sd->lock);
		sd->watchdog_stop = 1;
		ast_cond_broadcast(&sd->cond);
		ast_mutex_unlock(&sd->lock);
		pthread_join(watchdog, NULL);
	}
	ast_taskpool_shutdown(pool);
	if (res == AST_TEST_PASS) {
		res = stall_check_probes(test, sd, 1, 1);
	}
	stall_data_free(sd);
	return res;
}

#define MOVE_TASKS 20000
#define MOVE_ROUNDS 20

struct move_data {
	ast_mutex_t lock;
	ast_cond_t cond;
	struct ast_taskprocessor *src;
	/*! Number of tasks that have executed */
	int executed;
	/*! The producer has pushed all of its tasks */
	int pushed_all;
	/*! The producer could not push a task */
	int push_failed;
	/*! How many times each task executed */
	int counts[MOVE_TASKS];
};

struct move_task {
	struct move_data *md;
	int idx;
};

static int move_count_task(void *data)
{
	struct move_task *mt = data;
	struct move_data *md = mt->md;

	ast_mutex_lock(&md->lock);
	md->counts[mt->idx]++;
	if (++md->executed == MOVE_TASKS) {
		ast_cond_broadcast(&md->cond);
	}
	ast_mutex_unlock(&md->lock);
	return 0;
}

static void *move_producer_thread(void *data)
{
	struct move_task *tasks = data;
	struct move_data *md = tasks[0].md;
	int failed = 0;
	int i;

	for (i = 0; i < MOVE_TASKS; i++) {
		if (ast_taskprocessor_push(md->src, move_count_task, &tasks[i])) {
			failed = 1;
			break;
		}
	}

	ast_mutex_lock(&md->lock);
	md->push_failed = failed;
	md->pushed_all = 1;
	ast_mutex_unlock(&md->lock);

	return NULL;
}

/*!
 * \internal
 * \brief Wait up to the given number of seconds for all of the tasks to execute
 *
 * \return The number of tasks that executed
 */
static int move_wait_executed(struct move_data *md, int seconds)
{
	struct timeval start = ast_tvnow();
	struct timespec end = {
		.tv_sec = start.tv_sec + seconds,
		.tv_nsec = start.tv_usec * 1000,
	};
	int executed;

	ast_mutex_lock(&md->lock);
	while (md->executed < MOVE_TASKS
		&& ast_cond_timedwait(&md->cond, &md->lock, &end) != ETIMEDOUT) {
	}
	executed = md->executed;
	ast_mutex_unlock(&md->lock);

	return executed;
}

AST_TEST_DEFINE(taskpool_move_tasks_wakeups)
{
	struct move_data *md;
	struct move_task *tasks = NULL;
	struct ast_taskprocessor *dst = NULL;
	char name[AST_TASKPROCESSOR_MAX_NAME + 1];
	enum ast_test_result_state res = AST_TEST_FAIL;
	long moved = 0;
	int stuck = 0;
	int round;
	int i;

	switch (cmd) {
	case TEST_INIT:
		info->name = "move_tasks_wakeups";
		info->category = "/main/taskpool/";
		info->summary = "Moving queued tasks must keep each one able to wake its thread";
		info->description =
			"Moves tasks from one taskprocessor to another, one at a time, while a "
			"producer keeps pushing tasks to the first one and its thread keeps "
			"executing them. Every task must execute exactly once without any "
			"further push, which fails if a move leaves a task without a wakeup of "
			"its thread. This is repeated a number of times as it is a race.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	md = ast_calloc(1, sizeof(*md));
	if (!md) {
		return AST_TEST_FAIL;
	}
	ast_mutex_init(&md->lock);
	ast_cond_init(&md->cond, NULL);

	tasks = ast_calloc(MOVE_TASKS, sizeof(*tasks));
	ast_taskprocessor_build_name(name, sizeof(name), "test/move_src");
	md->src = ast_taskprocessor_get(name, TPS_REF_DEFAULT);
	ast_taskprocessor_build_name(name, sizeof(name), "test/move_dst");
	dst = ast_taskprocessor_get(name, TPS_REF_DEFAULT);
	if (!tasks || !md->src || !dst) {
		goto cleanup;
	}

	for (i = 0; i < MOVE_TASKS; i++) {
		tasks[i].md = md;
		tasks[i].idx = i;
	}

	for (round = 0; round < MOVE_ROUNDS; round++) {
		pthread_t producer;
		int pushed_all = 0;
		int executed;

		ast_mutex_lock(&md->lock);
		md->executed = 0;
		md->pushed_all = 0;
		memset(md->counts, 0, sizeof(md->counts));
		ast_mutex_unlock(&md->lock);

		if (ast_pthread_create(&producer, NULL, move_producer_thread, tasks)) {
			goto cleanup;
		}

		/* Race the moves against the pushes and the executing thread */
		while (!pushed_all) {
			moved += ast_taskprocessor_move_tasks(md->src, dst, NULL, NULL, 1);
			ast_mutex_lock(&md->lock);
			pushed_all = md->pushed_all;
			ast_mutex_unlock(&md->lock);
		}
		pthread_join(producer, NULL);
		if (md->push_failed) {
			ast_test_status_update(test, "Failed to push a task\n");
			goto cleanup;
		}

		/* Nothing is pushed any more, every task must execute on the wakeups it has */
		executed = move_wait_executed(md, STALL_WAIT);
		if (executed != MOVE_TASKS) {
			ast_test_status_update(test, "Round %d: only %d of %d tasks executed, the rest were left "
				"queued with nothing to wake the thread for them\n", round + 1, executed, MOVE_TASKS);
			stuck = 1;
			goto cleanup;
		}

		for (i = 0; i < MOVE_TASKS; i++) {
			if (md->counts[i] != 1) {
				ast_test_status_update(test, "Round %d: task %d executed %d times\n",
					round + 1, i, md->counts[i]);
				goto cleanup;
			}
		}
	}

	ast_test_status_update(test, "Moved %ld of %d tasks over %d rounds\n", moved,
		MOVE_TASKS * MOVE_ROUNDS, MOVE_ROUNDS);
	if (!moved) {
		ast_test_status_update(test, "No task was moved, so moving was not tested\n");
		goto cleanup;
	}
	res = AST_TEST_PASS;

cleanup:
	if (stuck) {
		/* The thread of the source can't be stopped while it has tasks it will never
		 * wake for, as stopping it is a task too. Move them to where they execute.
		 */
		while (ast_taskprocessor_move_tasks(md->src, dst, NULL, NULL, 0)) {
		}
		if (move_wait_executed(md, STALL_WAIT) != MOVE_TASKS) {
			/* Leave it be rather than hang on it, along with what the tasks use */
			ast_test_status_update(test, "Some tasks can't be executed, leaking the taskprocessor\n");
			ast_taskprocessor_unreference(dst);
			return AST_TEST_FAIL;
		}
	}
	/* This waits for their threads, so nothing executes any more after it */
	ast_taskprocessor_unreference(md->src);
	ast_taskprocessor_unreference(dst);
	ast_mutex_destroy(&md->lock);
	ast_cond_destroy(&md->cond);
	ast_free(tasks);
	ast_free(md);
	return res;
}

static struct ast_cli_entry cli[] = {
	AST_CLI_DEFINE(handle_cli_taskpool_push_efficiency, "Push tasks to a taskpool and measure efficiency"),
	AST_CLI_DEFINE(handle_cli_taskpool_push_serializer_efficiency, "Push tasks to a taskpool in serializers and measure efficiency"),
};

static int unload_module(void)
{
	ast_cli_unregister_multiple(cli, ARRAY_LEN(cli));
	AST_TEST_UNREGISTER(taskpool_push);
	AST_TEST_UNREGISTER(taskpool_push_synchronous);
	AST_TEST_UNREGISTER(taskpool_push_serializer);
	AST_TEST_UNREGISTER(taskpool_push_serializer_synchronous);
	AST_TEST_UNREGISTER(taskpool_push_serializer_synchronous_requeue);
	AST_TEST_UNREGISTER(taskpool_push_grow);
	AST_TEST_UNREGISTER(taskpool_push_shrink);
	AST_TEST_UNREGISTER(taskpool_push_shrink_while_executing);
	AST_TEST_UNREGISTER(taskpool_serializer_suspension);
	AST_TEST_UNREGISTER(taskpool_serializer_multiple_suspension);
	AST_TEST_UNREGISTER(taskpool_serializer_push_wait_while_suspended_from_other_serializer);
	AST_TEST_UNREGISTER(taskpool_selector_skips_busy_executor);
	AST_TEST_UNREGISTER(taskpool_stalled_taskprocessor_requeue);
	AST_TEST_UNREGISTER(taskpool_stalled_taskprocessor_requeue_sequential);
	AST_TEST_UNREGISTER(taskpool_stalled_taskprocessor_grow);
	AST_TEST_UNREGISTER(taskpool_stalled_taskprocessor_shrink);
	AST_TEST_UNREGISTER(taskpool_move_tasks_wakeups);
	return 0;
}

static int load_module(void)
{
	ast_cli_register_multiple(cli, ARRAY_LEN(cli));
	AST_TEST_REGISTER(taskpool_push);
	AST_TEST_REGISTER(taskpool_push_synchronous);
	AST_TEST_REGISTER(taskpool_push_serializer);
	AST_TEST_REGISTER(taskpool_push_serializer_synchronous);
	AST_TEST_REGISTER(taskpool_push_serializer_synchronous_requeue);
	AST_TEST_REGISTER(taskpool_push_grow);
	AST_TEST_REGISTER(taskpool_push_shrink);
	AST_TEST_REGISTER(taskpool_push_shrink_while_executing);
	AST_TEST_REGISTER(taskpool_serializer_suspension);
	AST_TEST_REGISTER(taskpool_serializer_multiple_suspension);
	AST_TEST_REGISTER(taskpool_serializer_push_wait_while_suspended_from_other_serializer);
	AST_TEST_REGISTER(taskpool_selector_skips_busy_executor);
	AST_TEST_REGISTER(taskpool_stalled_taskprocessor_requeue);
	AST_TEST_REGISTER(taskpool_stalled_taskprocessor_requeue_sequential);
	AST_TEST_REGISTER(taskpool_stalled_taskprocessor_grow);
	AST_TEST_REGISTER(taskpool_stalled_taskprocessor_shrink);
	AST_TEST_REGISTER(taskpool_move_tasks_wakeups);
	return AST_MODULE_LOAD_SUCCESS;
}

AST_MODULE_INFO_STANDARD(ASTERISK_GPL_KEY, "taskpool test module");
