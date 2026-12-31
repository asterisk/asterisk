/*
 * Asterisk -- An open source telephony toolkit.
 *
 * Copyright (C) 1999 - 2006, Digium, Inc.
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
 * \brief Channel group related dialplan functions
 *
 * \ingroup functions
 */

/*** MODULEINFO
	<support_level>core</support_level>
 ***/

#include "asterisk.h"

#include <regex.h>

#include "asterisk/module.h"
#include "asterisk/channel.h"
#include "asterisk/pbx.h"
#include "asterisk/utils.h"
#include "asterisk/app.h"
#include "asterisk/manager.h"
#include "asterisk/cli.h"
#include "asterisk/strings.h"
#include "asterisk/test.h"

/*** DOCUMENTATION
	<function name="GROUP_COUNT" language="en_US">
		<since>
			<version>1.2.0</version>
		</since>
		<synopsis>
			Counts the number of channels in the specified group.
		</synopsis>
		<syntax argsep="@">
			<parameter name="groupname">
				<para>Group name.</para>
			</parameter>
			<parameter name="category">
				<para>Category name</para>
			</parameter>
		</syntax>
		<description>
			<para>Calculates the group count for the specified group, or uses the
			channel's current group if not specified (and non-empty).</para>
			<para>The count is of group@category assignments, not of distinct channels.
			Every group@category assignment of a channel adds 1 to the count.  A channel can
			only be in one group per category, so when a category is specified each channel adds
			at most 1.  When no category is specified, every category is counted, so a channel
			that is a member of the same group name in more than one category adds 1 for each of
			them and is counted multiple times.</para>
			<para>GROUP_MATCH_COUNT counts the same way, so both return the same value for
			equivalent patterns.</para>
			<example title="A channel that is in the same group under two categories">
				On Channel 1:
					Set(GROUP()=foo@sales)
					Set(GROUP()=foo@support)
				On Channel 2:
					Set(GROUP()=foo@sales)
				On any Channel:
					Set(all=${GROUP_COUNT(foo)})
					Set(sales=${GROUP_COUNT(foo@sales)})
					Set(support=${GROUP_COUNT(foo@support)})
				Given the above:
					Only 2 channels are in a group named foo, but there are 3 group assignments
					Variable all will be set to: 3
					Variable sales will be set to: 2
					Variable support will be set to: 1
			</example>
		</description>
		<see-also>
			<ref type="function">GROUP</ref>
			<ref type="function">GROUP_MATCH_COUNT</ref>
		</see-also>
	</function>
	<function name="GROUP_MATCH_LIST" language="en_US">
		<synopsis>Find groups by regular expression</synopsis>
		<syntax argsep="@">
			<parameter name="group_regex"/>
			<parameter name="category_regex"/>
		</syntax>
		<description>
			<para>Search for groups matching group@category. This search will look at all known groups and filter by the regex(s) provided.</para>
			<para>If only the group_regex is specified, then return group@category results that only match the group name against the group_regex</para>
			<para>If only the category_regex is specified, then return group@category results that only match the category name against the category_regex.</para>
			<para>If the search regex parameters are entirely empty, all group@category will be returned.</para>
			<para>Uses standard regular expression matching (see regex(7)).</para>
			<para>The result never contains a partial group@category.  After GROUP_MATCH_LIST is complete, a channel variable may be set with information related to the function call.  No variables are set when the function is used without a channel.</para>
			<variablelist>
				<variable name="GROUP_MATCH_LIST_ERROR">
					<value name="TRUNCATED">
						The full result is not complete and was truncated
					</value>
				</variable>
			</variablelist>
			<example title="Find groups containing the string 'foo'">
				On Channel 1:
					Set(GROUP()=groupName)
				On Channel 2:
					Set(GROUP()=foobarbaz)
				On Channel 3:
					Set(GROUP()=foobarbill)
				On Channel 4:
					Set(GROUP()=somethingelse)
				On any Channel:
					Assuming that channels still exist that have the above associated GROUP() assignments
					Set(groups_found=${GROUP_MATCH_LIST(.*foo.*)})
				Given the above:
					This will find the groups 'foobarbaz' and 'foobarbill' since they both match .*foo.* regex against the group name
					Variable groups_found will be set to: foobarbaz,foobarbill
			</example>
			<example title="Find groups containing category name of 'bar'">
				On Channel 1:
					Set(GROUP()=groupName@categoryName)
				On Channel 2:
					Set(GROUP()=foo@barbaz)
				On Channel 3:
					Set(GROUP()=foo@barbill)
				On Channel 4:
					Set(GROUP()=anything@somethingelse)
				On any Channel:
					Assuming that channels still exist that have the above associated GROUP() assignments
					Set(groups_found=${GROUP_MATCH_LIST(@.*bar.*)})

				Given the above:
					This will find the groups 'foo@barbaz' and 'foo@barbill' since they both match .*bar.* regex against the category name
					Variable groups_found will be set to: foo@barbaz,foo@barbill
			</example>
			<example title="Find groups containing 'foo' and category name of 'bar'">
				On Channel 1:
					Set(GROUP()=groupName@categoryName)
				On Channel 2:
					Set(GROUP()=foo@barbaz)
				On Channel 3:
					Set(GROUP()=foo@barbill)
				On Channel 4:
					Set(GROUP()=anything@somethingelse)
				On any Channel:
					Assuming that channels still exist that have the above associated GROUP() assignments
					Set(groups_found=${GROUP_MATCH_LIST(.*foo.*@.*bar.*)})

				Given the above:
					This will find the groups 'foo@barbaz' and 'foo@barbill' since they both match .*foo.* regex against the group name and .*bar.* regex against the category name
					Variable groups_found will be set to: foo@barbaz,foo@barbill
			</example>
		</description>
		<see-also>
			<ref type="function">GROUP</ref>
			<ref type="function">GROUP_CHANNEL_LIST</ref>
		</see-also>
	</function>
	<function name="GROUP_CHANNEL_LIST" language="en_US">
		<synopsis>
			Find channels that are members of groups/categories by exact match
		</synopsis>
		<syntax argsep="@">
			<parameter name="group"/>
			<parameter name="category"/>
		</syntax>
		<description>
			<para>Search for groups matching group@category and return the channels that are members of those groups, the group/category must match exactly</para>
			<para>If only the group is specified, then return group@category results that only match against the group name</para>
			<para>If only the category is specified, then return group@category results that only match against the category name</para>
			<para>If the search parameters are entirely empty, all channels having any kind of group membership will be returned.</para>
			<para>Each matching group@category adds its member channels to the result.  A channel that is a member of more than one matching group@category is included for each of those matches, so it can appear multiple times in the result.</para>
			<para>After GROUP_CHANNEL_LIST is complete.  Channel variables may be set with information related to the function call.  No variables are set when the function is used without a channel.</para>
			<variablelist>
				<variable name="GROUP_CHANNEL_LIST_ERROR">
					<value name="TRUNCATED">
						The full result is not complete and was truncated
					</value>
				</variable>
			</variablelist>
			<example title="Find channels that are members of the group 'foobarbaz'">
				On Channel PJSIP/1234-0000001:
					Set(GROUP()=groupName)
				On Channel PJSIP/1234-0000003:
					Set(GROUP()=foobarbaz)
				On Channel PJSIP/1234-0000004:
					Set(GROUP()=foobarbill)
				On Channel PJSIP/1234-0000005:
					Set(GROUP()=somethingelse)
				On any Channel:
					Assuming that channels still exist that have the above associated GROUP() assignments
					Set(channels_found=${GROUP_CHANNEL_LIST(foobarbaz)})

				Given the above:
					This will find the channels that are in the group 'foobarbaz'
					Variable channels_found will be set to: PJSIP/1234-0000003
			</example>
			<example title="Find channels that are in a group with the category 'barbaz'">
				On Channel PJSIP/1234-0000001:
					Set(GROUP()=groupName@categoryName)
				On Channel PJSIP/1234-0000002:
					Set(GROUP()=foo@barbaz)
				On Channel PJSIP/1234-0000003:
					Set(GROUP()=oof@barbaz)
				On Channel PJSIP/1234-0000004:
					Set(GROUP()=anything@somethingelse)
				On any Channel:
					Assuming that channels still exist that have the above associated GROUP() assignments
					Set(channels_found=${GROUP_CHANNEL_LIST(@barbaz)})

				Given the above:
					This will find the channels that are in the groups 'foo@barbaz' and 'oof@barbaz' since they both have the category 'barbaz'
					Variable channels_found will be set to: PJSIP/1234-0000002,PJSIP/1234-0000003
			</example>
			<example title="Find channels that are members of the group 'foo' with the category 'bar'">
				On Channel PJSIP/1234-0000001:
					Set(GROUP()=groupName@categoryName)
				On Channel PJSIP/1234-0000002:
					Set(GROUP()=foo@bar)
				On Channel PJSIP/1234-0000003:
					Set(GROUP()=foo@bar)
				On Channel PJSIP/1234-0000004:
					Set(GROUP()=foo@barbill)
				On any Channel:
					Assuming that channels still exist that have the above associated GROUP() assignments
					Set(channels_found=${GROUP_CHANNEL_LIST(foo@bar)})

				Given the above:
					This will find the channels that are in the group@category assignment of foo@bar
					The category must match exactly, so the channel in 'foo@barbill' is not included
					Variable channels_found will be set to: PJSIP/1234-0000002,PJSIP/1234-0000003
			</example>
		</description>
		<see-also>
			<ref type="function">GROUP</ref>
			<ref type="function">GROUP_MATCH_CHANNEL_LIST</ref>
		</see-also>
	</function>
	<function name="GROUP_MATCH_CHANNEL_LIST" language="en_US">
		<synopsis>
			Find channels that are members of groups by regular expression
		</synopsis>
		<syntax argsep="@">
			<parameter name="group_regex"/>
			<parameter name="category_regex"/>
		</syntax>
		<description>
			<para>Search for groups matching group@category and return the channels that are members of those groups, filtering known groups by the regex(s) provided.</para>
			<para>If only the group_regex is specified, then return group@category results that only match the group name against the group_regex</para>
			<para>If only the category_regex is specified, then return group@category results that only match the category name against the category_regex.</para>
			<para>If the search regex parameters are entirely empty, all channels having any kind of group membership will be returned.</para>
			<para>Uses standard regular expression matching (see regex(7)).</para>
			<para>Each matching group@category adds its member channels to the result.  A channel that is a member of more than one matching group@category is included for each of those matches, so it can appear multiple times in the result.</para>
			<para>After GROUP_MATCH_CHANNEL_LIST is complete.  Channel variables may be set with information related to the function call.  No variables are set when the function is used without a channel.</para>
			<variablelist>
				<variable name="GROUP_MATCH_CHANNEL_LIST_ERROR">
					<value name="TRUNCATED">
						The full result is not complete and was truncated
					</value>
				</variable>
			</variablelist>
			<example title="Find channels in groups containing the string 'foo'">
				On Channel PJSIP/1234-0000001:
					Set(GROUP()=groupName)
				On Channel PJSIP/1234-0000003:
					Set(GROUP()=foobarbaz)
				On Channel PJSIP/1234-0000004:
					Set(GROUP()=foobarbill)
				On Channel PJSIP/1234-0000005:
					Set(GROUP()=somethingelse)
				On any Channel:
					Assuming that channels still exist that have the above associated GROUP() assignments
					Set(channels_found=${GROUP_MATCH_CHANNEL_LIST(.*foo.*)})

				Given the above:
					This will find the channels that are in the groups 'foobarbaz' and 'foobarbill' since they both match .*foo.* regex against the group name
					Variable channels_found will be set to: PJSIP/1234-0000003,PJSIP/1234-0000004
			</example>
			<example title="Find channels in groups containing the category name of 'bar'">
				On Channel PJSIP/1234-0000001:
					Set(GROUP()=groupName@categoryName)
				On Channel PJSIP/1234-0000002:
					Set(GROUP()=foo@barbaz)
				On Channel PJSIP/1234-0000003:
					Set(GROUP()=foo@barbill)
				On Channel PJSIP/1234-0000004:
					Set(GROUP()=anything@somethingelse)
				On any Channel:
					Assuming that channels still exist that have the above associated GROUP() assignments
					Set(channels_found=${GROUP_MATCH_CHANNEL_LIST(@.*bar.*)})

				Given the above:
					This will find the channels that are in the groups 'foo@barbaz' and 'foo@barbill' since they both match .*bar.* regex against the category name
					Variable channels_found will be set to: PJSIP/1234-0000002,PJSIP/1234-0000003
			</example>
			<example title="Find channels in groups containing 'foo' and a category name containing 'bar'">
				On Channel PJSIP/1234-0000001:
					Set(GROUP()=groupName@categoryName)
				On Channel PJSIP/1234-0000002:
					Set(GROUP()=foo@bar)
				On Channel PJSIP/1234-0000003:
					Set(GROUP()=foo@barbill)
				On Channel PJSIP/1234-0000004:
					Set(GROUP()=anything@somethingelse)
				On any Channel:
					Assuming that channels still exist that have the above associated GROUP() assignments
					Set(channels_found=${GROUP_MATCH_CHANNEL_LIST(.*foo.*@.*bar.*)})

				Given the above:
					This will find the channels that are in the groups 'foo@bar' and 'foo@barbill' since they both match .*foo.* regex against the group name and .*bar.* regex against the category name
					Variable channels_found will be set to: PJSIP/1234-0000002,PJSIP/1234-0000003
			</example>
		</description>
		<see-also>
			<ref type="function">GROUP</ref>
			<ref type="function">GROUP_CHANNEL_LIST</ref>
		</see-also>
	</function>
	<function name="GROUP_MATCH_COUNT" language="en_US">
		<since>
			<version>1.2.0</version>
		</since>
		<synopsis>
			Counts the number of channels in the groups matching the specified pattern.
		</synopsis>
		<syntax argsep="@">
			<parameter name="groupmatch" required="true">
				<para>A standard regular expression used to match a group name.</para>
			</parameter>
			<parameter name="category">
				<para>A standard regular expression used to match a category name.</para>
			</parameter>
		</syntax>
		<description>
			<para>Calculates the group count for all groups that match the specified pattern.
			Note: category matching is applied after matching based on group.
			Uses standard regular expression matching on both (see regex(7)).</para>
			<para>The count is of group@category assignments, not of distinct channels.
			Every matching group@category assignment of a channel adds 1 to the count, so a channel
			that is a member of more than one matching group@category is counted multiple times.</para>
			<para>GROUP_COUNT counts the same way, so both return the same value for
			equivalent patterns.  See GROUP_COUNT for an example.</para>
		</description>
		<see-also>
			<ref type="function">GROUP_COUNT</ref>
			<ref type="function">GROUP_MATCH_CHANNEL_LIST</ref>
		</see-also>
	</function>
	<function name="GROUP" language="en_US">
		<since>
			<version>1.2.0</version>
		</since>
		<synopsis>
			Gets or sets the channel group.
		</synopsis>
		<syntax>
			<parameter name="category">
				<para>Category name.</para>
			</parameter>
		</syntax>
		<description>
			<para><replaceable>category</replaceable> can be employed for more fine grained group management. Each channel
			can only be member of exactly one group per <replaceable>category</replaceable>.  Once a group is assigned to
			a channel, per-group variables can then be assigned via GROUP_VAR()</para>
		</description>
		<see-also>
			<ref type="function">GROUP_VAR</ref>
		</see-also>
	</function>
	<function name="GROUP_VAR" language="en_US">
		<synopsis>
			Gets or sets a variable on a channel group.
		</synopsis>
		<syntax>
			<parameter name="groupcategory" required="true" argsep="@">
				<argument name="group" required="true" />
				<argument name="category" />
			</parameter>
			<parameter name="varname" required="true">
				<para>Name of the group variable.  This is everything after the last comma,
				so the group may contain commas.</para>
			</parameter>
		</syntax>
		<description>
			<para>
				Once a GROUP() is assigned to a channel, variables can then be attached to that group.  As long as the
				group exists, these variables will exist. When the group no longer exists, the variables will be cleaned up
				automatically.
			</para>
			<para>
				These variables can be considered 'globals for a group of channels'.  These variables are
				like a SHARED() variable but for a collection of channels.
			</para>
			<example>
				On Channel 1
				Set(GROUP()=foo)
				Set(GROUP_VAR(foo,savethis)=123)

				On Channel 2 -- Assuming Channel1 is still up and Channel1 is still a member of GROUP(foo)
				We can now join the same Group and read a Group Variable
				Set(GROUP()=foo)
				NoOp(${GROUP_VAR(foo,savethis)}) &lt;-- This prints '123'

				On Channel 3 -- Assuming Channel1 is still up and Channel1 is still a member of GROUP(foo)
				We do not need to join the group in order to read a Group Variable
				NoOp(${GROUP_VAR(foo,savethis)}) &lt;-- This prints '123'
			</example>
		</description>
		<see-also>
			<ref type="function">GROUP</ref>
			<ref type="function">SHARED</ref>
		</see-also>
	</function>
	<function name="GROUP_CHANNEL_FLAGS" language="en_US">
		<synopsis>
			Sets flags on this channel's membership of a group.
		</synopsis>
		<syntax>
			<parameter name="flag" required="true">
				<para>The flag to set.</para>
				<enumlist>
					<enum name="INHERIT">
						<para>When true, the membership stays on this channel when another call
						takes the channel over, for example when an attended transfer completes
						while this channel is still in an application or still dialing.  Normally
						the group memberships of the call that takes over replace this channel's.
						A membership that stays also takes precedence over a membership of that
						call in the same category.  A false or empty value clears the flag.</para>
					</enum>
				</enumlist>
			</parameter>
			<parameter name="groupcategory" required="true" argsep="@">
				<para>Everything after the first comma, so the group may contain commas.</para>
				<argument name="group" required="true" />
				<argument name="category" />
			</parameter>
		</syntax>
		<description>
			<para>Write only.  The flags apply to this channel's membership of
			<replaceable>group</replaceable>@<replaceable>category</replaceable>, not to the
			group or its other members, and the channel must already be a member, see GROUP().
			The flags are gone once the channel leaves the group.</para>
			<example title="Keep the queue membership of a call that is transferred into the queue">
				same => n,Set(GROUP(queue)=sales)
				same => n,Set(GROUP_CHANNEL_FLAGS(INHERIT,sales@queue)=yes)
			</example>
		</description>
		<see-also>
			<ref type="function">GROUP</ref>
		</see-also>
	</function>
	<function name="GROUP_LIST" language="en_US">
		<since>
			<version>1.2.0</version>
		</since>
		<synopsis>
			Gets a list of the groups set on a channel.
		</synopsis>
		<syntax />
		<description>
			<para>Gets a list of the groups set on a channel.</para>
		</description>
	</function>
	<manager name="GroupSet" language="en_US">
		<synopsis>
			Add channel group assignments
		</synopsis>
		<syntax>
			<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			<parameter name="channel" required="true">
				<para>Channel to operate on.</para>
			</parameter>
			<parameter name="group">
				<para>Group name to set.  If empty, the channel leaves its group in
				<replaceable>category</replaceable>.  It cannot contain an
				<literal>@</literal>.</para>
			</parameter>
			<parameter name="category">
				<para>Category name to set.</para>
			</parameter>
		</syntax>
		<description>
			<para>For more information, see the dialplan function GROUP()</para>
		</description>
	</manager>
	<manager name="GroupRemove" language="en_US">
		<synopsis>
			Remove all channels from a group
		</synopsis>
		<syntax>
			<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			<parameter name="group" required="true">
				<para>Group name to remove.</para>
			</parameter>
			<parameter name="category">
				<para>Category of the group.  If empty, only the group without a category is removed.</para>
			</parameter>
		</syntax>
		<description>
			<para>Removes every channel from <replaceable>group</replaceable>@<replaceable>category</replaceable>,
			which also removes the group and its group variables.  Fails if no channel is in the group.
			For more information, see the dialplan function GROUP()</para>
		</description>
	</manager>
	<application name="DumpGroups" language="en_US">
		<synopsis>
			Dump all group information to the console
		</synopsis>
		<syntax>
			<parameter name="level">
				<para>Minimum verbose level</para>
			</parameter>
		</syntax>
		<description>
			<para>Displays all group assignments and group variables on the console,
			like DumpChan() does for a channel.  If <replaceable>level</replaceable>
			is specified, output is only displayed when the verbose level is
			currently set to that number or greater.</para>
		</description>
		<see-also>
			<ref type="application">DumpChan</ref>
			<ref type="function">GROUP</ref>
			<ref type="function">GROUP_VAR</ref>
		</see-also>
	</application>
	<manager name="GroupVarGet" language="en_US">
		<synopsis>
			Get channel group variables.
		</synopsis>
		<syntax>
			<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			<parameter name="Group" required="true" />
			<parameter name="Category" required="false" />
			<parameter name="Variable" required="true" />
		</syntax>
		<description>
			<para>
				For more information, see the dialplan function GROUP_VAR().
			</para>
		</description>
	</manager>
	<manager name="GroupVarSet" language="en_US">
		<synopsis>
			Set channel group variables.
		</synopsis>
		<syntax>
			<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			<parameter name="Group" required="true" />
			<parameter name="Category" required="false" />
			<parameter name="Variable" required="true" />
			<parameter name="Value" required="false" />
		</syntax>
		<description>
			<para>
				For more information, see the dialplan function GROUP_VAR().
			</para>
		</description>
	</manager>
	<manager name="GroupsShow" language="en_US">
		<synopsis>
			Show channel groups.  With optional filtering
		</synopsis>
		<syntax>
			<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			<parameter name="Group" required="false">
				<para>The exact group name to find, or to use a regular expression: set this parameter to: /regex/</para>
			</parameter>
			<parameter name="Category" required="false">
				<para>The exact category to find, or to use a regular expression: set this parameter to: /regex/</para>
			</parameter>
		</syntax>
		<description>
			<para>
				This will return a list of channel groups that are in use.
				For more information, see the dialplan function GROUP().
			</para>
		</description>
	</manager>
	<manager name="GroupsShowChannels" language="en_US">
		<synopsis>
			Show group channel assignments. With optional filtering
		</synopsis>
		<syntax>
			<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			<parameter name="Group" required="false">
				<para>The exact group name to find, or to use a regular expression: set this parameter to: /regex/</para>
			</parameter>
			<parameter name="Category" required="false">
				<para>The exact category to find, or to use a regular expression: set this parameter to: /regex/</para>
			</parameter>
		</syntax>
		<description>
			<para>
				This will return a list the channels that are within each group.
				For more information, see the dialplan function GROUP().
			</para>
		</description>
	</manager>
	<manager name="GroupsShowVariables" language="en_US">
		<synopsis>
			Show group channel variable assignments.
		</synopsis>
		<syntax>
			<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
		</syntax>
		<description>
			<para>
				This will return a list of groups and the variables assigned in each group.
				For more information, see the dialplan function GROUP_VAR().
			</para>
		</description>
	</manager>
	<managerEvent language="en_US" name="GroupVarGetResponse">
		<managerEventInstance class="EVENT_FLAG_REPORTING">
			<synopsis>
				Raised in response to a a GroupVarGet command
			</synopsis>
			<syntax>
				<parameter name="ActionID">
					<para>ActionID (if any) that was passed into the GroupVarGet request</para>
				</parameter>
				<parameter name="Group">
					<para>Name of the group that the variable is a part of</para>
				</parameter>
				<parameter name="Category">
					<para>Name of the category that the variable is a part of</para>
				</parameter>
				<parameter name="Variable">
					<para>The variable that was requested</para>
				</parameter>
				<parameter name="Value">
					<para>The value of the variable</para>
				</parameter>
			</syntax>
		</managerEventInstance>
	</managerEvent>
	<managerEvent language="en_US" name="GroupsShow">
		<managerEventInstance class="EVENT_FLAG_REPORTING">
			<synopsis>Raised for each group@category in the response to the GroupsShow action.</synopsis>
			<syntax>
				<parameter name="Group">
					<para>The group portion of the group@category</para>
				</parameter>
				<parameter name="Category">
					<para>The category portion of the group@category</para>
				</parameter>
				<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			</syntax>
			<see-also>
				<ref type="manager">GroupsShow</ref>
				<ref type="managerEvent">GroupsShowComplete</ref>
			</see-also>
		</managerEventInstance>
	</managerEvent>
	<managerEvent language="en_US" name="GroupsShowComplete">
		<managerEventInstance class="EVENT_FLAG_REPORTING">
			<synopsis>Raised at the end of the GroupsShow list produced by the GroupsShow action.</synopsis>
			<syntax>
				<parameter name="EventList">
					<para>Conveys the status of the command response list</para>
				</parameter>
				<parameter name="ListItems">
					<para>The total number of list items produced</para>
				</parameter>
				<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			</syntax>
			<see-also>
				<ref type="manager">GroupsShow</ref>
				<ref type="managerEvent">GroupsShow</ref>
			</see-also>
		</managerEventInstance>
	</managerEvent>
	<managerEvent language="en_US" name="GroupsShowChannels">
		<managerEventInstance class="EVENT_FLAG_REPORTING">
			<synopsis>Raised for each channel group assignment in the response to the GroupsShowChannels action.</synopsis>
			<syntax>
				<parameter name="Group">
					<para>The group portion of the group@category</para>
				</parameter>
				<parameter name="Category">
					<para>The category portion of the group@category</para>
				</parameter>
				<parameter name="Channel">
					<para>The channel that is in the group@category</para>
				</parameter>
				<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			</syntax>
			<see-also>
				<ref type="manager">GroupsShowChannels</ref>
				<ref type="managerEvent">GroupsShowChannelsComplete</ref>
			</see-also>
		</managerEventInstance>
	</managerEvent>
	<managerEvent language="en_US" name="GroupsShowChannelsComplete">
		<managerEventInstance class="EVENT_FLAG_REPORTING">
			<synopsis>Raised at the end of the GroupsShowChannels list produced by the GroupsShowChannels action.</synopsis>
			<syntax>
				<parameter name="EventList">
					<para>Conveys the status of the command response list</para>
				</parameter>
				<parameter name="ListItems">
					<para>The total number of list items produced</para>
				</parameter>
				<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			</syntax>
			<see-also>
				<ref type="manager">GroupsShowChannels</ref>
				<ref type="managerEvent">GroupsShowChannels</ref>
			</see-also>
		</managerEventInstance>
	</managerEvent>
	<managerEvent language="en_US" name="GroupsShowVariables">
		<managerEventInstance class="EVENT_FLAG_REPORTING">
			<synopsis>Raised for each group@category in the response to the GroupsShowVariables action.</synopsis>
			<syntax>
				<parameter name="Group">
					<para>The group portion of the group@category</para>
				</parameter>
				<parameter name="Category">
					<para>The category portion of the group@category</para>
				</parameter>
				<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
				<parameter name="Variable(name)">
					<para>The value of the group variable <replaceable>name</replaceable>.
					There is one of these for each variable set on the group@category.</para>
				</parameter>
			</syntax>
			<see-also>
				<ref type="manager">GroupsShowVariables</ref>
				<ref type="managerEvent">GroupsShowVariablesComplete</ref>
			</see-also>
		</managerEventInstance>
	</managerEvent>
	<managerEvent language="en_US" name="GroupsShowVariablesComplete">
		<managerEventInstance class="EVENT_FLAG_REPORTING">
			<synopsis>Raised at the end of the GroupsShowVariables list produced by the GroupsShowVariables action.</synopsis>
			<syntax>
				<parameter name="EventList">
					<para>Conveys the status of the command response list</para>
				</parameter>
				<parameter name="ListItems">
					<para>The total number of list items produced</para>
				</parameter>
				<xi:include xpointer="xpointer(/docs/manager[@name='Login']/syntax/parameter[@name='ActionID'])" />
			</syntax>
			<see-also>
				<ref type="manager">GroupsShowVariables</ref>
				<ref type="managerEvent">GroupsShowVariables</ref>
			</see-also>
		</managerEventInstance>
	</managerEvent>

 ***/

static const char *dumpgroups_app = "DumpGroups";

static int group_count_function_read(struct ast_channel *chan, const char *cmd,
				     char *data, char *buf, size_t len)
{
	int ret = -1;
	int count = -1;
	char group[AST_MAX_GROUP_LEN] = "", category[AST_MAX_CATEGORY_LEN] = "";

	if (!chan) {
		ast_log(LOG_WARNING, "No channel was provided to %s function.\n", cmd);
		return -1;
	}

	ast_app_group_split_group(data, group, sizeof(group), category,
				  sizeof(category));

	/* If no group has been provided let's find one */
	if (ast_strlen_zero(group)) {
		struct ast_group_info *gi = NULL;

		ast_app_group_list_rdlock();
		for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
			if (gi->chan != chan)
				continue;
			if (ast_strlen_zero(category) || (!ast_strlen_zero(gi->category) && !strcasecmp(gi->category, category)))
				break;
		}
		if (gi) {
			ast_copy_string(group, gi->group, sizeof(group));
			if (!ast_strlen_zero(gi->category))
				ast_copy_string(category, gi->category, sizeof(category));
		}
		ast_app_group_list_unlock();
	}

	if ((count = ast_app_group_get_count(group, category)) == -1) {
		ast_log(LOG_NOTICE, "No group could be found for channel '%s'\n", ast_channel_name(chan));
	} else {
		snprintf(buf, len, "%d", count);
		ret = 0;
	}

	return ret;
}

static struct ast_custom_function group_count_function = {
	.name = "GROUP_COUNT",
	.read = group_count_function_read,
	.read_max = 12,
};

static int group_match_count_function_read(struct ast_channel *chan,
					   const char *cmd, char *data, char *buf,
					   size_t len)
{
	char group[AST_MAX_GROUP_LEN] = "";
	char category[AST_MAX_CATEGORY_LEN] = "";

	ast_app_group_split_group(data, group, sizeof(group), category,
				  sizeof(category));

	if (!ast_strlen_zero(group)) {
		int count;
		count = ast_app_group_match_get_count(group, category);
		snprintf(buf, len, "%d", count);
		return 0;
	}

	return -1;
}

static struct ast_custom_function group_match_count_function = {
	.name = "GROUP_MATCH_COUNT",
	.read = group_match_count_function_read,
	.read_max = 12,
	.write = NULL,
};

static int group_function_read(struct ast_channel *chan, const char *cmd,
			       char *data, char *buf, size_t len)
{
	int ret = -1;
	struct ast_group_info *gi = NULL;

	if (!chan) {
		ast_log(LOG_WARNING, "No channel was provided to %s function.\n", cmd);
		return -1;
	}

	ast_app_group_list_rdlock();

	for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
		if (gi->chan != chan)
			continue;
		if (ast_strlen_zero(data))
			break;
		if (!ast_strlen_zero(gi->category) && !strcasecmp(gi->category, data))
			break;
	}

	if (gi) {
		ast_copy_string(buf, gi->group, len);
		ret = 0;
	}

	ast_app_group_list_unlock();

	return ret;
}

static int group_function_write(struct ast_channel *chan, const char *cmd,
				char *data, const char *value)
{
	char grpcat[256];

	if (!chan) {
		ast_log(LOG_WARNING, "No channel was provided to %s function.\n", cmd);
		return -1;
	}

	if (!value) {
		return -1;
	}

	if (!ast_strlen_zero(data)) {
		snprintf(grpcat, sizeof(grpcat), "%s@%s", value, data);
	} else {
		ast_copy_string(grpcat, value, sizeof(grpcat));
	}

	/* A failure has already been logged */
	ast_app_group_set_channel(chan, grpcat);

	return 0;
}

static struct ast_custom_function group_function = {
	.name = "GROUP",
	.read = group_function_read,
	.write = group_function_write,
};

static int group_list_function_read(struct ast_channel *chan, const char *cmd,
				    char *data, char *buf, size_t len)
{
	struct ast_group_info *gi = NULL;
	char tmp1[1024] = "";
	char tmp2[1024] = "";

	if (!chan)
		return -1;

	ast_app_group_list_rdlock();

	for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
		if (gi->chan != chan)
			continue;
		if (!ast_strlen_zero(tmp1)) {
			ast_copy_string(tmp2, tmp1, sizeof(tmp2));
			if (!ast_strlen_zero(gi->category))
				snprintf(tmp1, sizeof(tmp1), "%s %s@%s", tmp2, gi->group, gi->category);
			else
				snprintf(tmp1, sizeof(tmp1), "%s %s", tmp2, gi->group);
		} else {
			if (!ast_strlen_zero(gi->category))
				snprintf(tmp1, sizeof(tmp1), "%s@%s", gi->group, gi->category);
			else
				snprintf(tmp1, sizeof(tmp1), "%s", gi->group);
		}
	}

	ast_app_group_list_unlock();

	ast_copy_string(buf, tmp1, len);

	return 0;
}

static struct ast_custom_function group_list_function = {
	.name = "GROUP_LIST",
	.read = group_list_function_read,
	.write = NULL,
};

/* GROUP_VAR and related */

/*!
 * \internal
 * \brief Parse the "group[@category],varname" argument of GROUP_VAR()
 *
 * The variable name is everything after the last comma, a group may contain commas.
 *
 * \retval 0 on success
 * \retval -1 on failure, which has been logged
 */
static int group_var_parse(char *data, char *group, size_t group_size, char *category,
	size_t category_size, char **varname)
{
	char *name = ast_strlen_zero(data) ? NULL : strrchr(data, ',');

	if (name) {
		*name++ = '\0';
	}

	if (ast_strlen_zero(data) || ast_strlen_zero(name)) {
		ast_log(LOG_WARNING, "Syntax GROUP_VAR(group[@category],<varname>)\n");
		return -1;
	}

	if (ast_app_group_split_group(data, group, group_size, category, category_size)
		|| ast_strlen_zero(group)) {
		ast_log(LOG_WARNING, "GROUP_VAR() Invalid group@category '%s'\n", data);
		return -1;
	}

	*varname = name;

	return 0;
}

static int group_var_function_read(struct ast_channel *chan, const char *cmd,
	char *data, char *buf, size_t len)
{
	char group[AST_MAX_GROUP_LEN] = "";
	char category[AST_MAX_CATEGORY_LEN] = "";
	char *variable_value;
	char *varname;

	buf[0] = '\0';

	if (group_var_parse(data, group, sizeof(group), category, sizeof(category), &varname)) {
		return -1;
	}

	variable_value = ast_app_group_get_var(group, category, varname);

	if (variable_value) {
		ast_copy_string(buf, variable_value, len);
		ast_free(variable_value);
	}

	return 0;
}

static int group_var_function_write(struct ast_channel *chan, const char *cmd,
				char *data, const char *value)
{
	char group[AST_MAX_GROUP_LEN] = "";
	char category[AST_MAX_CATEGORY_LEN] = "";
	char *varname;

	if (group_var_parse(data, group, sizeof(group), category, sizeof(category), &varname)) {
		return -1;
	}

	/* ast_app_group_set_var() logs why it failed */
	return ast_app_group_set_var(chan, group, category, varname, S_OR(value, "")) ? -1 : 0;
}

/*!
 * \internal
 * \brief Append an AMI header to a response, with its value escaped
 *
 * Groups, categories, group variables and their values are set by the dialplan,
 * often from what a caller sent.  They are escaped like the value of a VarSet
 * event, so they cannot add headers or events of their own.
 *
 * \retval 0 on success
 * \retval -1 on allocation failure
 */
static int ami_append_escaped(struct ast_str **str, const char *header, const char *value)
{
	char *escaped;
	int res;

	if (ast_strlen_zero(value)) {
		return ast_str_append(str, 0, "%s: \r\n", header) < 0 ? -1 : 0;
	}

	if (!(escaped = ast_escape_c_alloc(value))) {
		return -1;
	}
	res = ast_str_append(str, 0, "%s: %s\r\n", header, escaped);
	ast_free(escaped);

	return res < 0 ? -1 : 0;
}

/*!
 * \internal
 * \brief Append the ActionID header of an action, if it has one, to a response
 *
 * \retval 0 on success
 * \retval -1 on allocation failure
 */
static int ami_append_action_id(struct ast_str **str, const struct message *m)
{
	const char *id = astman_get_header(m, "ActionID");

	if (ast_strlen_zero(id)) {
		return 0;
	}

	return ast_str_append(str, 0, "ActionID: %s\r\n", id) < 0 ? -1 : 0;
}

static int manager_group_set(struct mansession *s, const struct message *m)
{
	const char *channel = astman_get_header(m, "Channel");
	const char *group = astman_get_header(m, "Group");
	const char *category = astman_get_header(m, "Category");
	char group_category[AST_MAX_GROUP_LEN + AST_MAX_CATEGORY_LEN + 1];
	struct ast_channel *chan;

	if (ast_strlen_zero(channel)) {
		astman_send_error(s, m, "Channel not specified.");
		return AMI_SUCCESS;
	}

	/* The group and category are joined with an '@' and split again at the first one */
	if (strchr(group, '@')) {
		astman_send_error(s, m, "Group cannot contain '@'.");
		return AMI_SUCCESS;
	}

	if (strlen(group) >= AST_MAX_GROUP_LEN || strlen(category) >= AST_MAX_CATEGORY_LEN) {
		astman_send_error(s, m, "Group or category too long.");
		return AMI_SUCCESS;
	}

	chan = ast_channel_get_by_name(channel);
	if (!chan) {
		astman_send_error(s, m, "Channel not found.");
		return AMI_SUCCESS;
	}

	snprintf(group_category, sizeof(group_category), "%s@%s", group, category);

	if (ast_app_group_set_channel(chan, group_category)) {
		astman_send_error(s, m, "Group set failed.");
	} else {
		astman_send_ack(s, m, "Group Set");
	}

	ast_channel_unref(chan);

	return AMI_SUCCESS;
}

static int manager_group_remove(struct mansession *s, const struct message *m)
{
	const char *group = astman_get_header(m, "Group");
	const char *category = astman_get_header(m, "Category");
	int removed;

	if (ast_strlen_zero(group)) {
		astman_send_error(s, m, "No group specified.");
		return AMI_SUCCESS;
	}

	removed = ast_app_group_remove_all_channels(group, category);
	if (removed > 0) {
		astman_send_ack(s, m, "Group Removed");
	} else if (removed == 0) {
		astman_send_error(s, m, "Group not found.");
	} else {
		astman_send_error(s, m, "Group remove failed.");
	}

	return AMI_SUCCESS;
}

static int manager_group_var_get(struct mansession *s, const struct message *m)
{
	const char *group = astman_get_header(m, "Group");
	const char *category = astman_get_header(m, "Category");
	const char *variable = astman_get_header(m, "Variable");
	char *variable_value;
	struct ast_str *event;

	if (ast_strlen_zero(group)) {
		astman_send_error(s, m, "No group specified.");
		return AMI_SUCCESS;
	}

	if (ast_strlen_zero(variable)) {
		astman_send_error(s, m, "No variable specified.");
		return AMI_SUCCESS;
	}

	variable_value = ast_app_group_get_var(group, category, variable);

	if (!variable_value) {
		astman_send_error(s, m, "Group variable not found");
		return AMI_SUCCESS;
	}

	event = ast_str_create(256);
	if (!event
		|| ami_append_escaped(&event, "Group", group)
		|| ami_append_escaped(&event, "Category", category)
		|| ami_append_escaped(&event, "Variable", variable)
		|| ami_append_escaped(&event, "Value", variable_value)
		|| ami_append_action_id(&event, m)) {
		astman_send_error(s, m, "Memory Allocation Failure");
		ast_free(event);
		ast_free(variable_value);
		return AMI_SUCCESS;
	}

	astman_send_ack(s, m, "Result will follow");
	astman_append(s, "Event: GroupVarGetResponse\r\n%s\r\n", ast_str_buffer(event));

	ast_free(event);
	ast_free(variable_value);

	return AMI_SUCCESS;
}

static int manager_group_var_set(struct mansession *s, const struct message *m)
{
	const char *group = astman_get_header(m, "Group");
	const char *category = astman_get_header(m, "Category");
	const char *variable = astman_get_header(m, "Variable");
	const char *value = astman_get_header(m, "Value");
	int result = 0;

	if (ast_strlen_zero(group)) {
		astman_send_error(s, m, "No group specified.");
		return AMI_SUCCESS;
	}

	if (ast_strlen_zero(variable)) {
		astman_send_error(s, m, "No variable specified.");
		return AMI_SUCCESS;
	}

	result = ast_app_group_set_var(NULL, group, category, variable, value);

	if (result == -1) {
		astman_send_error(s, m, "Variable set failed (group doesn't exist)");
		return AMI_SUCCESS;
	} else if (result != 0) {
		astman_send_error(s, m, "Variable set failed");
		return AMI_SUCCESS;
	}

	astman_send_ack(s, m, "Variable Set");

	return AMI_SUCCESS;
}

/*! \brief A Group or Category filter of the GroupsShow actions */
struct groups_show_filter {
	const char *name;	/*!< Exact name to match, or NULL */
	regex_t regex;		/*!< Compiled regex to match, if has_regex is set */
	int has_regex;
};

/*!
 * \internal
 * \brief Set up a filter from an AMI header that is empty, an exact name, or a /regex/
 *
 * \retval 0 on success, groups_show_filter_destroy() must be called
 * \retval -1 on failure, an error was sent to the client
 */
static int groups_show_filter_init(struct mansession *s, const struct message *m, char *header, struct groups_show_filter *filter)
{
	const char *value = astman_get_header(m, header);
	struct ast_str *pattern;

	memset(filter, 0, sizeof(*filter));

	if (ast_strlen_zero(value)) {
		return 0;
	}

	if (value[0] != '/') {
		filter->name = value;
		return 0;
	}

	pattern = ast_str_create(strlen(value));
	if (!pattern) {
		astman_send_error(s, m, "Memory Allocation Failure");
		return -1;
	}

	/* Make "/regex/" into "regex" */
	if (ast_regex_string_to_regex_pattern(value, &pattern) != 0) {
		astman_send_error_va(s, m, "Regex format invalid, %s param should be /regex/", header);
		ast_free(pattern);
		return -1;
	}

	if (regcomp(&filter->regex, ast_str_buffer(pattern), REG_EXTENDED | REG_NOSUB)) {
		astman_send_error_va(s, m, "Regex compile failed on: %s", value);
		ast_free(pattern);
		return -1;
	}

	ast_free(pattern);
	filter->has_regex = 1;

	return 0;
}

static int groups_show_filter_match(const struct groups_show_filter *filter, const char *value)
{
	if (filter->has_regex) {
		return !regexec(&filter->regex, value, 0, NULL, 0);
	}

	return !filter->name || !strcasecmp(filter->name, value);
}

static void groups_show_filter_destroy(struct groups_show_filter *filter)
{
	if (filter->has_regex) {
		regfree(&filter->regex);
	}
}

/*!
 * \internal
 * \brief Send the list built by a GroupsShow action
 *
 * The list is built while holding a group lock and sent after releasing it,
 * so a slow AMI client does not hold up the channels.
 */
static void groups_show_send(struct mansession *s, const struct message *m, char *ack,
	const char *event, struct ast_str *list, int items, int failed)
{
	if (failed) {
		astman_send_error(s, m, "Memory Allocation Failure");
		return;
	}

	astman_send_listack(s, m, ack, "start");
	astman_append(s, "%s", ast_str_buffer(list));
	astman_send_list_complete_start(s, m, event, items);
	astman_send_list_complete_end(s);
}

static int manager_groups_show(struct mansession *s, const struct message *m)
{
	struct groups_show_filter group_filter;
	struct groups_show_filter category_filter;
	struct ast_group_meta *gmi;
	struct ast_str *list;
	int groups = 0;
	int failed = 0;

	if (!(list = ast_str_create(256))) {
		astman_send_error(s, m, "Memory Allocation Failure");
		return AMI_SUCCESS;
	}

	if (groups_show_filter_init(s, m, "Group", &group_filter)) {
		ast_free(list);
		return AMI_SUCCESS;
	}

	if (groups_show_filter_init(s, m, "Category", &category_filter)) {
		groups_show_filter_destroy(&group_filter);
		ast_free(list);
		return AMI_SUCCESS;
	}

	ast_app_group_meta_rdlock();
	for (gmi = ast_app_group_meta_head(); gmi; gmi = AST_LIST_NEXT(gmi, group_meta_list)) {
		if (!groups_show_filter_match(&group_filter, gmi->group)
			|| !groups_show_filter_match(&category_filter, gmi->category)) {
			continue;
		}

		if (ast_str_append(&list, 0, "Event: GroupsShow\r\n") < 0
			|| ami_append_escaped(&list, "Group", gmi->group)
			|| ami_append_escaped(&list, "Category", gmi->category)
			|| ami_append_action_id(&list, m)
			|| ast_str_append(&list, 0, "\r\n") < 0) {
			failed = 1;
			break;
		}

		groups++;
	}
	ast_app_group_meta_unlock();

	groups_show_send(s, m, "Groups will follow", "GroupsShowComplete", list, groups, failed);

	groups_show_filter_destroy(&group_filter);
	groups_show_filter_destroy(&category_filter);
	ast_free(list);

	return AMI_SUCCESS;
}

static int manager_groups_show_channels(struct mansession *s, const struct message *m)
{
	struct groups_show_filter group_filter;
	struct groups_show_filter category_filter;
	struct ast_group_info *gi;
	struct ast_str *list;
	int channels = 0;
	int failed = 0;

	if (!(list = ast_str_create(256))) {
		astman_send_error(s, m, "Memory Allocation Failure");
		return AMI_SUCCESS;
	}

	if (groups_show_filter_init(s, m, "Group", &group_filter)) {
		ast_free(list);
		return AMI_SUCCESS;
	}

	if (groups_show_filter_init(s, m, "Category", &category_filter)) {
		groups_show_filter_destroy(&group_filter);
		ast_free(list);
		return AMI_SUCCESS;
	}

	ast_app_group_list_rdlock();
	for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
		/* A group set without a category has a NULL category */
		const char *category = S_OR(gi->category, "");

		if (!groups_show_filter_match(&group_filter, gi->group)
			|| !groups_show_filter_match(&category_filter, category)) {
			continue;
		}

		if (ast_str_append(&list, 0, "Event: GroupsShowChannels\r\n") < 0
			|| ami_append_escaped(&list, "Group", gi->group)
			|| ami_append_escaped(&list, "Category", category)
			|| ast_str_append(&list, 0, "Channel: %s\r\n", ast_channel_name(gi->chan)) < 0
			|| ami_append_action_id(&list, m)
			|| ast_str_append(&list, 0, "\r\n") < 0) {
			failed = 1;
			break;
		}

		channels++;
	}
	ast_app_group_list_unlock();

	groups_show_send(s, m, "Group channels will follow", "GroupsShowChannelsComplete", list, channels, failed);

	groups_show_filter_destroy(&group_filter);
	groups_show_filter_destroy(&category_filter);
	ast_free(list);

	return AMI_SUCCESS;
}

static int manager_groups_show_variables(struct mansession *s, const struct message *m)
{
	struct ast_group_meta *gmi;
	struct ast_var_t *vardata;
	struct ast_str *list;
	struct ast_str *header;
	int groups = 0;
	int failed = 0;

	list = ast_str_create(256);
	header = ast_str_create(64);
	if (!list || !header) {
		astman_send_error(s, m, "Memory Allocation Failure");
		ast_free(list);
		ast_free(header);
		return AMI_SUCCESS;
	}

	ast_app_group_meta_rdlock();
	for (gmi = ast_app_group_meta_head(); gmi; gmi = AST_LIST_NEXT(gmi, group_meta_list)) {
		if (ast_str_append(&list, 0, "Event: GroupsShowVariables\r\n") < 0
			|| ami_append_escaped(&list, "Group", gmi->group)
			|| ami_append_escaped(&list, "Category", gmi->category)
			|| ami_append_action_id(&list, m)) {
			failed = 1;
		}

		AST_LIST_TRAVERSE(&gmi->varshead, vardata, entries) {
			char *name;

			if (failed) {
				break;
			}

			/* The name is part of the header */
			if (!(name = ast_escape_c_alloc(ast_var_name(vardata)))
				|| ast_str_set(&header, 0, "Variable(%s)", name) < 0
				|| ami_append_escaped(&list, ast_str_buffer(header), ast_var_value(vardata))) {
				failed = 1;
			}
			ast_free(name);
		}

		if (failed || ast_str_append(&list, 0, "\r\n") < 0) {
			failed = 1;
			break;
		}

		groups++;
	}
	ast_app_group_meta_unlock();

	groups_show_send(s, m, "Group variables will follow", "GroupsShowVariablesComplete", list, groups, failed);

	ast_free(list);
	ast_free(header);

	return AMI_SUCCESS;
}

static int group_channel_flags_function_write(struct ast_channel *chan, const char *cmd,
	char *data, const char *value)
{
	char group[AST_MAX_GROUP_LEN] = "", category[AST_MAX_CATEGORY_LEN] = "";
	unsigned int flags = 0;
	char *groupcategory = data;
	char *flag;

	if (!chan) {
		ast_log(LOG_WARNING, "GROUP_CHANNEL_FLAGS() requires a channel\n");
		return -1;
	}

	/* Only split off the flag, a group may contain commas */
	flag = strsep(&groupcategory, ",");

	if (ast_strlen_zero(flag) || ast_strlen_zero(groupcategory)
		|| ast_app_group_split_group(groupcategory, group, sizeof(group), category, sizeof(category))
		|| ast_strlen_zero(group)) {
		ast_log(LOG_WARNING, "Syntax GROUP_CHANNEL_FLAGS(INHERIT,group[@category])=<yes|no>, a group is limited to %d and a category to %d characters\n",
			AST_MAX_GROUP_LEN - 1, AST_MAX_CATEGORY_LEN - 1);
		return -1;
	}

	if (strcasecmp(flag, "INHERIT")) {
		ast_log(LOG_WARNING, "GROUP_CHANNEL_FLAGS() Unknown flag '%s'\n", flag);
		return -1;
	}

	if (ast_true(value)) {
		flags |= AST_GROUP_INHERIT_MASQUERADE;
	} else if (!ast_strlen_zero(value) && !ast_false(value)) {
		ast_log(LOG_WARNING, "GROUP_CHANNEL_FLAGS(INHERIT,%s) Invalid value '%s'\n", groupcategory, value);
		return -1;
	}

	if (ast_app_group_set_inherit(chan, group, category, flags)) {
		ast_log(LOG_WARNING, "<%s> GROUP_CHANNEL_FLAGS(INHERIT,%s) Channel is not a member of this group\n",
			ast_channel_name(chan), groupcategory);
		return -1;
	}

	return 0;
}

static struct ast_custom_function group_channel_flags_function = {
	.name = "GROUP_CHANNEL_FLAGS",
	.write = group_channel_flags_function_write,
};

static struct ast_custom_function group_var_function = {
	.name = "GROUP_VAR",
	.read = group_var_function_read,
	.write = group_var_function_write,
};

/*!
 * \internal
 * \brief Compile the group and category regexes of a GROUP_MATCH function
 *
 * An empty group or category matches anything and is not compiled.
 *
 * \retval 0 on success, group_match_regfree() must be called
 * \retval -1 on failure
 */
static int group_match_regcomp(const char *group, regex_t *group_regex, const char *category, regex_t *category_regex)
{
	if (!ast_strlen_zero(group) && regcomp(group_regex, group, REG_EXTENDED | REG_NOSUB)) {
		ast_log(LOG_ERROR, "Regex compile failed on: %s\n", group);
		return -1;
	}

	if (!ast_strlen_zero(category) && regcomp(category_regex, category, REG_EXTENDED | REG_NOSUB)) {
		ast_log(LOG_ERROR, "Regex compile failed on: %s\n", category);
		if (!ast_strlen_zero(group)) {
			regfree(group_regex);
		}
		return -1;
	}

	return 0;
}

static void group_match_regfree(const char *group, regex_t *group_regex, const char *category, regex_t *category_regex)
{
	if (!ast_strlen_zero(group)) {
		regfree(group_regex);
	}

	if (!ast_strlen_zero(category)) {
		regfree(category_regex);
	}
}

/*!
 * \internal
 * \brief Append an item to a comma separated list in a buffer, if all of it fits
 *
 * \param buf      the buffer, which holds a string
 * \param len      size of the buffer
 * \param out_len  length of the string in the buffer, updated
 * \param item     the item to append
 *
 * \retval 0 The item was appended
 * \retval 1 The item does not fit, the buffer is unchanged
 */
static int group_list_append(char *buf, size_t len, size_t *out_len, const char *item)
{
	size_t item_len = strlen(item);
	/* Optional separator, the item and the terminating NULL */
	size_t needed = (*out_len ? 1 : 0) + item_len + 1;

	if (*out_len + needed > len) {
		return 1;
	}

	if (*out_len) {
		buf[(*out_len)++] = ',';
	}
	memcpy(buf + *out_len, item, item_len);
	*out_len += item_len;
	buf[*out_len] = '\0';

	return 0;
}

/*!
 * \internal
 * \brief Set, or clear, the variable that reports a truncated list
 *
 * Only a channel has variables to set.  With no channel pbx_builtin_setvar_helper()
 * would modify a global variable instead, so do nothing.
 *
 * Call this after releasing the group locks, setting a variable locks the channel.
 */
static void group_list_set_error(struct ast_channel *chan, const char *variable, int truncated)
{
	if (chan) {
		pbx_builtin_setvar_helper(chan, variable, truncated ? "TRUNCATED" : NULL);
	}
}

static int group_match_list_function_read(struct ast_channel *chan, const char *cmd,
	char *data, char *buf, size_t len)
{
	struct ast_group_meta *gmi = NULL;
	char groupmatch[AST_MAX_GROUP_LEN] = "";
	char categorymatch[AST_MAX_CATEGORY_LEN] = "";
	char item[AST_MAX_GROUP_LEN + AST_MAX_CATEGORY_LEN + 1];
	size_t out_len = 0;
	int truncated = 0;
	regex_t regexbuf_group;
	regex_t regexbuf_category;

	buf[0] = '\0';

	if (ast_app_group_split_group(data, groupmatch, sizeof(groupmatch), categorymatch, sizeof(categorymatch))) {
		ast_log(LOG_WARNING, "GROUP_MATCH_LIST() The group or category regular expression of '%s' is too long\n", S_OR(data, ""));
		return -1;
	}

	if (group_match_regcomp(groupmatch, &regexbuf_group, categorymatch, &regexbuf_category)) {
		return -1;
	}

	/* Traverse all groups, and keep track of what we find */
	ast_app_group_meta_rdlock();
	for (gmi = ast_app_group_meta_head(); gmi; gmi = AST_LIST_NEXT(gmi, group_meta_list)) {
		if ((!ast_strlen_zero(groupmatch) && regexec(&regexbuf_group, gmi->group, 0, NULL, 0))
			|| (!ast_strlen_zero(categorymatch) && (ast_strlen_zero(gmi->category) || regexec(&regexbuf_category, gmi->category, 0, NULL, 0)))) {
			continue;
		}

		if (ast_strlen_zero(gmi->category)) {
			snprintf(item, sizeof(item), "%s", gmi->group);
		} else {
			snprintf(item, sizeof(item), "%s@%s", gmi->group, gmi->category);
		}

		if (group_list_append(buf, len, &out_len, item)) {
			truncated = 1;
			break;
		}
	}
	ast_app_group_meta_unlock();

	group_match_regfree(groupmatch, &regexbuf_group, categorymatch, &regexbuf_category);

	if (truncated) {
		ast_log(LOG_WARNING, "GROUP_MATCH_LIST(%s) Group list too large for buffer, truncating.\n", S_OR(data, ""));
	}

	group_list_set_error(chan, "GROUP_MATCH_LIST_ERROR", truncated);

	return 0;
}

static int dumpgroups_exec(struct ast_channel *chan, const char *data)
{
#define FORMAT_STRING_CHANNELS "%-25s  %-20s  %-20s\n"
#define FORMAT_STRING_GROUPS   "%-20s  %-20s\n"
#define FORMAT_STRING_VAR      "     %s=%s\n"

	static char *line     = "================================================================================";
	static char *thinline = "--------------------------------------------------------------------------------";
	struct ast_group_info *gi = NULL;
	struct ast_group_meta *gmi = NULL;
	struct ast_var_t *variable = NULL;
	struct ast_str *out;
	int numchans = 0;
	int numgroups = 0;
	int level = 0;

	if (!ast_strlen_zero(data)) {
		level = atoi(data);
	}

	if (!VERBOSITY_ATLEAST(level)) {
		return 0;
	}

	if (!(out = ast_str_create(4096))) {
		ast_log(LOG_ERROR, "Unable to allocate memory.  Cannot proceed with DumpGroups().\n");
		return -1;
	}

	/* Group assignments */
	ast_str_append(&out, 0, FORMAT_STRING_CHANNELS, "Channel", "Group", "Category");

	ast_app_group_list_rdlock();
	for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
		ast_str_append(&out, 0, FORMAT_STRING_CHANNELS, ast_channel_name(gi->chan), gi->group, S_OR(gi->category, "(default)"));
		numchans++;
	}
	ast_app_group_list_unlock();

	ast_str_append(&out, 0, "%d active group assignment%s\n%s\n", numchans, ESS(numchans), thinline);

	/* Groups and their variables */
	ast_str_append(&out, 0, FORMAT_STRING_GROUPS, "Group", "Category");
	ast_str_append(&out, 0, FORMAT_STRING_VAR, "Variable", "Value");

	ast_app_group_meta_rdlock();
	for (gmi = ast_app_group_meta_head(); gmi; gmi = AST_LIST_NEXT(gmi, group_meta_list)) {
		ast_str_append(&out, 0, FORMAT_STRING_GROUPS, gmi->group, S_OR(gmi->category, "(default)"));
		numgroups++;

		AST_LIST_TRAVERSE(&gmi->varshead, variable, entries) {
			ast_str_append(&out, 0, FORMAT_STRING_VAR, ast_var_name(variable), ast_var_value(variable));
		}
	}
	ast_app_group_meta_unlock();

	ast_str_append(&out, 0, "%d active group%s\n", numgroups, ESS(numgroups));

	ast_verb(level, "\n"
		"Dumping Info For Groups:\n"
		"%s\n"
		"%s%s\n", line, ast_str_buffer(out), line);

	ast_free(out);

	return 0;

#undef FORMAT_STRING_CHANNELS
#undef FORMAT_STRING_GROUPS
#undef FORMAT_STRING_VAR
}

static struct ast_custom_function group_match_list_function = {
	.name = "GROUP_MATCH_LIST",
	.read = group_match_list_function_read,
	.write = NULL,
};

/*!
 * \internal
 * \brief Build a comma separated list of the channels that are members of matching groups
 *
 * An empty group or category matches anything.  Without regex the group and category
 * are compared exactly (case insensitive).  With regex, group_regex and category_regex
 * are used, each only when the group or category is not empty.
 *
 * Each matching group@category adds its member channels to the list.  A channel that is
 * a member of more than one matching group@category is included for each of those
 * matches, so it can appear multiple times.
 * The list never contains a partial channel name.
 *
 * \retval 0 The complete list was written to buf
 * \retval 1 The list did not fit in buf and was truncated
 */
static int group_channel_list_build(char *buf, size_t len, const char *group, const char *category,
	int regex, const regex_t *group_regex, const regex_t *category_regex)
{
	struct ast_group_info *gi;
	size_t out_len = 0;
	int truncated = 0;

	buf[0] = '\0';

	ast_app_group_list_rdlock();
	for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
		if (regex) {
			if (!ast_strlen_zero(group) && regexec(group_regex, gi->group, 0, NULL, 0)) {
				continue;
			}
			if (!ast_strlen_zero(category) && (ast_strlen_zero(gi->category) || regexec(category_regex, gi->category, 0, NULL, 0))) {
				continue;
			}
		} else {
			if (!ast_strlen_zero(group) && strcasecmp(gi->group, group)) {
				continue;
			}
			if (!ast_strlen_zero(category) && (ast_strlen_zero(gi->category) || strcasecmp(gi->category, category))) {
				continue;
			}
		}

		if (group_list_append(buf, len, &out_len, ast_channel_name(gi->chan))) {
			truncated = 1;
			break;
		}
	}
	ast_app_group_list_unlock();

	return truncated;
}

static int group_channel_list_function_read(struct ast_channel *chan, const char *cmd, char *data, char *buf, size_t len)
{
	char group[AST_MAX_GROUP_LEN] = "";
	char category[AST_MAX_CATEGORY_LEN] = "";
	int truncated;

	buf[0] = '\0';

	if (ast_app_group_split_group(data, group, sizeof(group), category, sizeof(category))) {
		ast_log(LOG_WARNING, "GROUP_CHANNEL_LIST() The group or category of '%s' is too long\n", S_OR(data, ""));
		return -1;
	}

	truncated = group_channel_list_build(buf, len, group, category, 0, NULL, NULL);
	if (truncated) {
		ast_log(LOG_WARNING, "GROUP_CHANNEL_LIST(%s) Channel membership list too large for buffer, truncating.\n", S_OR(data, ""));
	}

	group_list_set_error(chan, "GROUP_CHANNEL_LIST_ERROR", truncated);

	return 0;
}

static struct ast_custom_function group_channel_list_function = {
	.name = "GROUP_CHANNEL_LIST",
	.read = group_channel_list_function_read,
};

static int group_match_channel_list_function_read(struct ast_channel *chan, const char *cmd, char *data, char *buf, size_t len)
{
	char groupmatch[AST_MAX_GROUP_LEN] = "";
	char categorymatch[AST_MAX_CATEGORY_LEN] = "";
	regex_t regexbuf_group;
	regex_t regexbuf_category;
	int truncated;

	buf[0] = '\0';

	if (ast_app_group_split_group(data, groupmatch, sizeof(groupmatch), categorymatch, sizeof(categorymatch))) {
		ast_log(LOG_WARNING, "GROUP_MATCH_CHANNEL_LIST() The group or category regular expression of '%s' is too long\n", S_OR(data, ""));
		return -1;
	}

	if (group_match_regcomp(groupmatch, &regexbuf_group, categorymatch, &regexbuf_category)) {
		return -1;
	}

	truncated = group_channel_list_build(buf, len, groupmatch, categorymatch, 1, &regexbuf_group, &regexbuf_category);
	if (truncated) {
		ast_log(LOG_WARNING, "GROUP_MATCH_CHANNEL_LIST(%s) Channel membership list too large for buffer, truncating.\n", S_OR(data, ""));
	}

	group_match_regfree(groupmatch, &regexbuf_group, categorymatch, &regexbuf_category);

	group_list_set_error(chan, "GROUP_MATCH_CHANNEL_LIST_ERROR", truncated);

	return 0;
}

static struct ast_custom_function group_match_channel_list_function = {
	.name = "GROUP_MATCH_CHANNEL_LIST",
	.read = group_match_channel_list_function_read,
};

#ifdef TEST_FRAMEWORK

/*!
 * \internal
 * \brief Run GROUP_CHANNEL_LIST or GROUP_MATCH_CHANNEL_LIST and compare the result
 *
 * \retval 1 The result matched the expected value
 */
static int check_channel_list(struct ast_test *test, int match, const char *data, const char *expected_fmt, ...)
	__attribute__((format(printf, 4, 5)));

static int check_channel_list(struct ast_test *test, int match, const char *data, const char *expected_fmt, ...)
{
	char expected[512];
	char buf[512];
	char *args = ast_strdupa(data);
	va_list ap;
	int res;

	va_start(ap, expected_fmt);
	vsnprintf(expected, sizeof(expected), expected_fmt, ap);
	va_end(ap);

	if (match) {
		res = group_match_channel_list_function_read(NULL, "GROUP_MATCH_CHANNEL_LIST", args, buf, sizeof(buf));
	} else {
		res = group_channel_list_function_read(NULL, "GROUP_CHANNEL_LIST", args, buf, sizeof(buf));
	}

	if (res || strcmp(buf, expected)) {
		ast_test_status_update(test, "%s(%s): expected '%s', got '%s' (result %d)\n",
			match ? "GROUP_MATCH_CHANNEL_LIST" : "GROUP_CHANNEL_LIST", data, expected, buf, res);
		return 0;
	}

	return 1;
}

/*!
 * \internal
 * \brief Run GROUP_CHANNEL_LIST or GROUP_MATCH_CHANNEL_LIST with no filter
 *
 * Other channels may be in groups too, so only check that the test channels are
 * listed once for each of their groups: names[1] is in two groups, the others in one.
 *
 * \retval 1 The result was as expected
 */
static int check_channel_list_all(struct ast_test *test, int match, const char **names)
{
	char buf[4096];
	char data[] = "";
	char *list = buf;
	char *entry;
	int counts[4] = { 0, };
	size_t i;
	int res;

	if (match) {
		res = group_match_channel_list_function_read(NULL, "GROUP_MATCH_CHANNEL_LIST", data, buf, sizeof(buf));
	} else {
		res = group_channel_list_function_read(NULL, "GROUP_CHANNEL_LIST", data, buf, sizeof(buf));
	}

	if (res) {
		ast_test_status_update(test, "%s() failed\n", match ? "GROUP_MATCH_CHANNEL_LIST" : "GROUP_CHANNEL_LIST");
		return 0;
	}

	while ((entry = strsep(&list, ","))) {
		for (i = 0; i < ARRAY_LEN(counts); i++) {
			if (!strcmp(entry, names[i])) {
				counts[i]++;
			}
		}
	}

	if (counts[0] != 1 || counts[1] != 2 || counts[2] != 1 || counts[3] != 1) {
		ast_test_status_update(test, "%s(): expected the test channels listed 1, 2, 1 and 1 times, got %d, %d, %d and %d\n",
			match ? "GROUP_MATCH_CHANNEL_LIST" : "GROUP_CHANNEL_LIST", counts[0], counts[1], counts[2], counts[3]);
		return 0;
	}

	return 1;
}

AST_TEST_DEFINE(test_group_channel_lists)
{
	struct ast_channel *chans[4] = { NULL, };
	const char *names[4] = { NULL, };
	enum ast_test_result_state res = AST_TEST_PASS;
	char buf[512];
	char data[128];
	const char *var;
	size_t i;

	switch (cmd) {
	case TEST_INIT:
		info->name = "group_channel_lists";
		info->category = "/funcs/func_groupcount/";
		info->summary = "GROUP_CHANNEL_LIST, GROUP_MATCH_CHANNEL_LIST and GROUP_MATCH_LIST";
		info->description =
			"Tests exact and regular expression matching of the group channel list\n"
			"functions, that each matching group lists its member channels (so a channel\n"
			"in two matching groups is listed twice), that truncation never returns a\n"
			"partial channel name, and that the error variables are only touched when\n"
			"there is a channel to set them on.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	for (i = 0; i < ARRAY_LEN(chans); i++) {
		chans[i] = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
			NULL, NULL, NULL, NULL, 0, "TestGroupChannel%d", (int) i);
		if (!chans[i]) {
			res = AST_TEST_FAIL;
			goto cleanup;
		}
		ast_channel_unlock(chans[i]);
		names[i] = ast_channel_name(chans[i]);
	}

	/* chans[1] is in two groups, with different categories.  Each matching group
	 * lists its member channels, so when both match chans[1] is listed twice. */
	ast_app_group_set_channel(chans[0], "gclgroupname@gclcategoryname");
	ast_app_group_set_channel(chans[1], "gclfoo@gclbar");
	ast_app_group_set_channel(chans[2], "gclfoo@gclbarbill");
	ast_app_group_set_channel(chans[3], "gclanything@gclsomethingelse");
	ast_app_group_set_channel(chans[1], "gclfoo2@gclbar2");

	/* Exact matching */
	if (!check_channel_list(test, 0, "gclfoo@gclbar", "%s", names[1])
		|| !check_channel_list(test, 0, "GCLFOO@GCLBAR", "%s", names[1])
		|| !check_channel_list(test, 0, "gclfoo", "%s,%s", names[1], names[2])
		|| !check_channel_list(test, 0, "@gclbar", "%s", names[1])
		|| !check_channel_list(test, 0, "gclfoo@nosuchcategory", "%s", "")
		|| !check_channel_list(test, 0, "nosuchgroup", "%s", "")
		|| !check_channel_list_all(test, 0, names)) {
		res = AST_TEST_FAIL;
	}

	/* Regular expression matching.  A match on the group name or category
	 * alone is not exact, 'gclfoo' also matches 'gclfoo2' */
	if (!check_channel_list(test, 1, "gclfoo.*", "%s,%s,%s", names[1], names[2], names[1])
		|| !check_channel_list(test, 1, "@.*gclbar.*", "%s,%s,%s", names[1], names[2], names[1])
		|| !check_channel_list(test, 1, "gclfoo.*@.*gclbar.*", "%s,%s,%s", names[1], names[2], names[1])
		|| !check_channel_list(test, 1, "^gclfoo$@^gclbar$", "%s", names[1])
		|| !check_channel_list(test, 1, "gclfoo.*@^gclbarbill$", "%s", names[2])
		|| !check_channel_list(test, 1, "nomatchxyz", "%s", "")
		|| !check_channel_list_all(test, 1, names)) {
		res = AST_TEST_FAIL;
	}

	/* An invalid regular expression is an error, not an empty result */
	snprintf(data, sizeof(data), "[[");
	if (group_match_channel_list_function_read(NULL, "GROUP_MATCH_CHANNEL_LIST", data, buf, sizeof(buf)) != -1) {
		ast_test_status_update(test, "GROUP_MATCH_CHANNEL_LIST with an invalid regex should fail\n");
		res = AST_TEST_FAIL;
	}

	/* GROUP_MATCH_LIST lists group@category, in the order the groups were created */
	snprintf(data, sizeof(data), "gclfoo.*");
	if (group_match_list_function_read(NULL, "GROUP_MATCH_LIST", data, buf, sizeof(buf))
		|| strcmp(buf, "gclfoo@gclbar,gclfoo@gclbarbill,gclfoo2@gclbar2")) {
		ast_test_status_update(test, "GROUP_MATCH_LIST(%s): unexpected result '%s'\n", data, buf);
		res = AST_TEST_FAIL;
	}

	/* GROUP_MATCH_LIST truncation: room for the first group@category and part of
	 * the second, which must not be written, and the caller is told. */
	if (group_match_list_function_read(chans[0], "GROUP_MATCH_LIST", data, buf, strlen("gclfoo@gclbar") + 6)
		|| strcmp(buf, "gclfoo@gclbar")) {
		ast_test_status_update(test, "GROUP_MATCH_LIST truncation: expected 'gclfoo@gclbar', got '%s'\n", buf);
		res = AST_TEST_FAIL;
	}
	var = pbx_builtin_getvar_helper(chans[0], "GROUP_MATCH_LIST_ERROR");
	if (ast_strlen_zero(var) || strcmp(var, "TRUNCATED")) {
		ast_test_status_update(test, "GROUP_MATCH_LIST_ERROR should be TRUNCATED, got '%s'\n", S_OR(var, ""));
		res = AST_TEST_FAIL;
	}
	snprintf(data, sizeof(data), "gclfoo.*");
	if (group_match_list_function_read(chans[0], "GROUP_MATCH_LIST", data, buf, sizeof(buf))
		|| pbx_builtin_getvar_helper(chans[0], "GROUP_MATCH_LIST_ERROR")) {
		ast_test_status_update(test, "GROUP_MATCH_LIST_ERROR should be cleared by a complete result\n");
		res = AST_TEST_FAIL;
	}

	/* Truncation: room for the first channel name only.  The partial name of
	 * the second channel must not be written, and the caller is told. */
	snprintf(data, sizeof(data), "gclfoo.*");
	if (group_match_channel_list_function_read(chans[0], "GROUP_MATCH_CHANNEL_LIST", data, buf, strlen(names[1]) + 1)
		|| strcmp(buf, names[1])) {
		ast_test_status_update(test, "GROUP_MATCH_CHANNEL_LIST truncation: expected '%s', got '%s'\n", names[1], buf);
		res = AST_TEST_FAIL;
	}
	var = pbx_builtin_getvar_helper(chans[0], "GROUP_MATCH_CHANNEL_LIST_ERROR");
	if (ast_strlen_zero(var) || strcmp(var, "TRUNCATED")) {
		ast_test_status_update(test, "GROUP_MATCH_CHANNEL_LIST_ERROR should be TRUNCATED, got '%s'\n", S_OR(var, ""));
		res = AST_TEST_FAIL;
	}

	/* A complete result clears the error again */
	if (group_match_channel_list_function_read(chans[0], "GROUP_MATCH_CHANNEL_LIST", data, buf, sizeof(buf))
		|| pbx_builtin_getvar_helper(chans[0], "GROUP_MATCH_CHANNEL_LIST_ERROR")) {
		ast_test_status_update(test, "GROUP_MATCH_CHANNEL_LIST_ERROR should be cleared by a complete result\n");
		res = AST_TEST_FAIL;
	}

	snprintf(data, sizeof(data), "gclfoo");
	if (group_channel_list_function_read(chans[0], "GROUP_CHANNEL_LIST", data, buf, strlen(names[1]) + 1)
		|| strcmp(buf, names[1])) {
		ast_test_status_update(test, "GROUP_CHANNEL_LIST truncation: expected '%s', got '%s'\n", names[1], buf);
		res = AST_TEST_FAIL;
	}
	var = pbx_builtin_getvar_helper(chans[0], "GROUP_CHANNEL_LIST_ERROR");
	if (ast_strlen_zero(var) || strcmp(var, "TRUNCATED")) {
		ast_test_status_update(test, "GROUP_CHANNEL_LIST_ERROR should be TRUNCATED, got '%s'\n", S_OR(var, ""));
		res = AST_TEST_FAIL;
	}

	/* Without a channel there is nowhere to set the error variable.  It must
	 * not be set as a global variable instead. */
	snprintf(data, sizeof(data), "gclfoo");
	group_channel_list_function_read(NULL, "GROUP_CHANNEL_LIST", data, buf, strlen(names[1]) + 1);
	snprintf(data, sizeof(data), "gclfoo.*");
	group_match_channel_list_function_read(NULL, "GROUP_MATCH_CHANNEL_LIST", data, buf, strlen(names[1]) + 1);
	if (pbx_builtin_getvar_helper(NULL, "GROUP_CHANNEL_LIST_ERROR")
		|| pbx_builtin_getvar_helper(NULL, "GROUP_MATCH_CHANNEL_LIST_ERROR")) {
		ast_test_status_update(test, "An error variable was set as a global variable when there was no channel\n");
		pbx_builtin_setvar_helper(NULL, "GROUP_CHANNEL_LIST_ERROR", NULL);
		pbx_builtin_setvar_helper(NULL, "GROUP_MATCH_CHANNEL_LIST_ERROR", NULL);
		res = AST_TEST_FAIL;
	}

cleanup:
	for (i = 0; i < ARRAY_LEN(chans); i++) {
		if (chans[i]) {
			ast_hangup(chans[i]);
		}
	}

	return res;
}

AST_TEST_DEFINE(test_group_channel_flags_function)
{
	struct ast_channel *chan;
	struct ast_group_info *gi;
	enum ast_test_result_state res = AST_TEST_PASS;
	unsigned int inherit = 0;
	char data[64];

	switch (cmd) {
	case TEST_INIT:
		info->name = "group_channel_flags_function";
		info->category = "/funcs/func_groupcount/";
		info->summary = "GROUP_CHANNEL_FLAGS() write";
		info->description =
			"Tests that GROUP_CHANNEL_FLAGS(INHERIT,...) sets and clears the inherit flag\n"
			"of the channel's group membership, including a group containing a comma, and\n"
			"rejects unknown flags, invalid values, groups the channel is not a member of,\n"
			"and a missing channel.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	if (!(chan = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestGroupInherit"))) {
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(chan);

	ast_app_group_set_channel(chan, "gifoo@gibar");
	ast_app_group_set_channel(chan, "gi,comma@gicomma");

#define GI_WRITE(arg, value) (snprintf(data, sizeof(data), "%s", arg), \
	group_channel_flags_function_write(chan, "GROUP_CHANNEL_FLAGS", data, value))

	if (GI_WRITE("INHERIT,gifoo@gibar", "bogus") != -1
		|| GI_WRITE("NOSUCHFLAG,gifoo@gibar", "yes") != -1
		|| GI_WRITE("INHERIT,ginosuch@gibar", "yes") != -1
		|| GI_WRITE("INHERIT,@gibar", "yes") != -1
		|| GI_WRITE("INHERIT", "yes") != -1
		|| GI_WRITE("INHERIT,gi@gicomma", "yes") != -1
		|| group_channel_flags_function_write(NULL, "GROUP_CHANNEL_FLAGS", data, "yes") != -1) {
		ast_test_status_update(test, "An invalid GROUP_CHANNEL_FLAGS() write did not fail\n");
		res = AST_TEST_FAIL;
		goto cleanup;
	}

	if (GI_WRITE("inherit,GIFOO@gibar", "TRUE") || GI_WRITE("INHERIT,gi,comma@gicomma", "yes")) {
		ast_test_status_update(test, "Setting GROUP_CHANNEL_FLAGS(INHERIT,...) failed\n");
		res = AST_TEST_FAIL;
		goto cleanup;
	}

	ast_app_group_list_rdlock();
	for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
		if (gi->chan == chan && (!strcmp(gi->group, "gifoo") || !strcmp(gi->group, "gi,comma"))) {
			inherit += gi->inherit;
		}
	}
	ast_app_group_list_unlock();
	if (inherit != 2 * AST_GROUP_INHERIT_MASQUERADE) {
		ast_test_status_update(test, "Expected the inherit flag on both memberships, got %u\n", inherit);
		res = AST_TEST_FAIL;
		goto cleanup;
	}

	if (GI_WRITE("INHERIT,gifoo@gibar", "no")) {
		ast_test_status_update(test, "Clearing GROUP_CHANNEL_FLAGS(INHERIT,gifoo@gibar) failed\n");
		res = AST_TEST_FAIL;
		goto cleanup;
	}
	ast_app_group_list_rdlock();
	for (gi = ast_app_group_list_head(); gi; gi = AST_LIST_NEXT(gi, group_list)) {
		if (gi->chan == chan && !strcmp(gi->group, "gifoo")) {
			inherit = gi->inherit;
		}
	}
	ast_app_group_list_unlock();
	if (inherit) {
		ast_test_status_update(test, "Expected the flags to be cleared, got %u\n", inherit);
		res = AST_TEST_FAIL;
	}

#undef GI_WRITE

cleanup:
	ast_hangup(chan);

	return res;
}

AST_TEST_DEFINE(test_group_count_consistency)
{
	/* chans[0] is in the same group under two categories, chans[1] is in one of them.
	 * That is 2 channels and 3 group assignments. */
	struct ast_channel *chans[2] = { NULL, };
	enum ast_test_result_state res = AST_TEST_PASS;
	static const struct {
		const char *count_arg;
		const char *match_arg;
		int expected;
	} checks[] = {
		/* Every category: the channel that is in both is counted for each of them */
		{ "gcc", "^gcc$", 3 },
		{ "gcc@one", "^gcc$@^one$", 2 },
		{ "gcc@two", "^gcc$@^two$", 1 },
		{ "gcc@nosuchcategory", "^gcc$@^nosuchcategory$", 0 },
		{ "nosuchgroup", "^nosuchgroup$", 0 },
	};
	size_t i;

	switch (cmd) {
	case TEST_INIT:
		info->name = "group_count_consistency";
		info->category = "/funcs/func_groupcount/";
		info->summary = "GROUP_COUNT and GROUP_MATCH_COUNT agree";
		info->description =
			"Group membership is counted per group@category assignment, not per\n"
			"channel, so a channel that is in the same group under two categories\n"
			"is counted for each of them.  GROUP_COUNT and GROUP_MATCH_COUNT must\n"
			"return the same value for equivalent patterns.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	for (i = 0; i < ARRAY_LEN(chans); i++) {
		chans[i] = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
			NULL, NULL, NULL, NULL, 0, "TestGroupCount%d", (int) i);
		if (!chans[i]) {
			res = AST_TEST_FAIL;
			goto cleanup;
		}
		ast_channel_unlock(chans[i]);
	}

	ast_app_group_set_channel(chans[0], "gcc@one");
	ast_app_group_set_channel(chans[0], "gcc@two");
	ast_app_group_set_channel(chans[1], "gcc@one");

	for (i = 0; i < ARRAY_LEN(checks); i++) {
		char count_data[64];
		char match_data[64];
		char count_buf[32] = "";
		char match_buf[32] = "";
		int count_res;
		int match_res;

		snprintf(count_data, sizeof(count_data), "%s", checks[i].count_arg);
		snprintf(match_data, sizeof(match_data), "%s", checks[i].match_arg);

		count_res = group_count_function_read(chans[0], "GROUP_COUNT", count_data, count_buf, sizeof(count_buf));
		match_res = group_match_count_function_read(chans[0], "GROUP_MATCH_COUNT", match_data, match_buf, sizeof(match_buf));

		if (count_res || match_res) {
			ast_test_status_update(test, "GROUP_COUNT(%s) returned %d and GROUP_MATCH_COUNT(%s) returned %d\n",
				checks[i].count_arg, count_res, checks[i].match_arg, match_res);
			res = AST_TEST_FAIL;
			continue;
		}

		if (strcmp(count_buf, match_buf)) {
			ast_test_status_update(test, "GROUP_COUNT(%s) is %s but GROUP_MATCH_COUNT(%s) is %s\n",
				checks[i].count_arg, count_buf, checks[i].match_arg, match_buf);
			res = AST_TEST_FAIL;
		}
		if (atoi(count_buf) != checks[i].expected) {
			ast_test_status_update(test, "GROUP_COUNT(%s): expected %d, got %s\n",
				checks[i].count_arg, checks[i].expected, count_buf);
			res = AST_TEST_FAIL;
		}
	}

cleanup:
	for (i = 0; i < ARRAY_LEN(chans); i++) {
		if (chans[i]) {
			ast_hangup(chans[i]);
		}
	}

	return res;
}

static struct ast_str *test_hook_response;

static int test_hook_helper(int category, const char *event, char *body)
{
	if (category == EVENT_FLAG_HOOKRESPONSE) {
		ast_str_append(&test_hook_response, 0, "%s", body);
	}

	return 0;
}

static struct manager_custom_hook test_hook = {
	.file = __FILE__,
	.helper = &test_hook_helper,
};

AST_TEST_DEFINE(test_groups_show_channels_no_category)
{
	struct ast_channel *chan;
	enum ast_test_result_state res = AST_TEST_PASS;
	static const struct {
		const char *filter;
		const char *list_items;
	} checks[] = {
		{ "", "ListItems: 2\r\n" },
		{ "Category: gscat\r\n", "ListItems: 1\r\n" },
		{ "Category: GSCAT\r\n", "ListItems: 1\r\n" },
		{ "Category: /^gs/\r\n", "ListItems: 1\r\n" },
		{ "Category: /^$/\r\n", "ListItems: 1\r\n" },
	};
	size_t i;
	char action[128];

	switch (cmd) {
	case TEST_INIT:
		info->name = "groups_show_channels_no_category";
		info->category = "/funcs/func_groupcount/";
		info->summary = "GroupsShowChannels with a group that has no category";
		info->description =
			"Tests that the GroupsShowChannels AMI action lists a channel in a group\n"
			"without a category with an empty category, and that filtering by an\n"
			"exact (case insensitive) or a regex category skips or matches it.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	if (!(test_hook_response = ast_str_create(256))) {
		return AST_TEST_FAIL;
	}

	if (!(chan = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestGroupsShowChannels"))) {
		ast_free(test_hook_response);
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(chan);

	ast_app_group_set_channel(chan, "gsnocat");
	ast_app_group_set_channel(chan, "gsnocat@gscat");

	for (i = 0; i < ARRAY_LEN(checks); i++) {
		ast_str_reset(test_hook_response);
		snprintf(action, sizeof(action), "Action: GroupsShowChannels\r\nGroup: gsnocat\r\n%s", checks[i].filter);

		if (ast_hook_send_action(&test_hook, action)) {
			ast_test_status_update(test, "GroupsShowChannels with filter '%s' failed\n", checks[i].filter);
			res = AST_TEST_FAIL;
			continue;
		}

		if (!strstr(ast_str_buffer(test_hook_response), checks[i].list_items)
			|| strstr(ast_str_buffer(test_hook_response), "(null)")) {
			ast_test_status_update(test, "GroupsShowChannels with filter '%s': expected %s got:\n%s\n",
				checks[i].filter, checks[i].list_items, ast_str_buffer(test_hook_response));
			res = AST_TEST_FAIL;
		}
	}

	ast_hangup(chan);
	ast_free(test_hook_response);
	test_hook_response = NULL;

	return res;
}

AST_TEST_DEFINE(test_group_var_function)
{
	struct ast_channel *chan;
	enum ast_test_result_state res = AST_TEST_PASS;
	char data[128];
	char buf[64];

	switch (cmd) {
	case TEST_INIT:
		info->name = "group_var_function";
		info->category = "/funcs/func_groupcount/";
		info->summary = "GROUP_VAR() and the AMI actions that take or show what the dialplan set";
		info->description =
			"Tests that GROUP_VAR() takes the variable name after the last comma, so a\n"
			"group may contain commas, that it rejects a missing variable name and a group\n"
			"that does not exist, that the GroupSet AMI action refuses a group it cannot\n"
			"set as given, and that the AMI actions escape group variables and values.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	if (!(test_hook_response = ast_str_create(256))) {
		return AST_TEST_FAIL;
	}

	if (!(chan = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestGroupVar"))) {
		ast_free(test_hook_response);
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(chan);

	ast_app_group_set_channel(chan, "gv,comma@gvcat");

#define GV_DATA(arg) (snprintf(data, sizeof(data), "%s", arg), data)

	if (group_var_function_write(chan, "GROUP_VAR", GV_DATA("gv,comma@gvcat,gvname"), "a\r\nInjected: 1")
		|| group_var_function_read(chan, "GROUP_VAR", GV_DATA("gv,comma@gvcat,GVNAME"), buf, sizeof(buf))
		|| strcmp(buf, "a\r\nInjected: 1")) {
		ast_test_status_update(test, "Setting and getting a variable of a group with a comma failed, got '%s'\n", buf);
		res = AST_TEST_FAIL;
	}

	if (group_var_function_write(chan, "GROUP_VAR", GV_DATA("gvnocomma"), "x") != -1
		|| group_var_function_write(chan, "GROUP_VAR", GV_DATA("gv,comma@gvcat,"), "x") != -1
		|| group_var_function_write(chan, "GROUP_VAR", GV_DATA(",gvname"), "x") != -1
		|| group_var_function_write(chan, "GROUP_VAR", GV_DATA("gvnosuchgroup,gvname"), "x") != -1
		|| group_var_function_write(chan, "GROUP_VAR", NULL, "x") != -1
		|| group_var_function_read(chan, "GROUP_VAR", GV_DATA("gvnocomma"), buf, sizeof(buf)) != -1) {
		ast_test_status_update(test, "An invalid GROUP_VAR() did not fail\n");
		res = AST_TEST_FAIL;
	}

#undef GV_DATA

	/* The value must not be able to add a header to the AMI responses */
	ast_str_reset(test_hook_response);
	if (ast_hook_send_action(&test_hook, "Action: GroupsShowVariables\r\n")
		|| !strstr(ast_str_buffer(test_hook_response), "Group: gv,comma\r\nCategory: gvcat\r\n")
		|| !strstr(ast_str_buffer(test_hook_response), "Variable(gvname): a\\r\\nInjected: 1\r\n")
		|| strstr(ast_str_buffer(test_hook_response), "\r\nInjected: 1")) {
		ast_test_status_update(test, "GroupsShowVariables did not escape the value:\n%s\n", ast_str_buffer(test_hook_response));
		res = AST_TEST_FAIL;
	}

	ast_str_reset(test_hook_response);
	if (ast_hook_send_action(&test_hook, "Action: GroupVarGet\r\nGroup: gv,comma\r\nCategory: gvcat\r\nVariable: gvname\r\n")
		|| !strstr(ast_str_buffer(test_hook_response), "Value: a\\r\\nInjected: 1\r\n")
		|| strstr(ast_str_buffer(test_hook_response), "\r\nInjected: 1")) {
		ast_test_status_update(test, "GroupVarGet did not escape the value:\n%s\n", ast_str_buffer(test_hook_response));
		res = AST_TEST_FAIL;
	}

	/* GroupSet joins the group and category with an '@', which the group may not hold */
	ast_str_reset(test_hook_response);
	if (ast_hook_send_action(&test_hook, "Action: GroupSet\r\nChannel: TestGroupVar\r\nGroup: gvset@gvoops\r\nCategory: gvcat\r\n")
		|| !strstr(ast_str_buffer(test_hook_response), "Response: Error")
		|| ast_app_group_get_count("gv,comma", "gvcat") != 1) {
		ast_test_status_update(test, "GroupSet with an '@' in the group was not refused:\n%s\n", ast_str_buffer(test_hook_response));
		res = AST_TEST_FAIL;
	}

	ast_str_reset(test_hook_response);
	if (ast_hook_send_action(&test_hook, "Action: GroupSet\r\nChannel: TestGroupVar\r\nGroup: gvset\r\nCategory: gvcat\r\n")
		|| !strstr(ast_str_buffer(test_hook_response), "Response: Success")
		|| ast_app_group_get_count("gvset", "gvcat") != 1
		|| ast_app_group_get_count("gv,comma", "gvcat") != 0) {
		ast_test_status_update(test, "GroupSet failed:\n%s\n", ast_str_buffer(test_hook_response));
		res = AST_TEST_FAIL;
	}

	ast_hangup(chan);
	ast_free(test_hook_response);
	test_hook_response = NULL;

	return res;
}

AST_TEST_DEFINE(test_group_functions)
{
	struct ast_channel *chan;
	enum ast_test_result_state res = AST_TEST_PASS;
	char long_group[AST_MAX_GROUP_LEN + 1];
	char long_arg[AST_MAX_GROUP_LEN + 16];
	char data[128];
	char buf[128];

	switch (cmd) {
	case TEST_INIT:
		info->name = "group_functions";
		info->category = "/funcs/func_groupcount/";
		info->summary = "GROUP(), GROUP_LIST(), GROUP_COUNT(), GROUP_MATCH_COUNT() and DumpGroups()";
		info->description =
			"Tests setting, getting and unsetting a channel's group with GROUP(), with\n"
			"and without a category, that GROUP_LIST() lists them, that GROUP_COUNT()\n"
			"finds the channel's own group when none is given, that the functions\n"
			"that need a channel fail without one, that a group, category or regular\n"
			"expression that is too long or invalid is refused by every function, and\n"
			"that DumpGroups() runs with and without a verbose level.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	if (!(chan = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestGroupFunctions"))) {
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(chan);

#define GF_DATA(arg) (snprintf(data, sizeof(data), "%s", arg), data)
#define GF_READ(func, arg) (buf[0] = '\0', func(chan, #func, GF_DATA(arg), buf, sizeof(buf)))

	/* Nothing set yet */
	if (GF_READ(group_function_read, "") != -1
		|| GF_READ(group_list_function_read, "") || strcmp(buf, "")
		|| GF_READ(group_count_function_read, "") || strcmp(buf, "0")) {
		ast_test_status_update(test, "Wrong results for a channel without a group, last was '%s'\n", buf);
		res = AST_TEST_FAIL;
	}

	if (group_function_write(chan, "GROUP", GF_DATA(""), "gfdefault")
		|| group_function_write(chan, "GROUP", GF_DATA("gfcat"), "gfone")) {
		ast_test_status_update(test, "Setting GROUP() failed\n");
		res = AST_TEST_FAIL;
	}

	if (GF_READ(group_function_read, "") || strcmp(buf, "gfdefault")) {
		ast_test_status_update(test, "GROUP() expected 'gfdefault', got '%s'\n", buf);
		res = AST_TEST_FAIL;
	}
	if (GF_READ(group_function_read, "GFCAT") || strcmp(buf, "gfone")) {
		ast_test_status_update(test, "GROUP(GFCAT) expected 'gfone', got '%s'\n", buf);
		res = AST_TEST_FAIL;
	}
	if (GF_READ(group_function_read, "gfnosuchcat") != -1) {
		ast_test_status_update(test, "GROUP(gfnosuchcat) should fail, got '%s'\n", buf);
		res = AST_TEST_FAIL;
	}
	if (GF_READ(group_list_function_read, "") || strcmp(buf, "gfdefault gfone@gfcat")) {
		ast_test_status_update(test, "GROUP_LIST() expected 'gfdefault gfone@gfcat', got '%s'\n", buf);
		res = AST_TEST_FAIL;
	}

	/* Without a group GROUP_COUNT() counts the group the channel is in, in the
	 * category if one is given */
	if (GF_READ(group_count_function_read, "") || strcmp(buf, "1")
		|| GF_READ(group_count_function_read, "@gfcat") || strcmp(buf, "1")
		|| GF_READ(group_count_function_read, "gfone@gfcat") || strcmp(buf, "1")
		|| GF_READ(group_count_function_read, "gfone@gfnosuchcat") || strcmp(buf, "0")
		|| GF_READ(group_count_function_read, "gfnosuchgroup") || strcmp(buf, "0")) {
		ast_test_status_update(test, "Wrong GROUP_COUNT(), last was '%s'\n", buf);
		res = AST_TEST_FAIL;
	}

	if (GF_READ(group_match_count_function_read, "") != -1
		|| GF_READ(group_match_count_function_read, "^gfone$@^gfcat$") || strcmp(buf, "1")) {
		ast_test_status_update(test, "Wrong GROUP_MATCH_COUNT(), last was '%s'\n", buf);
		res = AST_TEST_FAIL;
	}

	/* A group that does not fit is not set, the channel keeps the one it had.
	 * GROUP() itself has always returned success. */
	memset(long_group, 'x', sizeof(long_group) - 1);
	long_group[sizeof(long_group) - 1] = '\0';
	if (group_function_write(chan, "GROUP", GF_DATA("gfcat"), long_group)
		|| GF_READ(group_function_read, "gfcat") || strcmp(buf, "gfone")) {
		ast_test_status_update(test, "A group that is too long replaced the group, got '%s'\n", buf);
		res = AST_TEST_FAIL;
	}

	/* A group without a category is listed without an '@' */
	if (GF_READ(group_match_list_function_read, "^gfdefault$") || strcmp(buf, "gfdefault")) {
		ast_test_status_update(test, "GROUP_MATCH_LIST(^gfdefault$) expected 'gfdefault', got '%s'\n", buf);
		res = AST_TEST_FAIL;
	}

	/* A group, a category or a regular expression that does not fit is an error,
	 * it is not truncated into something else */
	snprintf(long_arg, sizeof(long_arg), "%s,gfvar", long_group);
	if (GF_READ(group_match_list_function_read, long_group) != -1
		|| GF_READ(group_channel_list_function_read, long_group) != -1
		|| GF_READ(group_match_channel_list_function_read, long_group) != -1
		|| GF_READ(group_var_function_read, long_arg) != -1
		|| group_var_function_write(chan, "GROUP_VAR", GF_DATA(long_arg), "x") != -1) {
		ast_test_status_update(test, "An argument that is too long was not refused\n");
		res = AST_TEST_FAIL;
	}

	/* An invalid category regular expression is an error too, and must not leak
	 * the group one that did compile */
	if (GF_READ(group_match_list_function_read, "gfdefault@[[") != -1
		|| GF_READ(group_match_channel_list_function_read, "gfdefault@[[") != -1
		|| GF_READ(group_match_list_function_read, "[[") != -1) {
		ast_test_status_update(test, "An invalid regular expression was not refused\n");
		res = AST_TEST_FAIL;
	}

	/* An empty group unsets the group in that category only */
	if (group_function_write(chan, "GROUP", GF_DATA("gfcat"), "")
		|| GF_READ(group_function_read, "gfcat") != -1
		|| GF_READ(group_function_read, "") || strcmp(buf, "gfdefault")) {
		ast_test_status_update(test, "Unsetting GROUP(gfcat) failed, got '%s'\n", buf);
		res = AST_TEST_FAIL;
	}

	/* These need a channel */
	if (group_function_read(NULL, "GROUP", GF_DATA(""), buf, sizeof(buf)) != -1
		|| group_function_write(NULL, "GROUP", GF_DATA(""), "gfdefault") != -1
		|| group_function_write(chan, "GROUP", GF_DATA(""), NULL) != -1
		|| group_list_function_read(NULL, "GROUP_LIST", GF_DATA(""), buf, sizeof(buf)) != -1
		|| group_count_function_read(NULL, "GROUP_COUNT", GF_DATA(""), buf, sizeof(buf)) != -1) {
		ast_test_status_update(test, "A function that needs a channel did not fail without one\n");
		res = AST_TEST_FAIL;
	}

	/* The output goes to the console, so only check that it runs.  Nothing
	 * is at verbose level 100, so that takes the early return. */
	ast_app_group_set_var(chan, "gfdefault", "", "gfvar", "gfvalue");
	if (dumpgroups_exec(chan, "") || dumpgroups_exec(chan, NULL) || dumpgroups_exec(chan, "100")) {
		ast_test_status_update(test, "DumpGroups() failed\n");
		res = AST_TEST_FAIL;
	}

#undef GF_READ
#undef GF_DATA

	ast_hangup(chan);

	return res;
}

/*!
 * \internal
 * \brief Run an AMI action and check its response for a string
 *
 * \retval 1 The response contains the string
 */
static int ami_response_has(struct ast_test *test, const char *action, const char *expected)
{
	ast_str_reset(test_hook_response);

	if (ast_hook_send_action(&test_hook, action)) {
		ast_test_status_update(test, "AMI action failed to run:\n%s\n", action);
		return 0;
	}

	if (!strstr(ast_str_buffer(test_hook_response), expected)) {
		ast_test_status_update(test, "AMI action:\n%s\nexpected '%s' in the response:\n%s\n",
			action, expected, ast_str_buffer(test_hook_response));
		return 0;
	}

	return 1;
}

AST_TEST_DEFINE(test_group_ami_actions)
{
	struct ast_channel *chan;
	enum ast_test_result_state res = AST_TEST_PASS;
	char long_name[300];
	char action[512];
	char expected[512];
	char *value;

	switch (cmd) {
	case TEST_INIT:
		info->name = "group_ami_actions";
		info->category = "/funcs/func_groupcount/";
		info->summary = "The group AMI actions";
		info->description =
			"Tests the GroupsShow, GroupsShowChannels, GroupsShowVariables, GroupVarSet,\n"
			"GroupVarGet, GroupSet and GroupRemove AMI actions: their results, their exact\n"
			"and /regex/ filters, the errors for missing or invalid headers, and that a\n"
			"long ActionID is returned complete.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	if (!(test_hook_response = ast_str_create(256))) {
		return AST_TEST_FAIL;
	}

	if (!(chan = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
		NULL, NULL, NULL, NULL, 0, "TestGroupAmi"))) {
		ast_free(test_hook_response);
		return AST_TEST_FAIL;
	}
	ast_channel_unlock(chan);

	ast_app_group_set_channel(chan, "gaone@gacat");
	ast_app_group_set_channel(chan, "ganocat");

	/* GroupsShow and its filters */
	if (!ami_response_has(test, "Action: GroupsShow\r\nGroup: /^ga/\r\n",
			"Event: GroupsShow\r\nGroup: gaone\r\nCategory: gacat\r\n\r\n")
		|| !ami_response_has(test, "Action: GroupsShow\r\nGroup: /^ga/\r\n", "ListItems: 2\r\n")
		|| !ami_response_has(test, "Action: GroupsShow\r\nGroup: /^ga/\r\n", "Event: GroupsShowComplete\r\n")
		|| !ami_response_has(test, "Action: GroupsShow\r\nGroup: GAONE\r\n", "ListItems: 1\r\n")
		|| !ami_response_has(test, "Action: GroupsShow\r\nGroup: /^ga/\r\nCategory: /^$/\r\n", "ListItems: 1\r\n")
		|| !ami_response_has(test, "Action: GroupsShow\r\nGroup: /^ga/\r\nCategory: gacat\r\n", "ListItems: 1\r\n")
		|| !ami_response_has(test, "Action: GroupsShow\r\nGroup: ganosuchgroup\r\n", "ListItems: 0\r\n")
		|| !ami_response_has(test, "Action: GroupsShow\r\nGroup: gaone\r\nActionID: gaid\r\n",
			"Event: GroupsShow\r\nGroup: gaone\r\nCategory: gacat\r\nActionID: gaid\r\n\r\n")) {
		res = AST_TEST_FAIL;
	}

	/* A filter that starts with a / has to be a valid /regex/ */
	if (!ami_response_has(test, "Action: GroupsShow\r\nGroup: /ga\r\n", "Response: Error")
		|| !ami_response_has(test, "Action: GroupsShow\r\nGroup: /[[/\r\n", "Response: Error")
		|| !ami_response_has(test, "Action: GroupsShow\r\nCategory: /[[/\r\n", "Response: Error")
		|| !ami_response_has(test, "Action: GroupsShowChannels\r\nGroup: /ga\r\n", "Response: Error")
		|| !ami_response_has(test, "Action: GroupsShowChannels\r\nCategory: /[[/\r\n", "Response: Error")) {
		res = AST_TEST_FAIL;
	}

	/* An ActionID is returned complete, however long it is, and does not run into
	 * the next event */
	memset(long_name, 'a', sizeof(long_name) - 1);
	long_name[sizeof(long_name) - 1] = '\0';
	snprintf(action, sizeof(action), "Action: GroupsShowChannels\r\nGroup: gaone\r\nActionID: %s\r\n", long_name);
	snprintf(expected, sizeof(expected), "Channel: TestGroupAmi\r\nActionID: %s\r\n\r\nEvent: GroupsShowChannelsComplete\r\n", long_name);
	if (!ami_response_has(test, action, expected)) {
		res = AST_TEST_FAIL;
	}
	snprintf(action, sizeof(action), "Action: GroupsShow\r\nGroup: gaone\r\nActionID: %s\r\n", long_name);
	snprintf(expected, sizeof(expected), "Category: gacat\r\nActionID: %s\r\n\r\nEvent: GroupsShowComplete\r\n", long_name);
	if (!ami_response_has(test, action, expected)) {
		res = AST_TEST_FAIL;
	}

	/* GroupVarSet */
	if (!ami_response_has(test, "Action: GroupVarSet\r\nGroup: gaone\r\nCategory: gacat\r\nVariable: gavar\r\nValue: gaval\r\n", "Response: Success")
		|| !ami_response_has(test, "Action: GroupVarSet\r\nGroup: ganocat\r\nVariable: gaempty\r\n", "Response: Success")
		|| !ami_response_has(test, "Action: GroupVarSet\r\nVariable: gavar\r\nValue: gaval\r\n", "No group specified")
		|| !ami_response_has(test, "Action: GroupVarSet\r\nGroup: gaone\r\nCategory: gacat\r\n", "No variable specified")
		|| !ami_response_has(test, "Action: GroupVarSet\r\nGroup: gaone\r\nVariable: gavar\r\nValue: gaval\r\n", "group doesn't exist")) {
		res = AST_TEST_FAIL;
	}
	value = ast_app_group_get_var("gaone", "gacat", "gavar");
	if (!value || strcmp(value, "gaval")) {
		ast_test_status_update(test, "GroupVarSet did not set the variable, got '%s'\n", S_OR(value, "(none)"));
		res = AST_TEST_FAIL;
	}
	ast_free(value);
	value = ast_app_group_get_var("ganocat", NULL, "gaempty");
	if (!value || strcmp(value, "")) {
		ast_test_status_update(test, "GroupVarSet without a value did not set an empty variable\n");
		res = AST_TEST_FAIL;
	}
	ast_free(value);

	/* GroupVarGet */
	if (!ami_response_has(test, "Action: GroupVarGet\r\nGroup: gaone\r\nCategory: gacat\r\nVariable: GAVAR\r\nActionID: gaid\r\n",
			"Event: GroupVarGetResponse\r\nGroup: gaone\r\nCategory: gacat\r\nVariable: GAVAR\r\nValue: gaval\r\nActionID: gaid\r\n\r\n")
		|| !ami_response_has(test, "Action: GroupVarGet\r\nGroup: ganocat\r\nVariable: gaempty\r\n",
			"Event: GroupVarGetResponse\r\nGroup: ganocat\r\nCategory: \r\nVariable: gaempty\r\nValue: \r\n\r\n")
		|| !ami_response_has(test, "Action: GroupVarGet\r\nVariable: gavar\r\n", "No group specified")
		|| !ami_response_has(test, "Action: GroupVarGet\r\nGroup: gaone\r\nCategory: gacat\r\n", "No variable specified")
		|| !ami_response_has(test, "Action: GroupVarGet\r\nGroup: gaone\r\nCategory: gacat\r\nVariable: ganosuchvar\r\n", "Group variable not found")
		|| !ami_response_has(test, "Action: GroupVarGet\r\nGroup: gaone\r\nVariable: gavar\r\n", "Group variable not found")) {
		res = AST_TEST_FAIL;
	}

	/* GroupsShowVariables */
	if (!ami_response_has(test, "Action: GroupsShowVariables\r\nActionID: gaid\r\n",
			"Event: GroupsShowVariables\r\nGroup: gaone\r\nCategory: gacat\r\nActionID: gaid\r\nVariable(gavar): gaval\r\n\r\n")
		|| !ami_response_has(test, "Action: GroupsShowVariables\r\n",
			"Event: GroupsShowVariables\r\nGroup: ganocat\r\nCategory: \r\nVariable(gaempty): \r\n\r\n")
		|| !ami_response_has(test, "Action: GroupsShowVariables\r\n", "Event: GroupsShowVariablesComplete\r\n")) {
		res = AST_TEST_FAIL;
	}

	/* GroupSet */
	snprintf(action, sizeof(action), "Action: GroupSet\r\nChannel: TestGroupAmi\r\nGroup: %s\r\n", long_name);
	if (!ami_response_has(test, "Action: GroupSet\r\nGroup: gatwo\r\n", "Channel not specified")
		|| !ami_response_has(test, "Action: GroupSet\r\nChannel: TestGroupAmiNoSuchChannel\r\nGroup: gatwo\r\n", "Channel not found")
		|| !ami_response_has(test, action, "too long")
		|| ast_app_group_get_count("ganocat", "") != 1
		|| !ami_response_has(test, "Action: GroupSet\r\nChannel: TestGroupAmi\r\nCategory: gacat2\r\nGroup: gatwo\r\n", "Response: Success")
		|| ast_app_group_get_count("gatwo", "gacat2") != 1
		|| !ami_response_has(test, "Action: GroupSet\r\nChannel: TestGroupAmi\r\nCategory: gacat2\r\n", "Response: Success")
		|| ast_app_group_get_count("gatwo", "gacat2") != 0) {
		ast_test_status_update(test, "GroupSet did not set or unset the group as expected\n");
		res = AST_TEST_FAIL;
	}

	/* GroupRemove */
	if (!ami_response_has(test, "Action: GroupRemove\r\nCategory: gacat\r\n", "No group specified")
		|| !ami_response_has(test, "Action: GroupRemove\r\nGroup: ganosuchgroup\r\n", "Group not found")
		|| !ami_response_has(test, "Action: GroupRemove\r\nGroup: gaone\r\n", "Group not found")
		|| ast_app_group_get_count("gaone", "gacat") != 1
		|| !ami_response_has(test, "Action: GroupRemove\r\nGroup: gaone\r\nCategory: gacat\r\n", "Response: Success")
		|| ast_app_group_get_count("gaone", "gacat") != 0
		|| ast_app_group_get_count("ganocat", "") != 1) {
		ast_test_status_update(test, "GroupRemove did not remove the group as expected\n");
		res = AST_TEST_FAIL;
	}

	ast_hangup(chan);
	ast_free(test_hook_response);
	test_hook_response = NULL;

	return res;
}

/*!
 * \internal
 * \brief Run a CLI command and check its output for a string
 *
 * \param test      the test
 * \param command   the CLI command
 * \param expected  a string that has to be in the output
 * \param unwanted  a string that may not be in the output, or NULL
 *
 * \retval 1 The output was as expected
 */
static int cli_output_has(struct ast_test *test, const char *command, const char *expected, const char *unwanted)
{
	char output[4096];
	size_t len = 0;
	ssize_t bytes;
	int fds[2];

	if (pipe(fds)) {
		ast_test_status_update(test, "Unable to create a pipe for the output of '%s'\n", command);
		return 0;
	}

	/* The commands used are filtered to the groups of the test, so their output
	 * is far smaller than what a pipe holds */
	ast_cli_command(fds[1], command);
	close(fds[1]);

	while (len < sizeof(output) - 1
		&& (bytes = read(fds[0], output + len, sizeof(output) - 1 - len)) > 0) {
		len += bytes;
	}
	output[len] = '\0';
	close(fds[0]);

	if (!strstr(output, expected) || (unwanted && strstr(output, unwanted))) {
		ast_test_status_update(test, "CLI '%s': expected '%s'%s%s%s, got:\n%s\n", command, expected,
			unwanted ? " and not '" : "", S_OR(unwanted, ""), unwanted ? "'" : "", output);
		return 0;
	}

	return 1;
}

AST_TEST_DEFINE(test_group_cli)
{
	struct ast_channel *chans[2] = { NULL, };
	enum ast_test_result_state res = AST_TEST_PASS;
	size_t i;

	switch (cmd) {
	case TEST_INIT:
		info->name = "group_cli";
		info->category = "/funcs/func_groupcount/";
		info->summary = "The 'group show channels' and 'group show variables' CLI commands";
		info->description =
			"Tests that both commands filter by a regular expression pattern, that\n"
			"'like' matches a part of a group name in any case, that 'group show\n"
			"variables name like' lists only the matching variables and the groups that\n"
			"have one, and that invalid arguments show the usage.";
		return AST_TEST_NOT_RUN;
	case TEST_EXECUTE:
		break;
	}

	for (i = 0; i < ARRAY_LEN(chans); i++) {
		chans[i] = ast_channel_alloc(0, AST_STATE_DOWN, NULL, NULL, NULL,
			NULL, NULL, NULL, NULL, 0, "TestGroupCli%d", (int) i);
		if (!chans[i]) {
			res = AST_TEST_FAIL;
			goto cleanup;
		}
		ast_channel_unlock(chans[i]);
	}

	ast_app_group_set_channel(chans[0], "gclixray@gclicat");
	ast_app_group_set_channel(chans[1], "gcliyankee");
	ast_app_group_set_var(NULL, "gclixray", "gclicat", "gclialpha", "1");
	ast_app_group_set_var(NULL, "gclixray", "gclicat", "gclibravo", "2");
	ast_app_group_set_var(NULL, "gcliyankee", "", "gclibravo", "3");

	if (!cli_output_has(test, "group show channels ^gclixray$", "TestGroupCli0", "TestGroupCli1")
		|| !cli_output_has(test, "group show channels ^gclixray$", "1 active channel\n", NULL)
		|| !cli_output_has(test, "group show channels ^gcli", "2 active channels\n", NULL)
		|| !cli_output_has(test, "group show channels like CLIYANK", "TestGroupCli1", "TestGroupCli0")
		|| !cli_output_has(test, "group show channels like gclinosuchgroup", "0 active channels\n", NULL)
		|| !cli_output_has(test, "group show channels [[", "Usage: group show channels", NULL)
		|| !cli_output_has(test, "group show channels like gcli extra", "Usage: group show channels", NULL)
		|| !cli_output_has(test, "group show channels name like gcli", "Usage: group show channels", NULL)) {
		res = AST_TEST_FAIL;
	}

	if (!cli_output_has(test, "group show variables ^gclixray$", "gclialpha=1\n", "gcliyankee")
		|| !cli_output_has(test, "group show variables ^gclixray$", "1 active group\n", NULL)
		|| !cli_output_has(test, "group show variables ^gcli", "2 active groups\n", NULL)
		|| !cli_output_has(test, "group show variables group like CLIYANK", "gclibravo=3\n", "gclixray")
		|| !cli_output_has(test, "group show variables group like gclinosuchgroup", "0 active groups\n", NULL)
		|| !cli_output_has(test, "group show variables name like CLIALPHA", "gclialpha=1\n", "gclibravo")
		|| !cli_output_has(test, "group show variables name like CLIALPHA", "1 active group\n", "gcliyankee")
		|| !cli_output_has(test, "group show variables name like gclibravo", "gclibravo=3\n", "gclialpha")
		|| !cli_output_has(test, "group show variables name like gclinosuchvar", "0 active groups\n", "gclixray")
		|| !cli_output_has(test, "group show variables [[", "Usage: group show variables", NULL)
		|| !cli_output_has(test, "group show variables like gcli", "Usage: group show variables", NULL)
		|| !cli_output_has(test, "group show variables channel like gcli", "Usage: group show variables", NULL)
		|| !cli_output_has(test, "group show variables group like gcli extra", "Usage: group show variables", NULL)) {
		res = AST_TEST_FAIL;
	}

cleanup:
	for (i = 0; i < ARRAY_LEN(chans); i++) {
		if (chans[i]) {
			ast_hangup(chans[i]);
		}
	}

	return res;
}

#endif /* TEST_FRAMEWORK */

static int unload_module(void)
{
	int res = 0;

	res |= ast_custom_function_unregister(&group_count_function);
	res |= ast_custom_function_unregister(&group_match_count_function);
	res |= ast_custom_function_unregister(&group_match_list_function);
	res |= ast_custom_function_unregister(&group_match_channel_list_function);
	res |= ast_custom_function_unregister(&group_list_function);
	res |= ast_custom_function_unregister(&group_channel_list_function);
	res |= ast_custom_function_unregister(&group_var_function);
	res |= ast_custom_function_unregister(&group_channel_flags_function);
	res |= ast_custom_function_unregister(&group_function);

	AST_TEST_UNREGISTER(test_group_cli);
	AST_TEST_UNREGISTER(test_group_ami_actions);
	AST_TEST_UNREGISTER(test_group_functions);
	AST_TEST_UNREGISTER(test_group_var_function);
	AST_TEST_UNREGISTER(test_groups_show_channels_no_category);
	AST_TEST_UNREGISTER(test_group_count_consistency);
	AST_TEST_UNREGISTER(test_group_channel_flags_function);
	AST_TEST_UNREGISTER(test_group_channel_lists);

	res |= ast_unregister_application(dumpgroups_app);

	res |= ast_manager_unregister("GroupSet");
	res |= ast_manager_unregister("GroupRemove");
	res |= ast_manager_unregister("GroupVarGet");
	res |= ast_manager_unregister("GroupVarSet");
	res |= ast_manager_unregister("GroupsShow");
	res |= ast_manager_unregister("GroupsShowChannels");
	res |= ast_manager_unregister("GroupsShowVariables");

	return res;
}

static int load_module(void)
{
	int res = 0;

	res |= ast_custom_function_register(&group_count_function);
	res |= ast_custom_function_register(&group_match_count_function);
	res |= ast_custom_function_register(&group_match_list_function);
	res |= ast_custom_function_register(&group_match_channel_list_function);
	res |= ast_custom_function_register(&group_list_function);
	res |= ast_custom_function_register(&group_channel_list_function);
	res |= ast_custom_function_register(&group_var_function);
	res |= ast_custom_function_register(&group_channel_flags_function);
	res |= ast_custom_function_register(&group_function);

	AST_TEST_REGISTER(test_group_channel_lists);
	AST_TEST_REGISTER(test_group_channel_flags_function);
	AST_TEST_REGISTER(test_group_count_consistency);
	AST_TEST_REGISTER(test_groups_show_channels_no_category);
	AST_TEST_REGISTER(test_group_var_function);
	AST_TEST_REGISTER(test_group_functions);
	AST_TEST_REGISTER(test_group_ami_actions);
	AST_TEST_REGISTER(test_group_cli);

	res |= ast_register_application_xml(dumpgroups_app, dumpgroups_exec);

	res |= ast_manager_register_xml("GroupSet",    EVENT_FLAG_CALL, manager_group_set);
	res |= ast_manager_register_xml("GroupRemove", EVENT_FLAG_CALL, manager_group_remove);
	res |= ast_manager_register_xml("GroupVarGet", EVENT_FLAG_CALL | EVENT_FLAG_REPORTING, manager_group_var_get);
	res |= ast_manager_register_xml("GroupVarSet", EVENT_FLAG_CALL, manager_group_var_set);
	res |= ast_manager_register_xml("GroupsShow",  EVENT_FLAG_CALL | EVENT_FLAG_REPORTING, manager_groups_show);
	res |= ast_manager_register_xml("GroupsShowChannels",  EVENT_FLAG_CALL | EVENT_FLAG_REPORTING, manager_groups_show_channels);
	res |= ast_manager_register_xml("GroupsShowVariables", EVENT_FLAG_CALL | EVENT_FLAG_REPORTING, manager_groups_show_variables);

	return res;
}

AST_MODULE_INFO_STANDARD(ASTERISK_GPL_KEY, "Channel group dialplan functions");
