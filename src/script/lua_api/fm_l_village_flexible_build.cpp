// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
using namespace FmVillageLua;

struct FlexibleEntry
{
	std::string id;
	int definition_ref = LUA_NOREF;
	int roles_ref = LUA_NOREF;
};

struct FlexibleBuildState
{
	std::unordered_map<std::string, std::shared_ptr<FlexibleEntry>> flexible;
	std::vector<std::shared_ptr<FlexibleEntry>> entries;
	bool option_cache_built = false;
	std::vector<std::string> option_names;
	long long sequence = 0;
};

std::unordered_map<lua_State *, FlexibleBuildState> g_flexible_build_states;

FlexibleBuildState &flexState(lua_State *L)
{
	return g_flexible_build_states[L];
}

void resetFlexState(lua_State *L, FlexibleBuildState &state)
{
	for (const auto &entry : state.entries) {
		if (entry->definition_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, entry->definition_ref);
		if (entry->roles_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, entry->roles_ref);
	}
	state.entries.clear();
	state.flexible.clear();
	state.option_cache_built = false;
	state.option_names.clear();
	state.sequence = 0;
}

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

std::string stringValue(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TSTRING)
		return std::string();
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	return text ? std::string(text, length) : std::string();
}

std::string numberText(long long value)
{
	return std::to_string(value);
}

bool lookupCoreTableValue(lua_State *L, const char *table_name, int key, int *out_index)
{
	key = absoluteIndex(L, key);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, table_name);
	const int table = absoluteIndex(L, -1);
	lua_pushvalue(L, key);
	lua_gettable(L, table);
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	*out_index = absoluteIndex(L, -1);
	return true;
}

bool coreItemGroupPositive(lua_State *L, const std::string &name, const char *group)
{
	if (!hasCoreFunction(L, "get_item_group"))
		return false;
	lua_pushlstring(L, name.data(), name.size());
	const int name_index = absoluteIndex(L, -1);
	lua_pushstring(L, group);
	const int group_index = absoluteIndex(L, -1);
	callCoreResults(L, "get_item_group", {name_index, group_index}, 1);
	const bool positive = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
	lua_pop(L, 1);
	return positive;
}

bool usableBlock(lua_State *L, const std::string &name)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, nodes);
	const int def = absoluteIndex(L, -1);
	if (!lua_toboolean(L, def) || !lua_istable(L, def)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, core, "registered_items");
	const int items = absoluteIndex(L, -1);
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, items);
	const int item = absoluteIndex(L, -1);
	if (!lua_toboolean(L, item) || !lua_istable(L, item) ||
			!stringFieldEquals(L, item, "type", "node") ||
			!truthyField(L, def, "walkable") || truthyField(L, def, "buildable_to") ||
			numberFieldOr(L, def, "damage_per_second", 0.0) > 0) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, def, "liquidtype");
	const bool liquid_bad = lua_toboolean(L, -1) && !(lua_type(L, -1) == LUA_TSTRING &&
															stringValue(L, -1) == "none");
	lua_pop(L, 1);
	if (liquid_bad || coreItemGroupPositive(L, name, "falling_node") ||
			coreItemGroupPositive(L, name, "water") ||
			coreItemGroupPositive(L, name, "lava")) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, def, "node_box");
	bool node_box_ok = true;
	if (lua_toboolean(L, -1)) {
		node_box_ok = lua_istable(L, -1) && stringFieldEquals(L, -1, "type", "regular");
	}
	lua_settop(L, base);
	return node_box_ok;
}

void ensureOptionCache(lua_State *L, FlexibleBuildState &state)
{
	if (state.option_cache_built)
		return;
	state.option_cache_built = true;
	state.option_names.clear();
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	if (lua_istable(L, nodes)) {
		lua_pushnil(L);
		while (lua_next(L, nodes) != 0) {
			const int value_top = lua_gettop(L);
			const std::string name = stringValue(L, value_top - 1);
			if (!name.empty() && usableBlock(L, name))
				state.option_names.push_back(name);
			lua_settop(L, value_top - 1);
		}
	}
	lua_settop(L, absoluteIndex(L, core) - 1);
	std::sort(state.option_names.begin(), state.option_names.end());
}

int pushOptionsFor(lua_State *L, int role, FlexibleBuildState &state)
{
	ensureOptionCache(L, state);
	const std::string preferred = stringField(L, role, "preferred");
	lua_createtable(L, 0, 0);
	const int result = absoluteIndex(L, -1);
	std::unordered_set<std::string> seen;
	seen.insert(preferred);
	lua_pushlstring(L, preferred.data(), preferred.size());
	lua_rawseti(L, result, 1);
	int next_index = 2;
	lua_getfield(L, role, "items");
	const int items = absoluteIndex(L, -1);
	if (lua_istable(L, items)) {
		for (std::size_t index = 1, count = lua_objlen(L, items); index <= count;
				++index) {
			lua_rawgeti(L, items, static_cast<lua_Integer>(index));
			const std::string item = stringValue(L, -1);
			lua_pop(L, 1);
			if (!item.empty() && !seen.count(item) && usableBlock(L, item)) {
				lua_pushlstring(L, item.data(), item.size());
				lua_rawseti(L, result, next_index++);
				seen.insert(item);
			}
		}
	}
	lua_pop(L, 1); // items
	lua_getfield(L, role, "groups");
	const int groups = absoluteIndex(L, -1);
	for (const std::string &name : state.option_names) {
		if (seen.count(name))
			continue;
		if (lua_istable(L, groups)) {
			for (std::size_t index = 1, count = lua_objlen(L, groups); index <= count;
					++index) {
				lua_rawgeti(L, groups, static_cast<lua_Integer>(index));
				const std::string group = stringValue(L, -1);
				lua_pop(L, 1);
				if (!group.empty() && coreItemGroupPositive(L, name, group.c_str())) {
					lua_pushlstring(L, name.data(), name.size());
					lua_rawseti(L, result, next_index++);
					seen.insert(name);
					break;
				}
			}
		}
	}
	lua_pop(L, 1); // groups
	lua_pushvalue(L, result);
	return 1;
}

struct AllocStep
{
	std::string role;
	std::string preferred;
};

bool pushRequirements(lua_State *L, const std::shared_ptr<FlexibleEntry> &entry,
		FlexibleBuildState &state, int *out_steps, int *out_roles)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, entry->definition_ref);
	const int definition = absoluteIndex(L, -1);
	lua_rawgeti(L, LUA_REGISTRYINDEX, entry->roles_ref);
	const int role_map = absoluteIndex(L, -1);
	lua_getfield(L, definition, "steps");
	const int definition_steps = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int steps = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int roles = absoluteIndex(L, -1);
	if (lua_istable(L, definition_steps)) {
		for (std::size_t index = 1, count = lua_objlen(L, definition_steps);
				index <= count; ++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, definition_steps, static_cast<lua_Integer>(index));
			const int step = absoluteIndex(L, -1);
			lua_getfield(L, step, "item");
			const int item = absoluteIndex(L, -1);
			const std::string item_name = stringValue(L, item);
			lua_pushvalue(L, item);
			lua_gettable(L, role_map);
			const int role = absoluteIndex(L, -1);
			const bool have_role = lua_toboolean(L, role) != 0 && lua_istable(L, role);
			const std::string role_name = have_role ? stringField(L, role, "name") : "";
			lua_createtable(L, 0, 2);
			const int step_info = absoluteIndex(L, -1);
			lua_pushlstring(L, role_name.data(), role_name.size());
			lua_setfield(L, step_info, "role");
			lua_pushvalue(L, item);
			lua_setfield(L, step_info, "preferred_item");
			lua_pushvalue(L, step_info);
			lua_rawseti(L, steps, static_cast<lua_Integer>(index));
			if (have_role && !role_name.empty()) {
				lua_pushlstring(L, role_name.data(), role_name.size());
				lua_gettable(L, roles);
				if (!lua_toboolean(L, -1)) {
					lua_pop(L, 1);
					pushOptionsFor(L, role, state);
					const int options = absoluteIndex(L, -1);
					lua_pushlstring(L, role_name.data(), role_name.size());
					lua_pushvalue(L, options);
					lua_settable(L, roles);
				} else {
					lua_pop(L, 1);
				}
			}
			(void)item_name;
			lua_settop(L, loop_top);
		}
	}
	*out_steps = steps;
	*out_roles = roles;
	return true;
}

std::vector<std::string> readStringArray(lua_State *L, int table)
{
	std::vector<std::string> result;
	if (!lua_istable(L, table))
		return result;
	for (std::size_t index = 1, count = lua_objlen(L, table); index <= count; ++index) {
		lua_rawgeti(L, table, static_cast<lua_Integer>(index));
		result.push_back(stringValue(L, -1));
		lua_pop(L, 1);
	}
	return result;
}

int pushAllocationFallback(
		lua_State *L, int steps_index, int options_index, int stock_index)
{
	std::vector<AllocStep> steps;
	const int steps_count = lua_objlen(L, steps_index);
	for (int index = 1; index <= steps_count; ++index) {
		lua_rawgeti(L, steps_index, index);
		const int step = absoluteIndex(L, -1);
		steps.push_back(
				{stringField(L, step, "role"), stringField(L, step, "preferred_item")});
		lua_pop(L, 1);
	}
	std::unordered_map<std::string, std::vector<std::string>> options;
	std::unordered_set<std::string> option_keys;
	lua_pushnil(L);
	while (lua_next(L, options_index) != 0) {
		const int value_top = lua_gettop(L);
		if (lua_type(L, value_top - 1) == LUA_TSTRING) {
			const std::string role = stringValue(L, value_top - 1);
			option_keys.insert(role);
			options[role] = readStringArray(L, value_top);
		}
		lua_settop(L, value_top - 1);
	}
	std::unordered_map<std::string, double> remaining;
	lua_pushnil(L);
	while (lua_next(L, stock_index) != 0) {
		const int value_top = lua_gettop(L);
		const std::string item = stringValue(L, value_top - 1);
		const double amount = lua_isnumber(L, value_top) ? lua_tonumber(L, value_top) : 0;
		if (!item.empty())
			remaining[item] = amount;
		lua_settop(L, value_top - 1);
	}
	std::map<std::string, double> counts;
	std::unordered_map<std::string, std::string> preferred_by_role;
	for (const AllocStep &step : steps) {
		if (step.role.empty())
			continue;
		counts[step.role] += 1;
		if (!preferred_by_role.count(step.role))
			preferred_by_role[step.role] = step.preferred;
	}
	std::unordered_map<std::string, std::string> uniform;
	for (const auto &entry : counts) {
		const std::string &role = entry.first;
		const double needed = entry.second;
		const std::string preferred = preferred_by_role[role];
		auto options_it = options.find(role);
		if (options_it == options.end())
			continue;
		for (const std::string &item : options_it->second) {
			if (!uniform.count(role) && remaining[item] >= needed)
				uniform[role] = item;
			if (uniform.count(role) && uniform[role] == preferred)
				break;
		}
	}
	std::vector<std::string> items;
	std::map<std::string, double> bill;
	for (const AllocStep &step : steps) {
		std::vector<std::string> candidates;
		auto uniform_it = uniform.find(step.role);
		if (uniform_it != uniform.end()) {
			candidates.push_back(uniform_it->second);
		} else if (!step.role.empty() && option_keys.count(step.role)) {
			candidates = options[step.role];
		} else {
			candidates.push_back(step.preferred);
		}
		std::string best;
		double count = 0;
		bool have_best = false;
		for (const std::string &item : candidates) {
			const double available = remaining[item];
			if (item == step.preferred && available >= 1.0) {
				best = item;
				count = available;
				have_best = true;
				break;
			}
			if (!have_best || available > count || (available == count && item < best)) {
				best = item;
				count = available;
				have_best = true;
			}
		}
		if (!have_best || count < 1.0) {
			lua_createtable(L, 0, 4);
			const int result = absoluteIndex(L, -1);
			setBoolField(L, result, "complete", false);
			setStringField(L, result, "blocker",
					"insufficient stock for material role " + step.role);
			lua_createtable(L, 0, 0);
			lua_setfield(L, result, "items");
			lua_createtable(L, 0, 0);
			lua_setfield(L, result, "bill");
			lua_pushvalue(L, result);
			return 1;
		}
		items.push_back(best);
		bill[best] += 1.0;
		remaining[best] -= 1.0;
	}
	lua_createtable(L, 0, 4);
	const int result = absoluteIndex(L, -1);
	setBoolField(L, result, "complete", true);
	setStringField(L, result, "blocker", "");
	lua_createtable(L, static_cast<int>(items.size()), 0);
	const int items_table = absoluteIndex(L, -1);
	int index = 1;
	for (const std::string &item : items) {
		lua_pushlstring(L, item.data(), item.size());
		lua_rawseti(L, items_table, index++);
	}
	lua_setfield(L, result, "items");
	lua_createtable(L, 0, static_cast<int>(bill.size()));
	const int bill_table = absoluteIndex(L, -1);
	for (const auto &entry : bill)
		setNumberField(L, bill_table, entry.first.c_str(), entry.second);
	lua_setfield(L, result, "bill");
	lua_pushvalue(L, result);
	return 1;
}

int pushAllocation(lua_State *L, int steps_index, int options_index, int stock_index)
{
	if (hasCoreFunction(L, "native_village_select_materials")) {
		callCoreResults(L, "native_village_select_materials",
				{steps_index, options_index, stock_index}, 1);
		return 1;
	}
	return pushAllocationFallback(L, steps_index, options_index, stock_index);
}

int pushFailure4(lua_State *L, const char *message)
{
	lua_pushboolean(L, 0);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 4;
}

int resolveImpl(lua_State *L, int api, int id, int stock, FlexibleBuildState &state)
{
	const std::string id_text = stringValue(L, id);
	auto found = state.flexible.find(id_text);
	if (found == state.flexible.end()) {
		callApiResults(L, api, "get_template_materials", {id}, 1);
		const int bill = absoluteIndex(L, -1);
		if (!lua_toboolean(L, bill) || !lua_istable(L, bill))
			return pushFailure4(L, "unknown construction template");
		lua_pushnil(L);
		while (lua_next(L, bill) != 0) {
			const int value_top = lua_gettop(L);
			const int item_key = absoluteIndex(L, value_top - 1);
			const double needed =
					lua_isnumber(L, value_top) ? lua_tonumber(L, value_top) : 0;
			lua_pushvalue(L, item_key);
			lua_gettable(L, stock);
			const double available = lua_toboolean(L, -1) && lua_isnumber(L, -1)
											 ? lua_tonumber(L, -1)
											 : 0.0;
			lua_pop(L, 1);
			lua_settop(L, value_top - 1);
			if (available < needed)
				return pushFailure4(L, "insufficient whole-template supplies");
		}
		lua_pushboolean(L, 1);
		lua_pushvalue(L, bill);
		lua_pushnil(L);
		lua_pushnil(L);
		return 4;
	}
	const std::shared_ptr<FlexibleEntry> &entry = found->second;
	int steps = 0, roles = 0;
	pushRequirements(L, entry, state, &steps, &roles);
	pushAllocation(L, steps, roles, stock);
	const int allocation = absoluteIndex(L, -1);
	if (!lua_toboolean(L, allocation) || !lua_istable(L, allocation) ||
			!truthyField(L, allocation, "complete")) {
		lua_getfield(L, allocation, "blocker");
		const bool blocker_truthy = lua_toboolean(L, -1) != 0;
		std::string blocker;
		if (blocker_truthy)
			blocker = luaValueString(L, -1);
		lua_pop(L, 1);
		if (!blocker_truthy)
			blocker = "material allocation unavailable";
		return pushFailure4(L, blocker.c_str());
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, entry->definition_ref);
	const int definition_source = absoluteIndex(L, -1);
	callApiResults(L, api, "_copy", {definition_source}, 1);
	const int definition = absoluteIndex(L, -1);
	lua_rawgeti(L, LUA_REGISTRYINDEX, entry->roles_ref);
	const int role_map = absoluteIndex(L, -1);
	lua_getfield(L, definition, "steps");
	const int definition_steps = absoluteIndex(L, -1);
	lua_getfield(L, allocation, "items");
	const int allocation_items = absoluteIndex(L, -1);
	if (lua_istable(L, definition_steps)) {
		for (std::size_t index = 1, count = lua_objlen(L, definition_steps);
				index <= count; ++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, definition_steps, static_cast<lua_Integer>(index));
			const int step = absoluteIndex(L, -1);
			lua_getfield(L, step, "item");
			const int old_item = absoluteIndex(L, -1);
			lua_pushvalue(L, old_item);
			lua_gettable(L, role_map);
			const bool has_role = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (has_role) {
				lua_rawgeti(L, allocation_items, static_cast<lua_Integer>(index));
				const int new_item = absoluteIndex(L, -1);
				lua_pushvalue(L, new_item);
				lua_setfield(L, step, "item");
				lua_getfield(L, step, "node");
				double param2 = 0;
				if (lua_toboolean(L, -1) && lua_istable(L, -1))
					param2 = numberFieldOr(L, -1, "param2", 0.0);
				lua_pop(L, 1);
				lua_createtable(L, 0, 2);
				const int node = absoluteIndex(L, -1);
				lua_pushvalue(L, new_item);
				lua_setfield(L, node, "name");
				setNumberField(L, node, "param2", param2);
				lua_setfield(L, step, "node");
			}
			lua_settop(L, loop_top);
		}
	}
	lua_getfield(L, definition, "title");
	std::string title;
	if (lua_toboolean(L, -1))
		title = luaValueString(L, -1);
	else
		title = id_text;
	lua_pop(L, 1);
	title += " (local materials)";
	setStringField(L, definition, "title", title);
	lua_getfield(L, allocation, "bill");
	const int bill = absoluteIndex(L, -1);
	lua_pushboolean(L, 1);
	lua_pushvalue(L, bill);
	lua_pushvalue(L, definition);
	lua_pushnil(L);
	return 4;
}

int pushConcreteInstanceId(
		lua_State *L, int api, int prefix, int definition, FlexibleBuildState &state)
{
	if (hasCoreFunction(L, "native_village_concrete_template_identity")) {
		callApiResults(L, api, "concrete_template_identity", {prefix, definition}, 2);
		return 2;
	}
	const std::string prefix_text = stringValue(L, prefix);
	while (true) {
		state.sequence += 1;
		const std::string id = prefix_text + "_" + numberText(state.sequence);
		lua_pushlstring(L, id.data(), id.size());
		const int id_index = absoluteIndex(L, -1);
		callApiResults(L, api, "get_build_template_definition", {id_index}, 1);
		const bool exists = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!exists) {
			lua_pushvalue(L, id_index);
			return 1;
		}
	}
}

int registerFlexibleTemplate(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	FlexibleBuildState &state = flexState(L);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int base_id = 1;
	const int roles = 2;
	const std::string base = stringValue(L, base_id);
	if (lua_type(L, base_id) != LUA_TSTRING || base.size() > 50 ||
			state.flexible.count(base) || !lua_istable(L, roles)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid flexible template");
		return 2;
	}
	callApiResults(L, api, "get_build_template_definition", {base_id}, 1);
	const int original = absoluteIndex(L, -1);
	if (!lua_toboolean(L, original) || !lua_istable(L, original)) {
		lua_pushnil(L);
		lua_pushliteral(L, "base construction template is unavailable");
		return 2;
	}
	lua_createtable(L, 0, 0);
	const int mapped = absoluteIndex(L, -1);
	int count = 0;
	lua_pushnil(L);
	while (lua_next(L, roles) != 0) {
		const int value_top = lua_gettop(L);
		const int item = absoluteIndex(L, value_top - 1);
		const int role = absoluteIndex(L, value_top);
		bool valid = lua_type(L, item) == LUA_TSTRING && lua_istable(L, role);
		if (valid) {
			lua_getfield(L, role, "name");
			const bool name_ok = lua_type(L, -1) == LUA_TSTRING;
			const std::string role_name = name_ok ? stringValue(L, -1) : "";
			lua_pop(L, 1);
			valid = name_ok && role_name.size() <= 64 && !role_name.empty();
		}
		if (valid) {
			int item_definition = 0;
			valid = lookupCoreTableValue(L, "registered_items", item, &item_definition);
		}
		if (!valid) {
			lua_pushnil(L);
			lua_pushliteral(L, "invalid flexible material role");
			return 2;
		}
		callApiResults(L, api, "_copy", {role}, 1);
		const int copy = absoluteIndex(L, -1);
		lua_pushvalue(L, item);
		lua_setfield(L, copy, "preferred");
		lua_pushvalue(L, item);
		lua_pushvalue(L, copy);
		lua_settable(L, mapped);
		lua_settop(L, value_top - 1);
		++count;
		if (count > 16) {
			lua_pushnil(L);
			lua_pushliteral(L, "too many material roles");
			return 2;
		}
	}
	// lookupCoreTableValue leaves core/table/value junk but loop uses value_top only once.
	const std::string id = base + "_flexible";
	lua_pushlstring(L, id.data(), id.size());
	const int id_index = absoluteIndex(L, -1);
	callApiResults(L, api, "register_build_template", {id_index, original}, 2);
	const int err = absoluteIndex(L, -1);
	const int registered = absoluteIndex(L, -2);
	if (!lua_toboolean(L, registered)) {
		lua_pushnil(L);
		if (lua_toboolean(L, err))
			lua_pushvalue(L, err);
		else
			lua_pushliteral(L, "could not register flexible construction template");
		return 2;
	}
	const auto entry = std::make_shared<FlexibleEntry>();
	entry->id = id;
	lua_pushvalue(L, original);
	entry->definition_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pushvalue(L, mapped);
	entry->roles_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	state.entries.push_back(entry);
	state.flexible[base] = entry;
	state.flexible[id] = entry;
	lua_pushlstring(L, id.data(), id.size());
	return 1;
}

int availableBuildMaterials(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village = 1;
	const int actor = 2;
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 1);
	const int stacks = absoluteIndex(L, -1);
	if (!lua_toboolean(L, stacks) || !lua_istable(L, stacks)) {
		lua_pushnil(L);
		return 1;
	}
	callApiResults(L, api, "get_stockpile_slot_locks", {village_id, actor}, 1);
	const int locks = absoluteIndex(L, -1);
	if (!lua_toboolean(L, locks) || !lua_istable(L, locks)) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, 0);
	const int result = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, stacks); index <= count; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, stacks, static_cast<lua_Integer>(index));
		const int value = absoluteIndex(L, -1);
		lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
		const bool locked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!locked) {
			if (pushLuaItemStack(L, value)) {
				const int stack = absoluteIndex(L, -1);
				const std::string name = luaItemStackName(L, stack);
				const double count_value = luaItemStackCount(L, stack);
				if (!name.empty()) {
					lua_getfield(L, result, name.c_str());
					const double existing = (lua_toboolean(L, -1) && lua_isnumber(L, -1))
													? lua_tonumber(L, -1)
													: 0.0;
					lua_pop(L, 1);
					setNumberField(L, result, name.c_str(), existing + count_value);
				}
			}
		}
		lua_settop(L, loop_top);
	}
	lua_pushvalue(L, result);
	return 1;
}

int buildTemplateIsFlexible(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	const std::string id = stringValue(L, 1);
	FlexibleBuildState &state = flexState(L);
	lua_pushboolean(L, state.flexible.count(id) ? 1 : 0);
	return 1;
}

int resolveBuildTemplateMaterials(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	if (!lua_istable(L, 2))
		return pushFailure4(L, "material stock is unavailable");
	return resolveImpl(L, api, 1, 2, flexState(L));
}

int freezeResolvedBuildTemplate(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int base_id = 1;
	const int definition = 2;
	const std::string base = stringValue(L, base_id);
	FlexibleBuildState &state = flexState(L);
	auto found = state.flexible.find(base);
	if (found == state.flexible.end() || !lua_istable(L, definition)) {
		lua_pushvalue(L, base_id);
		return 1;
	}
	const std::shared_ptr<FlexibleEntry> &entry = found->second;
	lua_pushlstring(L, entry->id.data(), entry->id.size());
	const int prefix = absoluteIndex(L, -1);
	const int results = pushConcreteInstanceId(L, api, prefix, definition, state);
	const int id = absoluteIndex(L, results == 2 ? -2 : -1);
	const int identity_error = results == 2 ? absoluteIndex(L, -1) : 0;
	if (!lua_toboolean(L, id)) {
		lua_pushnil(L);
		lua_pushnil(L);
		if (identity_error)
			lua_pushvalue(L, identity_error);
		else
			lua_pushnil(L);
		return 3;
	}
	callApiResults(L, api, "get_build_template_definition", {id}, 1);
	const bool exists = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!exists) {
		callApiResults(L, api, "register_build_template", {id, definition}, 2);
		const int err = absoluteIndex(L, -1);
		const int registered = absoluteIndex(L, -2);
		if (!lua_toboolean(L, registered)) {
			lua_pushnil(L);
			lua_pushnil(L);
			if (lua_toboolean(L, err))
				lua_pushvalue(L, err);
			else
				lua_pushnil(L);
			return 3;
		}
	}
	lua_pushvalue(L, id);
	lua_pushvalue(L, definition);
	return 2;
}

int pushRoadOptions(lua_State *L, FlexibleBuildState &state)
{
	lua_createtable(L, 0, 2);
	lua_pushliteral(L, "default:gravel");
	lua_setfield(L, -2, "preferred");
	lua_createtable(L, 1, 0);
	lua_pushliteral(L, "default:cobble");
	lua_rawseti(L, -2, 1);
	lua_setfield(L, -2, "items");
	lua_createtable(L, 2, 0);
	lua_pushliteral(L, "stone");
	lua_rawseti(L, -2, 1);
	lua_pushliteral(L, "gravel");
	lua_rawseti(L, -2, 2);
	lua_setfield(L, -2, "groups");
	const int role = absoluteIndex(L, -1);
	pushOptionsFor(L, role, state);
	const int options = absoluteIndex(L, -1);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, options);
	lua_setfield(L, -2, "road");
	return 1;
}

int canSupplyRoadMaterials(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int count_arg = 1;
	const int stock = 2;
	bool valid = lua_type(L, count_arg) == LUA_TNUMBER && lua_istable(L, stock);
	double count = valid ? lua_tonumber(L, count_arg) : 0;
	valid = valid && std::isfinite(count) && std::floor(count) == count && count >= 1 &&
			count <= 64;
	if (!valid) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_createtable(L, static_cast<int>(count), 0);
	const int steps = absoluteIndex(L, -1);
	for (int index = 1; index <= static_cast<int>(count); ++index) {
		lua_createtable(L, 0, 2);
		lua_pushliteral(L, "road");
		lua_setfield(L, -2, "role");
		lua_pushliteral(L, "default:gravel");
		lua_setfield(L, -2, "preferred_item");
		lua_rawseti(L, steps, index);
	}
	FlexibleBuildState &state = flexState(L);
	pushRoadOptions(L, state);
	const int options = absoluteIndex(L, -1);
	pushAllocation(L, steps, options, stock);
	const int allocation = absoluteIndex(L, -1);
	const bool complete = lua_toboolean(L, allocation) != 0 &&
						  lua_istable(L, allocation) &&
						  truthyField(L, allocation, "complete");
	lua_pushboolean(L, complete ? 1 : 0);
	return 1;
}

int createFlexibleRoadTemplate(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int link = 1;
	const int stock = 2;
	FlexibleBuildState &state = flexState(L);
	lua_getfield(L, link, "template");
	const int link_template = absoluteIndex(L, -1);
	callApiResults(L, api, "get_build_template_definition", {link_template}, 1);
	const int base = absoluteIndex(L, -1);
	if (!lua_toboolean(L, base) || !lua_istable(L, base)) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushliteral(L, "road template unavailable");
		return 4;
	}
	lua_getfield(L, link, "cells");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int cells = absoluteIndex(L, -1);
	const std::size_t cell_count = lua_objlen(L, cells);
	if (cell_count == 0 || cell_count > 64) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushliteral(L, "invalid road length");
		return 4;
	}
	lua_createtable(L, static_cast<int>(cell_count), 0);
	const int steps = absoluteIndex(L, -1);
	for (std::size_t index = 1; index <= cell_count; ++index) {
		lua_createtable(L, 0, 2);
		lua_pushliteral(L, "road");
		lua_setfield(L, -2, "role");
		lua_pushliteral(L, "default:gravel");
		lua_setfield(L, -2, "preferred_item");
		lua_rawseti(L, steps, static_cast<lua_Integer>(index));
	}
	pushRoadOptions(L, state);
	const int options = absoluteIndex(L, -1);
	pushAllocation(L, steps, options, stock);
	const int allocation = absoluteIndex(L, -1);
	if (!lua_toboolean(L, allocation) || !lua_istable(L, allocation) ||
			!truthyField(L, allocation, "complete")) {
		lua_getfield(L, allocation, "blocker");
		const bool blocker_truthy = lua_toboolean(L, -1) != 0;
		std::string blocker;
		if (blocker_truthy)
			blocker = luaValueString(L, -1);
		lua_pop(L, 1);
		if (!blocker_truthy)
			blocker = "insufficient road materials";
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushlstring(L, blocker.data(), blocker.size());
		return 4;
	}
	callApiResults(L, api, "_copy", {base}, 1);
	const int definition = absoluteIndex(L, -1);
	lua_getfield(L, base, "title");
	std::string title;
	if (lua_toboolean(L, -1))
		title = luaValueString(L, -1);
	else
		title = "Village road";
	lua_pop(L, 1);
	title += " (local materials)";
	setStringField(L, definition, "title", title);
	lua_getfield(L, link, "origin");
	const int link_origin = absoluteIndex(L, -1);
	double origin_x = 0, origin_y = 0, origin_z = 0;
	readPosition(L, link_origin, &origin_x, &origin_y, &origin_z);
	lua_createtable(L, static_cast<int>(cell_count), 0);
	const int definition_steps = absoluteIndex(L, -1);
	lua_getfield(L, allocation, "items");
	const int allocation_items = absoluteIndex(L, -1);
	for (std::size_t index = 1; index <= cell_count; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, cells, static_cast<lua_Integer>(index));
		const int cell = absoluteIndex(L, -1);
		double cx = 0, cy = 0, cz = 0;
		readPosition(L, cell, &cx, &cy, &cz);
		const double px = cx - origin_x;
		const double py = cy - origin_y;
		const double pz = cz - origin_z;
		lua_rawgeti(L, allocation_items, static_cast<lua_Integer>(index));
		const int item = absoluteIndex(L, -1);
		lua_createtable(L, 0, 4);
		const int step = absoluteIndex(L, -1);
		pushPosition(L, px, py, pz);
		lua_setfield(L, step, "pos");
		lua_createtable(L, 0, 3);
		const int support = absoluteIndex(L, -1);
		setNumberField(L, support, "x", px);
		setNumberField(L, support, "y", py - 1.0);
		setNumberField(L, support, "z", pz);
		lua_setfield(L, step, "support");
		lua_pushvalue(L, item);
		lua_setfield(L, step, "item");
		lua_createtable(L, 0, 2);
		const int node = absoluteIndex(L, -1);
		lua_pushvalue(L, item);
		lua_setfield(L, node, "name");
		setNumberField(L, node, "param2", 0);
		lua_setfield(L, step, "node");
		lua_rawseti(L, definition_steps, static_cast<lua_Integer>(index));
		lua_settop(L, loop_top);
	}
	lua_pop(L, 1); // allocation items; leave the step list on top for setfield
	lua_setfield(L, definition, "steps");
	lua_pushliteral(L, "road_flexible");
	const int prefix = absoluteIndex(L, -1);
	const int id_results = pushConcreteInstanceId(L, api, prefix, definition, state);
	const int id = absoluteIndex(L, id_results == 2 ? -2 : -1);
	const int identity_error = id_results == 2 ? absoluteIndex(L, -1) : 0;
	if (!lua_toboolean(L, id)) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		if (identity_error)
			lua_pushvalue(L, identity_error);
		else
			lua_pushnil(L);
		return 4;
	}
	callApiResults(L, api, "get_build_template_definition", {id}, 1);
	const bool exists = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!exists) {
		callApiResults(L, api, "register_build_template", {id, definition}, 2);
		const int err = absoluteIndex(L, -1);
		const int registered = absoluteIndex(L, -2);
		if (!lua_toboolean(L, registered)) {
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushnil(L);
			if (lua_toboolean(L, err))
				lua_pushvalue(L, err);
			else
				lua_pushnil(L);
			return 4;
		}
	}
	lua_getfield(L, definition, "steps");
	const int steps_table = absoluteIndex(L, -1);
	lua_rawgeti(L, steps_table, 1);
	const int first_step = absoluteIndex(L, -1);
	lua_getfield(L, first_step, "item");
	const int first_item = absoluteIndex(L, -1);
	lua_pushvalue(L, id);
	lua_pushvalue(L, definition);
	lua_pushvalue(L, first_item);
	return 3;
}

int onModsLoaded(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	lua_pushvalue(L, api);
	const int api_table = absoluteIndex(L, -1);
	lua_createtable(L, 0, 2);
	const int roles = absoluteIndex(L, -1);
	auto setRole = [&](const char *name, const char *role_name) {
		lua_createtable(L, 0, 2);
		lua_pushstring(L, role_name);
		lua_setfield(L, -2, "name");
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "stone");
		lua_rawseti(L, -2, 1);
		lua_setfield(L, -2, "groups");
		lua_setfield(L, roles, name);
	};
	setRole("default:cobble", "masonry");
	setRole("default:stone", "masonry");
	lua_getfield(L, api, "_house_variant_families");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, api_table, "_house_variant_families");
	}
	const int families = absoluteIndex(L, -1);
	lua_getfield(L, api, "_house_plank_templates");
	const int planks = absoluteIndex(L, -1);
	if (!lua_istable(L, planks)) {
		lua_pushnil(L);
		return 0;
	}
	lua_pushnil(L);
	while (lua_next(L, planks) != 0) {
		const int value_top = lua_gettop(L);
		const int wood = absoluteIndex(L, value_top - 1);
		const int templ = absoluteIndex(L, value_top);
		callApiResults(L, api, "_copy", {roles}, 1);
		const int house_roles = absoluteIndex(L, -1);
		lua_createtable(L, 0, 2);
		const int plank_role = absoluteIndex(L, -1);
		lua_pushliteral(L, "planks");
		lua_setfield(L, plank_role, "name");
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "wood");
		lua_rawseti(L, -2, 1);
		lua_setfield(L, plank_role, "groups");
		lua_pushvalue(L, wood);
		lua_pushvalue(L, plank_role);
		lua_settable(L, house_roles);
		callApiResults(
				L, api, "register_flexible_build_template", {templ, house_roles}, 1);
		const int flexible_id = absoluteIndex(L, -1);
		if (lua_toboolean(L, flexible_id)) {
			lua_pushvalue(L, wood);
			lua_pushvalue(L, flexible_id);
			lua_settable(L, planks);
			lua_createtable(L, 1, 0);
			lua_pushvalue(L, flexible_id);
			lua_rawseti(L, -2, 1);
			const int family = absoluteIndex(L, -1);
			lua_pushvalue(L, flexible_id);
			lua_pushvalue(L, family);
			lua_settable(L, families);
			const std::string template_name = stringValue(L, templ);
			std::string level;
			const std::string suffix = "_stairs";
			if (template_name.size() > suffix.size() &&
					template_name.compare(template_name.size() - suffix.size(),
							suffix.size(), suffix) == 0) {
				level = template_name.substr(0, template_name.size() - suffix.size());
			}
			if (!level.empty()) {
				lua_pushlstring(L, level.data(), level.size());
				const int level_key = absoluteIndex(L, -1);
				callApiResults(L, api, "get_build_template_definition", {level_key}, 1);
				const bool level_exists = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (level_exists) {
					callApiResults(L, api, "register_flexible_build_template",
							{level_key, house_roles}, 1);
					const int level_id = absoluteIndex(L, -1);
					if (lua_toboolean(L, level_id))
						rawArrayAppend(L, family, level_id);
				}
			}
		}
		lua_settop(L, value_top - 1);
	}
	return 0;
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_flexible_build_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	FlexibleBuildState &state = flexState(L);
	resetFlexState(L, state);
	setClosureField(L, api, "register_flexible_build_template", registerFlexibleTemplate);
	setClosureField(L, api, "available_build_materials", availableBuildMaterials);
	setClosureField(L, api, "build_template_is_flexible", buildTemplateIsFlexible);
	setClosureField(
			L, api, "resolve_build_template_materials", resolveBuildTemplateMaterials);
	setClosureField(
			L, api, "freeze_resolved_build_template", freezeResolvedBuildTemplate);
	setClosureField(L, api, "can_supply_road_materials", canSupplyRoadMaterials);
	setClosureField(L, api, "create_flexible_road_template", createFlexibleRoadTemplate);
	if (hasCoreFunction(L, "register_on_mods_loaded")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_on_mods_loaded");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, api);
			lua_pushcclosure(L, onModsLoaded, 1);
			lua_call(L, 1, 0);
		} else {
			lua_pop(L, 1);
		}
	}
	return 0;
}
