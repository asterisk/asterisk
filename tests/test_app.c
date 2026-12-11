/*
 * Asterisk -- An open source telephony toolkit.
 *
 * Copyright (C) 2010, Digium, Inc.
 *
 * Jeff Peeler <jpeeler@digium.com>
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
 * \brief App unit test
 *
 * \author Jeff Peeler <jpeeler@digium.com>
 *
 */

/*** MODULEINFO
	<depend>TEST_FRAMEWORK</depend>
	<support_level>core</support_level>
 ***/

#include "asterisk.h"

#include "asterisk/utils.h"
#include "asterisk/module.h"
#include "asterisk/test.h"
#include "asterisk/app.h"
#include "asterisk/channel.h"
#include "asterisk/manager.h"
#include "asterisk/stasis.h"

#define BASE_GROUP "a group"

AST_TEST_DEFINE(options_parsing)
{
	enum test_option_flags {
		OPT_SIMPLE,
		OPT_WITHQUOTES,
		OPT_WITHBACKSLASH,
	};
	enum test_option_args {
		OPT_ARG_SIMPLE,
		OPT_ARG_WITHQUOTES,
		OPT_ARG_WITHBACKSLASH,
		OPT_ARG_ARRAY_SIZE,
	};
	AST_APP_OPTIONS(test_options, {
		AST_APP_OPTION_ARG('a', OPT_SIMPLE,        OPT_ARG_SIMPLE),
		AST_APP_OPTION_ARG('b', OPT_WITHQUOTES,    OPT_ARG_WITHQUOTES),
		AST_APP_OPTION_ARG('c', OPT_WITHBACKSLASH, OPT_ARG_WITHBACKSLASH),
	});
	struct ast_flags opts = { 0, };
	struct ast_flags64 opts64 = { 0, };
	char *opt_args[OPT_ARG_ARRAY_SIZE];
	struct {
		const char *string;
		const char *parse[3];
	} options[] = {
		{ "a(simple)b(\"quoted\")c(back\\slash)", { "simple", "quoted", "backslash", }, },
		{ "b(\"((())))\")a(simple)c(back\\)slash)", { "simple", "((())))", "back)slash", }, },
		{ "b(\"((\\\"\\)\\(\")a(simple)c(back\\\"\\)\\(\\\"slash)", { "simple", "((\"\\)\\(", "back\")(\"slash", }, },
	};
	int i, j, res = AST_TEST_PASS;
	char buffer[256];

	switch (cmd) {
	case TEST_INIT:
		info->name = "options_parsing";
		info->category = "/main/app/";
		info->summary = "App options unit test";
		info->description =
			"This tests the options parsing code to ensure that it behaves as expected";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	for (i = 0; i < ARRAY_LEN(options); i++) {
		ast_copy_string(buffer, options[i].string, sizeof(buffer));

		if (ast_app_parse_options(test_options, &opts, opt_args, buffer)) {
			ast_test_status_update(test, "ast_app_parse_options() of '%s' failed\n", options[i].string);
			res = AST_TEST_FAIL;
		} else {
			/* Check arguments for success */
			for (j = 0; j < 3; j++) {
				if (strcmp(opt_args[j], options[i].parse[j])) {
					ast_test_status_update(test, "Parse of option %c from '%s' produced '%s', "
						"but it should have produced '%s'\n",
						'a' + j, options[i].string, opt_args[j], options[i].parse[j]);
					res = AST_TEST_FAIL;
				}
			}
		}

		ast_copy_string(buffer, options[i].string, sizeof(buffer));
		if (ast_app_parse_options64(test_options, &opts64, opt_args, buffer)) {
			ast_test_status_update(test, "ast_app_parse_options64() of '%s' failed\n", options[i].string);
			res = AST_TEST_FAIL;
		} else {
			/* Check arguments for success */
			for (j = 0; j < 3; j++) {
				if (strcmp(opt_args[j], options[i].parse[j])) {
					ast_test_status_update(test, "Parse of option %c from '%s' produced '%s', "
						"but it should have produced '%s'\n",
						'a' + j, options[i].string, opt_args[j], options[i].parse[j]);
					res = AST_TEST_FAIL;
				}
			}
		}
	}

	return res;
}

AST_TEST_DEFINE(app_group)
{
	struct ast_channel *test_channel1 = NULL;
	struct ast_channel *test_channel2 = NULL;
	struct ast_channel *test_channel3 = NULL;
	struct ast_channel *test_channel4 = NULL;

	static const char group1_full[] = BASE_GROUP "groupgroup";
	static const char group2_full[] = BASE_GROUP "Groupgroup";
	static const char regex1[] = "gr"; /* matches everything */
	static const char regex2[] = "(group){2}$"; /* matches only group1_full */
	static const char regex3[] = "[:ascii:]"; /* matches everything */
	static const char regex4[] = "^(NOMATCH)"; /* matches nothing */
	static const char category1_full[] = BASE_GROUP "@a_category"; /* categories shouldn't have spaces */
	static const char category2_full[] = BASE_GROUP "@another!Category";
	static const char regex5[] = "(gory)$"; /* matches both categories */
	static const char regex6[] = "[A-Z]+"; /* matches only category2_full */
	static const char regex7[] = "[["; /* not valid syntax, yes an expected warning will be displayed */
	static enum ast_test_result_state res = AST_TEST_PASS;
	static const struct group_test_params {
		const char *groupmatch;
		const char *category;
		int expected;
	} subtests[] = {
		{ regex1, "", 4 },
		{ regex2, "", 1 },
		{ regex3, "", 4 },
		{ regex4, "", 0 },
		{ BASE_GROUP, regex5, 2 },
		{ BASE_GROUP, regex6, 1 },
		/* this test is expected to generate a warning message from the invalid regex */
		{ BASE_GROUP, regex7, 0 }
	};
	int i;
	int returned_count;

	switch (cmd) {
	case TEST_INIT:
		info->name = "app_group";
		info->category = "/main/app/";
		info->summary = "App group unit test";
		info->description =
			"This tests various app group functionality";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	ast_test_status_update(test, "Creating test channels with the following groups:\n"
		"'%s', '%s', '%s', '%s'\n", group1_full, group2_full, category1_full, category2_full);

	if (!(test_channel1 = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannel1"))) {
		goto exit_group_test;
	}
	ast_channel_unlock(test_channel1);
	if (!(test_channel2 = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannel2"))) {
		goto exit_group_test;
	}
	ast_channel_unlock(test_channel2);
	if (!(test_channel3 = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannel3"))) {
		goto exit_group_test;
	}
	ast_channel_unlock(test_channel3);
	if (!(test_channel4 = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannel4"))) {
		goto exit_group_test;
	}
	ast_channel_unlock(test_channel4);

	ast_app_group_set_channel(test_channel1, group1_full);
	ast_app_group_set_channel(test_channel2, group2_full);
	ast_app_group_set_channel(test_channel3, category1_full);
	ast_app_group_set_channel(test_channel4, category2_full);

	for (i = 0; i < ARRAY_LEN(subtests); i++) {
		ast_assert(subtests[i].groupmatch != NULL || subtests[i].category != NULL);
		returned_count = ast_app_group_match_get_count(subtests[i].groupmatch, subtests[i].category);

		if (subtests[i].expected != returned_count) {
			ast_test_status_update(test, "(Subtest %d) Expected %d matches but found %d when examining group:'%s' category:'%s'\n",
				i + 1, subtests[i].expected, returned_count, subtests[i].groupmatch, subtests[i].category);
			res = AST_TEST_FAIL;
			goto exit_group_test;
		} else {
			ast_test_status_update(test, "(Subtest %d) Found %d matches as expected when examining group:'%s' category:'%s'\n",
				i + 1, subtests[i].expected, subtests[i].groupmatch, subtests[i].category);
		}
	}

exit_group_test:
	ast_hangup(test_channel1);
	ast_hangup(test_channel2);
	ast_hangup(test_channel3);
	ast_hangup(test_channel4);
	return res;
}

AST_TEST_DEFINE(app_group_var)
{
	struct ast_channel *test_channel1 = NULL;
	enum ast_test_result_state res = AST_TEST_PASS;
	static const char group[] = "vartestgroup";
	static const char category[] = "vartestcategory";
	char *value = NULL;
	struct ast_group_meta *gmi;
	struct ast_var_t *var;
	int count;

	switch (cmd) {
	case TEST_INIT:
		info->name = "app_group_var";
		info->category = "/main/app/";
		info->summary = "App group variable unit test";
		info->description =
			"This tests setting, getting, overwriting, and cleaning up group\n"
			"variables. It includes a regression test for a use-after-free that\n"
			"occurred when overwriting an existing group variable (the old variable\n"
			"was freed without being unlinked from the group's variable list), and\n"
			"a regression test for a NULL channel crash when setting a variable on\n"
			"a group@category that doesn't exist (the path exercised by the AMI\n"
			"GroupVarSet action, which always passes a NULL channel).";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	if (!(test_channel1 = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannel1"))) {
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(test_channel1);

	/* A group must already exist (have a member channel) before a variable can be
	 * set on it. This is also a regression test: with a NULL chan (as the AMI
	 * GroupVarSet action always passes), this used to crash inside the "doesn't
	 * exist" error log via an unconditional ast_channel_name(NULL). */
	if (ast_app_group_set_var(NULL, group, "", "foo", "bar") != -1) {
		ast_test_status_update(test, "Expected failure setting a variable on a nonexistent group\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}

	ast_app_group_set_channel(test_channel1, group);

	/* Basic set/get */
	if (ast_app_group_set_var(test_channel1, group, "", "myvar", "value1")) {
		ast_test_status_update(test, "Failed to set group variable 'myvar'\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	if (!(value = ast_app_group_get_var(group, "", "myvar")) || strcmp(value, "value1")) {
		ast_test_status_update(test, "Expected 'value1', got '%s'\n", value ? value : "(null)");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	ast_free(value);
	value = NULL;

	/* Overwrite: regression test for a use-after-free when replacing an existing
	 * group variable. The old ast_var_t node used to be freed without first being
	 * unlinked from the group's variable list, leaving a dangling node for the
	 * next traversal (this get, or another set) to walk into. */
	if (ast_app_group_set_var(test_channel1, group, "", "myvar", "value2")) {
		ast_test_status_update(test, "Failed to overwrite group variable 'myvar'\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	if (ast_app_group_set_var(test_channel1, group, "", "myvar", "value3")) {
		ast_test_status_update(test, "Failed to overwrite group variable 'myvar' a second time\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	if (!(value = ast_app_group_get_var(group, "", "myvar")) || strcmp(value, "value3")) {
		ast_test_status_update(test, "Expected 'value3' after overwriting twice, got '%s'\n", value ? value : "(null)");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	ast_free(value);
	value = NULL;

	/* Confirm the overwrites left exactly one 'myvar' entry in the list (no
	 * dangling freed node left behind by an unlinked-then-freed variable) */
	ast_app_group_meta_rdlock();
	count = 0;
	for (gmi = ast_app_group_meta_head(); gmi; gmi = AST_LIST_NEXT(gmi, group_meta_list)) {
		if (strcasecmp(gmi->group, group) || strcasecmp(gmi->category, "")) {
			continue;
		}
		AST_LIST_TRAVERSE(&gmi->varshead, var, entries) {
			if (!strcasecmp(ast_var_name(var), "myvar")) {
				count++;
			}
		}
	}
	ast_app_group_meta_unlock();
	if (count != 1) {
		ast_test_status_update(test, "Expected exactly 1 'myvar' entry after overwriting, found %d "
			"(indicates a stale/dangling list node)\n", count);
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}

	/* Independent variables coexist, and lookups are case-insensitive by name */
	if (ast_app_group_set_var(test_channel1, group, "", "othervar", "otherval")) {
		ast_test_status_update(test, "Failed to set group variable 'othervar'\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	if (!(value = ast_app_group_get_var(group, "", "MYVAR")) || strcmp(value, "value3")) {
		ast_test_status_update(test, "Case-insensitive lookup of 'MYVAR' failed, got '%s'\n", value ? value : "(null)");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	ast_free(value);
	if (!(value = ast_app_group_get_var(group, "", "othervar")) || strcmp(value, "otherval")) {
		ast_test_status_update(test, "Setting 'othervar' should not disturb 'myvar', got '%s' for 'othervar'\n", value ? value : "(null)");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	ast_free(value);
	value = NULL;

	/* Variables are isolated per category */
	if ((value = ast_app_group_get_var(group, category, "myvar"))) {
		ast_test_status_update(test, "Variable 'myvar' set on the default category should not be visible under a different category\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}

	/* A missing group or variable name is refused */
	if (ast_app_group_set_var(test_channel1, NULL, "", "myvar", "x") != -2
		|| ast_app_group_set_var(test_channel1, group, "", NULL, "x") != -2
		|| (value = ast_app_group_get_var(NULL, "", "myvar"))
		|| (value = ast_app_group_get_var(group, "", NULL))) {
		ast_test_status_update(test, "A missing group or variable name was not refused\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}

	/* No category and an empty category are the same, a NULL value is an empty one */
	if (ast_app_group_set_var(test_channel1, group, NULL, "nullvar", NULL)
		|| !(value = ast_app_group_get_var(group, NULL, "nullvar")) || strcmp(value, "")) {
		ast_test_status_update(test, "Setting a NULL value with a NULL category failed\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	ast_free(value);
	value = NULL;

	/* Nonexistent variable/group lookups return NULL */
	if ((value = ast_app_group_get_var(group, "", "novar"))) {
		ast_test_status_update(test, "Expected NULL for a variable that was never set\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}
	if ((value = ast_app_group_get_var("nosuchgroup", "", "myvar"))) {
		ast_test_status_update(test, "Expected NULL for a variable on a group that doesn't exist\n");
		res = AST_TEST_FAIL;
		goto exit_group_var_test;
	}

exit_group_var_test:
	ast_free(value);
	ast_hangup(test_channel1);

	/* Once the last channel leaves the group, the group (and its variables)
	 * should be destroyed */
	if (res == AST_TEST_PASS && (value = ast_app_group_get_var(group, "", "myvar"))) {
		ast_test_status_update(test, "Group variable 'myvar' should have been freed when the group was destroyed\n");
		ast_free(value);
		res = AST_TEST_FAIL;
	}

	return res;
}

/*! \brief Check a group variable has the expected value, NULL meaning it must not exist */
static int group_var_matches(struct ast_test *test, const char *group, const char *category,
	const char *name, const char *expected)
{
	char *value = ast_app_group_get_var(group, category, name);
	int ok = (!value && !expected) || (value && expected && !strcmp(value, expected));

	if (!ok) {
		ast_test_status_update(test, "Group variable '%s' on %s@%s: expected '%s', got '%s'\n",
			name, group, category, expected ? expected : "(none)", value ? value : "(none)");
	}
	ast_free(value);

	return ok;
}

AST_TEST_DEFINE(app_group_update)
{
	struct ast_channel *old_chan = NULL;
	struct ast_channel *new_chan = NULL;
	struct ast_group_info *gi;
	enum ast_test_result_state res = AST_TEST_PASS;
	int old_count = 0;
	int new_count = 0;

	switch (cmd) {
	case TEST_INIT:
		info->name = "app_group_update";
		info->category = "/main/app/";
		info->summary = "App group update (masquerade) unit test";
		info->description =
			"This tests that ast_app_group_update() moves the group assignments of the\n"
			"old channel to the new channel, replaces any group assignments the new\n"
			"channel already had, and keeps group membership counts and group\n"
			"variables consistent while doing so.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	if (!(old_chan = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannelOld"))) {
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(old_chan);
	if (!(new_chan = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannelNew"))) {
		ast_hangup(old_chan);
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(new_chan);

	/* A channel is in at most one group per category.  Both channels are in
	 * 'updshared' (default category), old is also in updonlyold@cat and new is
	 * also in updonlynew@cat2. */
	ast_app_group_set_channel(old_chan, "updshared");
	ast_app_group_set_channel(old_chan, "updonlyold@cat");
	ast_app_group_set_channel(new_chan, "updshared");
	ast_app_group_set_channel(new_chan, "updonlynew@cat2");

	if (ast_app_group_set_var(old_chan, "updshared", "", "v", "shared")
		|| ast_app_group_set_var(old_chan, "updonlyold", "cat", "v", "old")
		|| ast_app_group_set_var(new_chan, "updonlynew", "cat2", "v", "new")) {
		ast_test_status_update(test, "Failed to set group variables\n");
		res = AST_TEST_FAIL;
		goto exit_group_update_test;
	}

	if (ast_app_group_get_count("updshared", "") != 2) {
		ast_test_status_update(test, "Expected 2 channels in 'updshared' before the update, found %d\n",
			ast_app_group_get_count("updshared", ""));
		res = AST_TEST_FAIL;
		goto exit_group_update_test;
	}

	ast_app_group_update(old_chan, new_chan);

	/* A channel that was in both must not be counted twice, and the assignment
	 * that only the new channel had is gone */
	if (ast_app_group_get_count("updshared", "") != 1) {
		ast_test_status_update(test, "Expected 1 channel in 'updshared' after the update, found %d\n",
			ast_app_group_get_count("updshared", ""));
		res = AST_TEST_FAIL;
		goto exit_group_update_test;
	}
	if (ast_app_group_get_count("updonlyold", "cat") != 1) {
		ast_test_status_update(test, "Expected 1 channel in 'updonlyold@cat' after the update, found %d\n",
			ast_app_group_get_count("updonlyold", "cat"));
		res = AST_TEST_FAIL;
		goto exit_group_update_test;
	}
	if (ast_app_group_get_count("updonlynew", "cat2") != 0) {
		ast_test_status_update(test, "Expected 0 channels in 'updonlynew@cat2' after the update, found %d\n",
			ast_app_group_get_count("updonlynew", "cat2"));
		res = AST_TEST_FAIL;
		goto exit_group_update_test;
	}

	/* Everything the old channel was in now belongs to the new channel */
	ast_app_group_list_rdlock();
	for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
		if (gi->chan == old_chan) {
			old_count++;
		} else if (gi->chan == new_chan) {
			new_count++;
		}
	}
	ast_app_group_list_unlock();
	if (old_count != 0 || new_count != 2) {
		ast_test_status_update(test, "Expected 0 assignments on the old channel and 2 on the new one, found %d and %d\n",
			old_count, new_count);
		res = AST_TEST_FAIL;
		goto exit_group_update_test;
	}

	/* Groups that still have a member keep their variables, a group that lost
	 * its last member (updonlynew) loses them */
	if (!group_var_matches(test, "updshared", "", "v", "shared")
		|| !group_var_matches(test, "updonlyold", "cat", "v", "old")
		|| !group_var_matches(test, "updonlynew", "cat2", "v", NULL)) {
		res = AST_TEST_FAIL;
		goto exit_group_update_test;
	}

exit_group_update_test:
	ast_hangup(old_chan);
	ast_hangup(new_chan);

	/* The remaining assignments went with the new channel, nothing may be left */
	if (res == AST_TEST_PASS
		&& (ast_app_group_get_count("updshared", "") || ast_app_group_get_count("updonlyold", "cat")
			|| !group_var_matches(test, "updshared", "", "v", NULL)
			|| !group_var_matches(test, "updonlyold", "cat", "v", NULL))) {
		ast_test_status_update(test, "Group assignments or variables were left behind after hanging up\n");
		res = AST_TEST_FAIL;
	}

	return res;
}

AST_TEST_DEFINE(app_group_set_channel)
{
	struct ast_channel *chan = NULL;
	enum ast_test_result_state res = AST_TEST_PASS;
	char long_name[AST_MAX_GROUP_LEN + 1];
	char data[AST_MAX_GROUP_LEN + AST_MAX_CATEGORY_LEN + 2];
	char group[AST_MAX_GROUP_LEN];
	char category[AST_MAX_CATEGORY_LEN];

	switch (cmd) {
	case TEST_INIT:
		info->name = "app_group_set_channel";
		info->category = "/main/app/";
		info->summary = "App group set channel unit test";
		info->description =
			"This tests that setting a channel's group to the group it is already in\n"
			"keeps the group variables, that moving a channel to another group in the\n"
			"same category releases the old group, that unsetting a group without\n"
			"a category works, and that a group that is too long or has no channel\n"
			"is refused.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	if (ast_app_group_set_channel(NULL, "setgrp@setcat") != -1
		|| ast_app_group_get_count("setgrp", "setcat")) {
		ast_test_status_update(test, "ast_app_group_set_channel() accepted a NULL channel\n");
		return AST_TEST_FAIL;
	}

	if (!(chan = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannelSetGroup"))) {
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(chan);

	if (ast_app_group_set_channel(chan, "setgrp@setcat")
		|| ast_app_group_set_var(chan, "setgrp", "setcat", "v", "kept")) {
		ast_test_status_update(test, "Failed to set the group or the group variable\n");
		res = AST_TEST_FAIL;
		goto exit_set_channel_test;
	}

	/* Setting the same group@category again, in any case, is not a change */
	if (ast_app_group_set_channel(chan, "SETGRP@setcat")) {
		ast_test_status_update(test, "Setting the same group again failed\n");
		res = AST_TEST_FAIL;
		goto exit_set_channel_test;
	}
	if (ast_app_group_get_count("setgrp", "setcat") != 1
		|| !group_var_matches(test, "setgrp", "setcat", "v", "kept")) {
		ast_test_status_update(test, "Setting the same group again changed its count (%d) or lost its variables\n",
			ast_app_group_get_count("setgrp", "setcat"));
		res = AST_TEST_FAIL;
		goto exit_set_channel_test;
	}

	/* A channel is in one group per category, moving it releases the old group */
	ast_app_group_set_channel(chan, "setother@setcat");
	if (ast_app_group_get_count("setgrp", "setcat") != 0
		|| ast_app_group_get_count("setother", "setcat") != 1
		|| !group_var_matches(test, "setgrp", "setcat", "v", NULL)) {
		ast_test_status_update(test, "Moving to another group in the same category did not release the old one\n");
		res = AST_TEST_FAIL;
		goto exit_set_channel_test;
	}

	/* A group without a category, then unset it */
	ast_app_group_set_channel(chan, "setnocat");
	ast_app_group_set_channel(chan, "");
	if (ast_app_group_get_count("setnocat", "") != 0
		|| ast_app_group_get_count("setother", "setcat") != 1) {
		ast_test_status_update(test, "Unsetting the group without a category failed\n");
		res = AST_TEST_FAIL;
		goto exit_set_channel_test;
	}

	/* A group or category that does not fit is refused, not truncated into
	 * another group.  The channel stays in the group it was in. */
	memset(long_name, 'x', sizeof(long_name) - 1);
	long_name[sizeof(long_name) - 1] = '\0';
	snprintf(data, sizeof(data), "%s@setcat", long_name);
	if (!ast_app_group_split_group(data, group, sizeof(group), category, sizeof(category))
		|| ast_app_group_split_group("setfits@setcat", group, sizeof(group), category, sizeof(category))
		|| strcmp(group, "setfits") || strcmp(category, "setcat")) {
		ast_test_status_update(test, "ast_app_group_split_group() returned the wrong value\n");
		res = AST_TEST_FAIL;
		goto exit_set_channel_test;
	}
	if (ast_app_group_set_channel(chan, data) != -1
		|| ast_app_group_get_count("setother", "setcat") != 1) {
		ast_test_status_update(test, "A group that is too long was not refused\n");
		res = AST_TEST_FAIL;
		goto exit_set_channel_test;
	}
	long_name[sizeof(long_name) - 2] = '\0';
	snprintf(data, sizeof(data), "%s@setcat", long_name);
	if (ast_app_group_set_channel(chan, data)
		|| ast_app_group_get_count(long_name, "setcat") != 1) {
		ast_test_status_update(test, "The longest group that fits was refused\n");
		res = AST_TEST_FAIL;
		goto exit_set_channel_test;
	}

exit_set_channel_test:
	ast_hangup(chan);

	return res;
}

AST_TEST_DEFINE(app_group_remove_all_channels)
{
	struct ast_channel *chans[3] = { NULL, };
	enum ast_test_result_state res = AST_TEST_PASS;
	int removed;
	size_t i;

	switch (cmd) {
	case TEST_INIT:
		info->name = "app_group_remove_all_channels";
		info->category = "/main/app/";
		info->summary = "App group remove all channels unit test";
		info->description =
			"This tests that ast_app_group_remove_all_channels() removes only the\n"
			"channels of the exact group@category, including groups without a\n"
			"category, and that its return value tells apart a missing group\n"
			"argument, a group with no members and a successful removal.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	for (i = 0; i < ARRAY_LEN(chans); i++) {
		if (!(chans[i] = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
			NULL, NULL, NULL, NULL, 0, "TestChannelRemoveAll%d", (int) i))) {
			res = AST_TEST_FAIL;
			goto exit_remove_all_test;
		}
		ast_channel_unlock(chans[i]);
	}

	/* Two channels in a group without a category, one in the same group with a category */
	ast_app_group_set_channel(chans[0], "rmall");
	ast_app_group_set_channel(chans[1], "rmall");
	ast_app_group_set_channel(chans[2], "rmall@rmcat");
	ast_app_group_set_var(NULL, "rmall", "", "v", "gone");

	if (ast_app_group_remove_all_channels(NULL, NULL) != -1
		|| ast_app_group_remove_all_channels("", "") != -1) {
		ast_test_status_update(test, "Removing without a group did not return -1\n");
		res = AST_TEST_FAIL;
		goto exit_remove_all_test;
	}

	if ((removed = ast_app_group_remove_all_channels("rmnosuchgroup", "")) != 0) {
		ast_test_status_update(test, "Removing a group with no members returned %d, expected 0\n", removed);
		res = AST_TEST_FAIL;
		goto exit_remove_all_test;
	}

	/* Groups without a category have a NULL category, this must not crash */
	if ((removed = ast_app_group_remove_all_channels("RMALL", NULL)) != 2) {
		ast_test_status_update(test, "Removing 'rmall' returned %d, expected 2\n", removed);
		res = AST_TEST_FAIL;
		goto exit_remove_all_test;
	}

	/* A count without a category counts every category, only rmall@rmcat is left */
	if (ast_app_group_get_count("rmall", "") != 1
		|| ast_app_group_get_count("rmall", "rmcat") != 1
		|| !group_var_matches(test, "rmall", "", "v", NULL)) {
		ast_test_status_update(test, "Wrong groups left after removing 'rmall'\n");
		res = AST_TEST_FAIL;
		goto exit_remove_all_test;
	}

	if ((removed = ast_app_group_remove_all_channels("rmall", "rmcat")) != 1
		|| ast_app_group_get_count("rmall", "rmcat") != 0) {
		ast_test_status_update(test, "Removing 'rmall@rmcat' returned %d, expected 1\n", removed);
		res = AST_TEST_FAIL;
		goto exit_remove_all_test;
	}

exit_remove_all_test:
	for (i = 0; i < ARRAY_LEN(chans); i++) {
		if (chans[i]) {
			ast_hangup(chans[i]);
		}
	}

	return res;
}

static int group_member_count(struct ast_channel *chan)
{
	struct ast_group_info *gi;
	int count = 0;

	ast_app_group_list_rdlock();
	for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
		if (gi->chan == chan) {
			count++;
		}
	}
	ast_app_group_list_unlock();

	return count;
}

AST_MUTEX_DEFINE_STATIC(group_events_lock);
static struct ast_str *group_events;

/*! \brief Record the group messages as the AMI events they become: the event name followed by its headers */
static void group_events_cb(void *data, struct stasis_subscription *sub, struct stasis_message *message)
{
	struct ast_manager_event_blob *ev = stasis_message_to_ami(message);

	if (!ev) {
		/* Not a group message */
		return;
	}

	ast_mutex_lock(&group_events_lock);
	if (group_events) {
		ast_str_append(&group_events, 0, "%s\r\n%s", ev->manager_event, ev->extra_fields);
	}
	ast_mutex_unlock(&group_events_lock);

	ao2_ref(ev, -1);
}

/*! \brief Start recording the messages published to the group topic */
static struct stasis_subscription *group_events_start(void)
{
	struct stasis_subscription *sub;

	if (!(group_events = ast_str_create(512))) {
		return NULL;
	}

	if (!(sub = stasis_subscribe(ast_app_group_topic(), group_events_cb, NULL))) {
		ast_free(group_events);
		group_events = NULL;
	}

	return sub;
}

/*! \brief Stop recording the messages published to the group topic */
static void group_events_stop(struct stasis_subscription *sub)
{
	stasis_unsubscribe_and_join(sub);

	ast_mutex_lock(&group_events_lock);
	ast_free(group_events);
	group_events = NULL;
	ast_mutex_unlock(&group_events_lock);
}

/*! \brief Check the recorded events for a string */
static int group_events_contain(const char *expected)
{
	int found;

	ast_mutex_lock(&group_events_lock);
	found = strstr(ast_str_buffer(group_events), expected) != NULL;
	ast_mutex_unlock(&group_events_lock);

	return found;
}

/*!
 * \brief Wait until every message published so far has been recorded
 *
 * The messages are delivered in order by another thread.  So set a group variable
 * that nothing else sets, and wait for its message.
 */
static int group_events_sync(struct ast_test *test, const char *group, const char *category)
{
	static int sync_id;
	char name[32];
	char expected[64];
	int i;

	snprintf(name, sizeof(name), "sync%d", ++sync_id);
	snprintf(expected, sizeof(expected), "\r\nVariable: %s\r\n", name);

	if (ast_app_group_set_var(NULL, group, category, name, "")) {
		ast_test_status_update(test, "Unable to set the group variable to wait for\n");
		return -1;
	}

	for (i = 0; i < 500; i++) {
		if (group_events_contain(expected)) {
			return 0;
		}
		usleep(10000);
	}

	ast_test_status_update(test, "Timed out waiting for the group messages\n");

	return -1;
}

/*! \brief Check a GroupChannelAdd or GroupChannelRemove event reported chan for group@category */
static int group_event_sent(struct ast_test *test, const char *event, struct ast_channel *chan,
	const char *group, const char *category)
{
	char expected[512];
	int found;

	snprintf(expected, sizeof(expected), "%s\r\nChannel: %s\r\nCategory: %s\r\nGroup: %s\r\nUniqueid: %s\r\n",
		event, ast_channel_name(chan), category, group, ast_channel_uniqueid(chan));
	found = group_events_contain(expected);

	if (!found) {
		ast_test_status_update(test, "No %s event for %s@%s on %s\n", event, group, category, ast_channel_name(chan));
	}

	return found;
}

AST_TEST_DEFINE(app_group_inherit)
{
	struct ast_channel *caller = NULL;
	struct ast_channel *consult = NULL;
	struct stasis_subscription *sub = NULL;
	enum ast_test_result_state res = AST_TEST_PASS;

	switch (cmd) {
	case TEST_INIT:
		info->name = "app_group_inherit";
		info->category = "/main/app/";
		info->summary = "App group inherit on masquerade unit test";
		info->description =
			"This tests that a group assignment marked with AST_GROUP_INHERIT_MASQUERADE\n"
			"stays on the channel that another channel is masqueraded into, that it takes\n"
			"precedence over the masquerading channel's assignment in the same category,\n"
			"that unmarked assignments are still replaced, and that the events report the\n"
			"channel each assignment was announced for, which the masquerade has swapped.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	/* Like an attended transfer into a queue: the caller is masqueraded into the
	 * consultation channel, which is waiting in the queue */
	if (!(caller = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannelInheritCaller"))) {
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(caller);
	if (!(consult = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannelInheritConsult"))) {
		ast_hangup(caller);
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(consult);

	ast_app_group_set_channel(caller, "inhcaller@inhcall");
	ast_app_group_set_channel(caller, "inhcallerlog@inhcalls");
	ast_app_group_set_channel(consult, "inhagent@inhcall");
	ast_app_group_set_channel(consult, "inhconsultlog@inhcalls");
	ast_app_group_set_channel(consult, "inhqueue@inhwaiting");
	ast_app_group_set_var(consult, "inhqueue", "inhwaiting", "v", "kept");

	if (ast_app_group_set_inherit(consult, "inhnosuchgroup", "inhwaiting", AST_GROUP_INHERIT_MASQUERADE) != -1
		|| ast_app_group_set_inherit(consult, "", NULL, AST_GROUP_INHERIT_MASQUERADE) != -1) {
		ast_test_status_update(test, "Marking a group the channel is not a member of did not fail\n");
		res = AST_TEST_FAIL;
		goto exit_inherit_test;
	}

	if (ast_app_group_set_inherit(consult, "INHQUEUE", "inhwaiting", AST_GROUP_INHERIT_MASQUERADE)
		|| ast_app_group_set_inherit(consult, "inhconsultlog", "inhcalls", AST_GROUP_INHERIT_MASQUERADE)) {
		ast_test_status_update(test, "Failed to mark the consultation channel's groups\n");
		res = AST_TEST_FAIL;
		goto exit_inherit_test;
	}

	if (!(sub = group_events_start())) {
		res = AST_TEST_FAIL;
		goto exit_inherit_test;
	}
	ast_app_group_update(caller, consult);
	if (group_events_sync(test, "inhqueue", "inhwaiting")) {
		res = AST_TEST_FAIL;
		goto exit_inherit_test;
	}

	/* The masquerade swaps the names and uniqueids before the update.  So an
	 * assignment of the caller was announced with what the consultation channel
	 * has now, and an assignment of the consultation channel with what the caller
	 * has now.  Moved assignments are not announced again. */
	if (!group_event_sent(test, "GroupChannelRemove", consult, "inhcallerlog", "inhcalls")
		|| !group_event_sent(test, "GroupChannelRemove", caller, "inhagent", "inhcall")
		|| !group_event_sent(test, "GroupChannelRemove", caller, "inhqueue", "inhwaiting")
		|| !group_event_sent(test, "GroupChannelAdd", consult, "inhqueue", "inhwaiting")
		|| group_events_contain("Group: inhcaller\r\n")) {
		ast_test_status_update(test, "Wrong events for the masquerade:\n%s\n", ast_str_buffer(group_events));
		res = AST_TEST_FAIL;
		goto exit_inherit_test;
	}

	/* Kept: the marked queue and call log groups.  Moved: the caller's groups, except
	 * its call log group, which loses to the kept one in the same category.  Dropped:
	 * the consultation channel's unmarked group. */
	if (group_member_count(caller) != 0
		|| group_member_count(consult) != 3
		|| ast_app_group_get_count("inhqueue", "inhwaiting") != 1
		|| ast_app_group_get_count("inhconsultlog", "inhcalls") != 1
		|| ast_app_group_get_count("inhcaller", "inhcall") != 1
		|| ast_app_group_get_count("inhcallerlog", "inhcalls") != 0
		|| ast_app_group_get_count("inhagent", "inhcall") != 0
		|| !group_var_matches(test, "inhqueue", "inhwaiting", "v", "kept")) {
		ast_test_status_update(test, "Wrong groups after the masquerade: caller %d, consultation %d\n",
			group_member_count(caller), group_member_count(consult));
		res = AST_TEST_FAIL;
		goto exit_inherit_test;
	}

	/* Clearing the mark makes the assignment replaceable again */
	ast_app_group_set_channel(caller, "inhqueue2@inhwaiting");
	ast_app_group_set_inherit(consult, "inhqueue", "inhwaiting", 0);
	ast_app_group_update(caller, consult);
	if (ast_app_group_get_count("inhqueue", "inhwaiting") != 0
		|| ast_app_group_get_count("inhqueue2", "inhwaiting") != 1
		|| ast_app_group_get_count("inhconsultlog", "inhcalls") != 1
		|| !group_var_matches(test, "inhqueue", "inhwaiting", "v", NULL)) {
		ast_test_status_update(test, "An unmarked assignment was not replaced on the second masquerade\n");
		res = AST_TEST_FAIL;
		goto exit_inherit_test;
	}

exit_inherit_test:
	if (sub) {
		group_events_stop(sub);
	}
	ast_hangup(caller);
	ast_hangup(consult);

	if (res == AST_TEST_PASS
		&& (ast_app_group_get_count("inhconsultlog", "inhcalls") || ast_app_group_get_count("inhcaller", "inhcall")
			|| ast_app_group_get_count("inhqueue2", "inhwaiting"))) {
		ast_test_status_update(test, "Group assignments were left behind after hanging up\n");
		res = AST_TEST_FAIL;
	}

	return res;
}

AST_TEST_DEFINE(app_group_events)
{
	struct ast_channel *chan = NULL;
	struct stasis_subscription *sub = NULL;
	enum ast_test_result_state res = AST_TEST_PASS;
	char expected[512];

	switch (cmd) {
	case TEST_INIT:
		info->name = "app_group_events";
		info->category = "/main/app/";
		info->summary = "App group messages unit test";
		info->description =
			"This tests that the group messages are published to the group topic in the\n"
			"order the groups change in, that the AMI events they become escape the\n"
			"group, category, variable and value, so that those cannot add headers, and\n"
			"that a value that is not valid UTF-8 has its invalid part replaced.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	if (!(chan = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestChannelGroupEvents"))) {
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(chan);

	if (!(sub = group_events_start())) {
		ast_hangup(chan);
		return AST_TEST_FAIL;
	}

	if (ast_app_group_set_channel(chan, "ev\rgrp@ev\ncat")
		|| ast_app_group_set_var(chan, "ev\rgrp", "ev\ncat", "ev\r\nvar", "a\r\nInjected: 1")
		|| ast_app_group_set_channel(chan, "evother@ev\ncat")
		|| ast_app_group_set_var(NULL, "evother", "ev\ncat", "evutf", "bad\xff")
		|| group_events_sync(test, "evother", "ev\ncat")) {
		ast_test_status_update(test, "Failed to set up the groups\n");
		res = AST_TEST_FAIL;
		goto exit_events_test;
	}

	/* Everything that happened to the first group, in order */
	snprintf(expected, sizeof(expected),
		"GroupCreate\r\nCategory: ev\\ncat\r\nGroup: ev\\rgrp\r\n"
		"GroupChannelAdd\r\nChannel: %s\r\nCategory: ev\\ncat\r\nGroup: ev\\rgrp\r\nUniqueid: %s\r\n"
		"GroupVarSet\r\nChannel: %s\r\nCategory: ev\\ncat\r\nGroup: ev\\rgrp\r\n"
		"Variable: ev\\r\\nvar\r\nValue: a\\r\\nInjected: 1\r\nUniqueid: %s\r\n"
		"GroupChannelRemove\r\nChannel: %s\r\nCategory: ev\\ncat\r\nGroup: ev\\rgrp\r\nUniqueid: %s\r\n"
		"GroupDestroy\r\nCategory: ev\\ncat\r\nGroup: ev\\rgrp\r\n"
		"GroupCreate\r\nCategory: ev\\ncat\r\nGroup: evother\r\n",
		ast_channel_name(chan), ast_channel_uniqueid(chan),
		ast_channel_name(chan), ast_channel_uniqueid(chan),
		ast_channel_name(chan), ast_channel_uniqueid(chan));
	if (!group_events_contain(expected) || group_events_contain("\r\nInjected: 1")) {
		ast_mutex_lock(&group_events_lock);
		ast_test_status_update(test, "Wrong events, expected:\n%s\ngot:\n%s\n", expected, ast_str_buffer(group_events));
		ast_mutex_unlock(&group_events_lock);
		res = AST_TEST_FAIL;
	}

	/* A value that is not valid UTF-8 cannot be in the message as it is.  The
	 * invalid part is replaced, and nothing set the variable so no channel is named. */
	if (!group_events_contain("GroupVarSet\r\nChannel: none\r\nCategory: ev\\ncat\r\nGroup: evother\r\n"
			"Variable: evutf\r\nValue: bad\xEF\xBF\xBD\r\nUniqueid: none\r\n")) {
		ast_mutex_lock(&group_events_lock);
		ast_test_status_update(test, "No GroupVarSet event with the invalid UTF-8 replaced, got:\n%s\n", ast_str_buffer(group_events));
		ast_mutex_unlock(&group_events_lock);
		res = AST_TEST_FAIL;
	}

exit_events_test:
	group_events_stop(sub);
	ast_hangup(chan);

	return res;
}

static int unload_module(void)
{
	AST_TEST_UNREGISTER(app_group_inherit);
	AST_TEST_UNREGISTER(app_group_events);
	AST_TEST_UNREGISTER(app_group_remove_all_channels);
	AST_TEST_UNREGISTER(app_group_set_channel);
	AST_TEST_UNREGISTER(app_group_update);
	AST_TEST_UNREGISTER(app_group_var);
	AST_TEST_UNREGISTER(app_group);
	AST_TEST_UNREGISTER(options_parsing);
	return 0;
}

static int load_module(void)
{
	AST_TEST_REGISTER(app_group_update);
	AST_TEST_REGISTER(app_group_set_channel);
	AST_TEST_REGISTER(app_group_remove_all_channels);
	AST_TEST_REGISTER(app_group_events);
	AST_TEST_REGISTER(app_group_inherit);
	AST_TEST_REGISTER(app_group_var);
	AST_TEST_REGISTER(app_group);
	AST_TEST_REGISTER(options_parsing);
	return AST_MODULE_LOAD_SUCCESS;
}

AST_MODULE_INFO_STANDARD(ASTERISK_GPL_KEY, "App unit tests");
