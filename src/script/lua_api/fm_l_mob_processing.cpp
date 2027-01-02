// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "exceptions.h"
#include "inventory.h"
#include "itemdef.h"

namespace
{
bool hasItemGroup(lua_State *L, const std::string &name, const std::string &group)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_item_group");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushlstring(L, name.data(), name.size());
	lua_pushlstring(L, group.data(), group.size());
	lua_call(L, 2, 1);
	const bool matches = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
	lua_pop(L, 1);
	return matches;
}

bool hasReplacements(lua_State *L, int recipe)
{
	lua_getfield(L, recipe, "replacements");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int replacements = lua_gettop(L);
	lua_pushnil(L);
	const bool nonempty = lua_next(L, replacements) != 0;
	if (nonempty)
		lua_pop(L, 2);
	lua_pop(L, 1);
	return nonempty;
}

bool pushItemStack(lua_State *L, const std::string &value)
{
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushlstring(L, value.data(), value.size());
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool readLuaItemStack(
		lua_State *L, int value, IItemDefManager *itemdef, ItemStack *result)
{
	if (value < 0)
		value = lua_gettop(L) + value + 1;
	if (lua_type(L, value) != LUA_TUSERDATA)
		return false;
	lua_getfield(L, value, "to_string");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, value);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		return false;
	}
	try {
		result->deSerialize(lua_tostring(L, -1), itemdef);
	} catch (const SerializationError &) {
		lua_pop(L, 1);
		return false;
	}
	lua_pop(L, 1);
	return true;
}
} // namespace

int ModApiFmMob::l_native_mob_normalize_processing_inputs(lua_State *L)
{
	auto valid_name = [](const char *name, std::size_t length) {
		if (length < 3 || length > 64)
			return false;
		bool separator = false;
		for (std::size_t index = 0; index < length; ++index) {
			const unsigned char value = static_cast<unsigned char>(name[index]);
			if (value == ':') {
				if (separator || index == 0 || index + 1 == length)
					return false;
				separator = true;
				continue;
			}
			if (!((value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
						(value >= '0' && value <= '9') || value == '_' || value == '-'))
				return false;
		}
		return separator;
	};

	lua_newtable(L);
	const int normalized = lua_gettop(L);
	lua_Integer total = 0;
	if (lua_type(L, 1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *name = lua_tolstring(L, 1, &length);
		if (!valid_name(name, length) || lua_type(L, 2) != LUA_TNUMBER ||
				!std::isfinite(lua_tonumber(L, 2)) ||
				std::floor(lua_tonumber(L, 2)) != lua_tonumber(L, 2) ||
				lua_tointeger(L, 2) < 1 || lua_tointeger(L, 2) > 20) {
			lua_pushnil(L);
			return 1;
		}
		lua_pushinteger(L, lua_tointeger(L, 2));
		lua_setfield(L, normalized, name);
		return 1;
	}
	if (!lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		std::size_t length = 0;
		const char *name =
				lua_type(L, -2) == LUA_TSTRING ? lua_tolstring(L, -2, &length) : nullptr;
		const lua_Number amount = lua_tonumber(L, -1);
		if (!name || !valid_name(name, length) || lua_type(L, -1) != LUA_TNUMBER ||
				!std::isfinite(amount) || std::floor(amount) != amount || amount < 1 ||
				amount > 20 || total + static_cast<lua_Integer>(amount) > 20) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		total += static_cast<lua_Integer>(amount);
		lua_pushvalue(L, -2);
		lua_pushinteger(L, static_cast<lua_Integer>(amount));
		lua_settable(L, normalized);
		lua_pop(L, 1);
	}
	if (total == 0) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_mob_match_processing_recipe(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const int expected = 1;
	const int recipe = 2;
	lua_getfield(L, recipe, "method");
	const bool normal = lua_isnil(L, -1) ||
						(lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "normal");
	lua_pop(L, 1);
	if (!normal || hasReplacements(L, recipe)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, recipe, "items");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int items = lua_gettop(L);
	std::size_t last = 0;
	lua_pushnil(L);
	while (lua_next(L, items)) {
		const lua_Number index = lua_tonumber(L, -2);
		if (lua_type(L, -2) != LUA_TNUMBER || !std::isfinite(index) ||
				std::floor(index) != index || index < 1 || index > 20) {
			lua_pop(L, 2);
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		last = std::max(last, static_cast<std::size_t>(index));
		lua_pop(L, 1);
	}
	if (last == 0) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	std::map<std::string, lua_Integer> wanted;
	lua_pushnil(L);
	while (lua_next(L, expected)) {
		if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TNUMBER ||
				!std::isfinite(lua_tonumber(L, -1)) ||
				std::floor(lua_tonumber(L, -1)) != lua_tonumber(L, -1) ||
				lua_tonumber(L, -1) < 1 || lua_tonumber(L, -1) > 20) {
			lua_pop(L, 2);
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		wanted.emplace(lua_tostring(L, -2), lua_tointeger(L, -1));
		lua_pop(L, 1);
	}
	std::map<std::string, lua_Integer> found;
	lua_createtable(L, static_cast<int>(last), 0);
	const int ingredients = lua_gettop(L);
	for (std::size_t slot = 1; slot <= last; ++slot) {
		lua_rawgeti(L, items, static_cast<lua_Integer>(slot));
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "");
		}
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const std::string requirement = lua_tostring(L, -1);
		lua_pop(L, 1);
		std::string match;
		if (!requirement.empty()) {
			if (requirement.rfind("group:", 0) == 0) {
				const std::string group = requirement.substr(6);
				for (const auto &[name, quantity] : wanted) {
					if (found[name] < quantity && hasItemGroup(L, name, group)) {
						match = name;
						break;
					}
				}
			} else if (wanted.count(requirement) &&
					   found[requirement] < wanted[requirement]) {
				match = requirement;
			}
			if (match.empty()) {
				lua_pop(L, 2);
				lua_pushnil(L);
				return 1;
			}
			++found[match];
		}
		lua_pushlstring(L, match.data(), match.size());
		lua_rawseti(L, ingredients, static_cast<lua_Integer>(slot));
	}
	for (const auto &[name, quantity] : wanted) {
		if (found[name] != quantity) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
	}
	lua_pushvalue(L, ingredients);
	return 1;
}

int ModApiFmMob::l_native_mob_find_processing_recipe(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushcfunction(L, l_native_mob_normalize_processing_inputs);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 3);
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	const int inputs = lua_gettop(L);
	const char *output_text = lua_tostring(L, 2);
	const std::string requested(output_text);
	IItemDefManager *itemdef = getGameDef(L)->idef();
	ItemStack expected;
	try {
		expected.deSerialize(requested, itemdef);
	} catch (const SerializationError &) {
		lua_pushnil(L);
		return 1;
	}
	if (expected.empty()) {
		lua_pushnil(L);
		return 1;
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_all_craft_recipes");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, expected.name.data(), expected.name.size());
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1) || lua_objlen(L, -1) > 256) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	const int recipes = lua_gettop(L);
	const std::size_t recipe_count = lua_objlen(L, recipes);
	for (std::size_t recipe_index = 1; recipe_index <= recipe_count; ++recipe_index) {
		lua_rawgeti(L, recipes, static_cast<lua_Integer>(recipe_index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int recipe = lua_gettop(L);
		lua_pushcfunction(L, l_native_mob_match_processing_recipe);
		lua_pushvalue(L, inputs);
		lua_pushvalue(L, recipe);
		lua_call(L, 2, 1);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		const int ingredient_names = lua_gettop(L);
		lua_createtable(L, static_cast<int>(lua_objlen(L, ingredient_names)), 0);
		const int ingredients = lua_gettop(L);
		bool stacks_valid = true;
		for (std::size_t index = 1, count = lua_objlen(L, ingredient_names);
				index <= count; ++index) {
			lua_rawgeti(L, ingredient_names, static_cast<lua_Integer>(index));
			if (lua_type(L, -1) != LUA_TSTRING ||
					!pushItemStack(L, lua_tostring(L, -1))) {
				stacks_valid = false;
				lua_pop(L, 1);
				break;
			}
			lua_remove(L, -2);
			lua_rawseti(L, ingredients, static_cast<lua_Integer>(index));
		}
		if (!stacks_valid) {
			lua_pop(L, 3);
			continue;
		}
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "get_craft_result");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 4);
			break;
		}
		lua_createtable(L, 0, 3);
		lua_pushliteral(L, "normal");
		lua_setfield(L, -2, "method");
		lua_getfield(L, recipe, "width");
		if (lua_isnumber(L, -1))
			lua_setfield(L, -2, "width");
		else {
			lua_pop(L, 1);
			lua_pushinteger(L, 0);
			lua_setfield(L, -2, "width");
		}
		lua_pushvalue(L, ingredients);
		lua_setfield(L, -2, "items");
		lua_call(L, 1, 2);
		const int craft_result = lua_gettop(L) - 1;
		const int decremented = lua_gettop(L);
		lua_getfield(L, decremented, "items");
		bool empty = lua_istable(L, -1);
		const int consumed_items = lua_gettop(L);
		for (std::size_t index = 1, count = lua_objlen(L, consumed_items);
				index <= count && empty; ++index) {
			lua_rawgeti(L, consumed_items, static_cast<lua_Integer>(index));
			ItemStack consumed;
			empty = readLuaItemStack(L, -1, itemdef, &consumed) && consumed.empty();
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		lua_getfield(L, craft_result, "item");
		ItemStack actual;
		const bool has_item = readLuaItemStack(L, -1, itemdef, &actual);
		lua_pop(L, 1);
		const bool no_replacements = !hasReplacements(L, craft_result);
		if (empty && has_item && no_replacements && actual.name == expected.name &&
				actual.count >= expected.count) {
			ItemStack expected_result = expected;
			expected_result.count = actual.count;
			if (expected_result.getItemString() == actual.getItemString()) {
				lua_createtable(L, 0, 3);
				const int result_recipe = lua_gettop(L);
				lua_pushvalue(L, inputs);
				lua_setfield(L, result_recipe, "inputs");
				const std::string output_value = actual.getItemString();
				lua_pushlstring(L, output_value.data(), output_value.size());
				lua_setfield(L, result_recipe, "output");
				lua_pushnil(L);
				std::string only_input;
				lua_Integer only_count = 0;
				while (lua_next(L, inputs)) {
					if (!only_input.empty()) {
						only_input.clear();
						lua_pop(L, 2);
						break;
					}
					only_input = lua_tostring(L, -2);
					only_count = lua_tointeger(L, -1);
					lua_pop(L, 1);
				}
				if (!only_input.empty()) {
					lua_pushlstring(L, only_input.data(), only_input.size());
					lua_setfield(L, result_recipe, "input");
					lua_pushinteger(L, only_count);
					lua_setfield(L, result_recipe, "count");
				}
				return 1;
			}
		}
		lua_settop(L, recipe);
		lua_pop(L, 1);
	}
	lua_settop(L, base);
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_queue_processing(lua_State *L)
{
	const int base = lua_gettop(L);
	auto fail = [&](const char *reason) {
		lua_settop(L, base);
		lua_pushnil(L);
		if (reason)
			lua_pushstring(L, reason);
		else
			lua_pushnil(L);
		return 2;
	};
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || !lua_istable(L, 4))
		return fail("invalid processing job");
	std::size_t actor_length = 0;
	const char *actor = lua_tolstring(L, 3, &actor_length);
	std::size_t output_length = 0;
	lua_getfield(L, 4, "output");
	const char *output = lua_type(L, -1) == LUA_TSTRING
								 ? lua_tolstring(L, -1, &output_length)
								 : nullptr;
	if (actor_length > 64 || !output)
		return fail("invalid processing job");
	const std::string requested_output(output, output_length);
	lua_pop(L, 1);

	auto callCore = [L](const char *name, int arguments, int results) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, name);
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_insert(L, lua_gettop(L) - arguments);
		lua_call(L, arguments, results);
		return true;
	};

	lua_pushvalue(L, 2);
	lua_pushliteral(L, "stockpile");
	if (!callCore("native_village_store_field", 2, 1))
		return fail("village storage unavailable");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1))
		return fail("unknown village");
	const int stockpile = lua_gettop(L);

	lua_getfield(L, 4, "inputs");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, 4, "input");
	}
	const int raw_inputs = lua_gettop(L);
	lua_getfield(L, 4, "count");
	lua_pushcfunction(L, l_native_mob_normalize_processing_inputs);
	lua_pushvalue(L, raw_inputs);
	lua_pushvalue(L, -3);
	lua_call(L, 2, 1);
	lua_replace(L, raw_inputs);
	lua_remove(L, raw_inputs + 1);
	const int inputs = raw_inputs;
	if (!lua_istable(L, inputs))
		return fail("invalid processing job");

	lua_getfield(L, 1, "find_processing_recipe");
	if (!lua_isfunction(L, -1))
		return fail("unavailable recipe");
	lua_pushvalue(L, inputs);
	lua_pushlstring(L, requested_output.data(), requested_output.size());
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1))
		return fail("unavailable recipe");
	const int allowed = lua_gettop(L);
	lua_getfield(L, allowed, "output");
	if (lua_type(L, -1) != LUA_TSTRING)
		return fail("unavailable recipe");
	ItemStack requested_stack, allowed_stack;
	try {
		IItemDefManager *itemdef = getGameDef(L)->idef();
		requested_stack.deSerialize(requested_output, itemdef);
		allowed_stack.deSerialize(lua_tostring(L, -1), itemdef);
	} catch (const SerializationError &) {
		return fail("unavailable recipe");
	}
	lua_pop(L, 1);
	if (requested_stack.getItemString() != allowed_stack.getItemString())
		return fail("unavailable recipe");
	const std::string normalized_output = allowed_stack.getItemString();

	lua_pushvalue(L, 2);
	lua_createtable(L, 2, 0);
	lua_pushliteral(L, "kind");
	lua_rawseti(L, -2, 1);
	lua_pushliteral(L, "output");
	lua_rawseti(L, -2, 2);
	if (!callCore("native_village_store_jobs", 2, 1))
		lua_pushnil(L);
	if (lua_istable(L, -1)) {
		const int jobs = lua_gettop(L);
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			const int job = lua_gettop(L);
			lua_getfield(L, job, "kind");
			const bool process = lua_type(L, -1) == LUA_TSTRING &&
								 std::string_view(lua_tostring(L, -1)) == "process";
			lua_pop(L, 1);
			lua_getfield(L, job, "output");
			const bool duplicate =
					process && lua_type(L, -1) == LUA_TSTRING &&
					std::string_view(lua_tostring(L, -1)) == normalized_output;
			lua_pop(L, 2);
			if (duplicate)
				return fail(nullptr);
		}
	}
	lua_pop(L, 1); // Jobs.

	lua_getfield(L, 1, "find_standing");
	if (!lua_isfunction(L, -1))
		return fail("stockpile inaccessible");
	lua_pushvalue(L, stockpile);
	lua_pushvalue(L, 3);
	lua_call(L, 2, 1);
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1))
		return fail("stockpile inaccessible");
	const int standing = lua_gettop(L);

	std::string only_input;
	lua_Integer only_count = 0;
	lua_pushnil(L);
	while (lua_next(L, inputs)) {
		if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TNUMBER)
			return fail("invalid processing job");
		if (!only_input.empty()) {
			only_input.clear();
			lua_pop(L, 2);
			break;
		}
		only_input = lua_tostring(L, -2);
		only_count = lua_tointeger(L, -1);
		lua_pop(L, 1);
	}
	lua_pushvalue(L, 2);
	lua_createtable(L, 0, 9);
	const int job = lua_gettop(L);
	lua_pushliteral(L, "process");
	lua_setfield(L, job, "kind");
	lua_pushvalue(L, standing);
	lua_setfield(L, job, "target");
	lua_pushvalue(L, 3);
	lua_setfield(L, job, "actor");
	lua_pushvalue(L, inputs);
	lua_setfield(L, job, "inputs");
	lua_pushlstring(L, normalized_output.data(), normalized_output.size());
	lua_setfield(L, job, "output");
	if (!only_input.empty()) {
		lua_pushlstring(L, only_input.data(), only_input.size());
		lua_setfield(L, job, "input");
		lua_pushinteger(L, only_count);
		lua_setfield(L, job, "input_count");
	}
	lua_pushliteral(L, "farmer");
	lua_setfield(L, job, "role");
	lua_pushinteger(L, 65);
	lua_setfield(L, job, "priority");
	lua_pushnumber(L, 1);
	lua_setfield(L, job, "reach");
	if (!callCore("native_village_store_append_job", 2, 1))
		return fail("village storage unavailable");
	return 1;
}

int ModApiFmMob::l_native_mob_plan_processing_slots(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	IItemDefManager *itemdef = getGameDef(L)->idef();
	ItemStack output;
	try {
		output.deSerialize(lua_tostring(L, 4), itemdef);
	} catch (const SerializationError &) {
		lua_pushnil(L);
		return 1;
	}
	if (output.empty()) {
		lua_pushnil(L);
		return 1;
	}
	const int slots = 1;
	const int locks = 2;
	const int remaining = 3;
	lua_pushnil(L);
	while (lua_next(L, remaining)) {
		if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TNUMBER ||
				!std::isfinite(lua_tonumber(L, -1)) ||
				std::floor(lua_tonumber(L, -1)) != lua_tonumber(L, -1) ||
				lua_tonumber(L, -1) < 1 || lua_tonumber(L, -1) > 20) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		lua_pop(L, 1);
	}
	const std::size_t count = lua_objlen(L, slots);
	std::vector<std::string> before(count + 1), projected(count + 1);
	std::vector<bool> locked(count + 1, false);
	std::map<std::string, lua_Integer> need;
	lua_pushnil(L);
	while (lua_next(L, remaining)) {
		need.emplace(lua_tostring(L, -2), lua_tointeger(L, -1));
		lua_pop(L, 1);
	}
	std::map<std::string, lua_Integer> left = need;
	std::map<std::size_t, std::string> after;
	for (std::size_t index = 1; index <= count; ++index) {
		lua_rawgeti(L, slots, static_cast<lua_Integer>(index));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		before[index] = lua_tostring(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
		locked[index] = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		projected[index] = before[index];
		if (locked[index])
			continue;
		ItemStack stack;
		try {
			stack.deSerialize(before[index], itemdef);
		} catch (const SerializationError &) {
			lua_pushnil(L);
			return 1;
		}
		auto found = left.find(stack.name);
		if (found == left.end() || found->second <= 0 || stack.empty())
			continue;
		const u16 taken =
				static_cast<u16>(std::min<lua_Integer>(found->second, stack.count));
		stack.takeItem(taken);
		found->second -= taken;
		projected[index] = stack.getItemString();
		after[index] = projected[index];
	}
	for (const auto &[name, amount] : left) {
		if (amount > 0) {
			lua_pushnil(L);
			return 1;
		}
	}
	std::size_t destination = 0;
	ItemStack result;
	for (std::size_t index = 1; index <= count; ++index) {
		if (locked[index])
			continue;
		ItemStack stack;
		try {
			stack.deSerialize(projected[index], itemdef);
		} catch (const SerializationError &) {
			lua_pushnil(L);
			return 1;
		}
		ItemStack leftover;
		if (!stack.itemFits(output, &leftover, itemdef))
			continue;
		result = stack;
		result.addItem(output, itemdef);
		destination = index;
		break;
	}
	if (destination == 0) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, 2);
	const int plan = lua_gettop(L);
	lua_createtable(L, 0, static_cast<int>(after.size()));
	const int operations = lua_gettop(L);
	for (const auto &[index, value] : after) {
		lua_createtable(L, 0, 2);
		lua_pushlstring(L, before[index].data(), before[index].size());
		lua_setfield(L, -2, "before");
		lua_pushlstring(L, value.data(), value.size());
		lua_setfield(L, -2, "after");
		lua_rawseti(L, operations, static_cast<lua_Integer>(index));
	}
	lua_setfield(L, plan, "slots");
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, static_cast<lua_Integer>(destination));
	lua_setfield(L, -2, "index");
	lua_pushlstring(L, projected[destination].data(), projected[destination].size());
	lua_setfield(L, -2, "before");
	const std::string after_output = result.getItemString();
	lua_pushlstring(L, after_output.data(), after_output.size());
	lua_setfield(L, -2, "after");
	lua_setfield(L, plan, "output_slot");
	lua_pushvalue(L, plan);
	return 1;
}

int ModApiFmMob::l_native_mob_processing_journal_state(lua_State *L)
{
	bool unchanged = false;
	bool committed = false;
	if (lua_istable(L, 1) && lua_istable(L, 2) && lua_istable(L, 3)) {
		lua_getfield(L, 3, "index");
		const lua_Number number = lua_tonumber(L, -1);
		const bool valid_index = lua_type(L, -1) == LUA_TNUMBER &&
								 std::isfinite(number) && std::floor(number) == number &&
								 number >= 1 && number <= lua_objlen(L, 1);
		const lua_Integer destination = valid_index ? lua_tointeger(L, -1) : 0;
		lua_pop(L, 1);
		lua_getfield(L, 3, "before");
		const bool before_valid = lua_type(L, -1) == LUA_TSTRING;
		const std::string output_before = before_valid ? lua_tostring(L, -1) : "";
		lua_pop(L, 1);
		lua_getfield(L, 3, "after");
		const bool after_valid = lua_type(L, -1) == LUA_TSTRING;
		const std::string output_after = after_valid ? lua_tostring(L, -1) : "";
		lua_pop(L, 1);
		if (valid_index && before_valid && after_valid) {
			unchanged = true;
			committed = true;
			std::string destination_before = output_before;
			lua_pushnil(L);
			while (lua_next(L, 2)) {
				const lua_Number slot_number = lua_tonumber(L, -2);
				const bool slot_valid =
						lua_type(L, -2) == LUA_TNUMBER && std::isfinite(slot_number) &&
						std::floor(slot_number) == slot_number && slot_number >= 1 &&
						slot_number <= lua_objlen(L, 1) && lua_istable(L, -1);
				if (!slot_valid) {
					unchanged = committed = false;
					lua_pop(L, 1);
					continue;
				}
				const lua_Integer slot = static_cast<lua_Integer>(slot_number);
				const int operation = lua_gettop(L);
				lua_getfield(L, operation, "before");
				const bool has_before = lua_type(L, -1) == LUA_TSTRING;
				const std::string before = has_before ? lua_tostring(L, -1) : "";
				lua_pop(L, 1);
				lua_getfield(L, operation, "after");
				const bool has_after = lua_type(L, -1) == LUA_TSTRING;
				const std::string after = has_after ? lua_tostring(L, -1) : "";
				lua_pop(L, 1);
				lua_rawgeti(L, 1, slot);
				const bool is_string = lua_type(L, -1) == LUA_TSTRING;
				const std::string current = is_string ? lua_tostring(L, -1) : "";
				lua_pop(L, 1);
				if (!has_before || !has_after || !is_string) {
					unchanged = committed = false;
				} else {
					unchanged = unchanged && current == before;
					committed = committed &&
								current == (slot == destination ? output_after : after);
					if (slot == destination)
						destination_before = before;
				}
				lua_pop(L, 1);
			}
			lua_rawgeti(L, 1, destination);
			const bool destination_string = lua_type(L, -1) == LUA_TSTRING;
			const std::string current = destination_string ? lua_tostring(L, -1) : "";
			lua_pop(L, 1);
			unchanged = unchanged && destination_string && current == destination_before;
			committed = committed && destination_string && current == output_after;
		}
	}
	lua_pushboolean(L, unchanged);
	lua_pushboolean(L, committed);
	return 2;
}

int ModApiFmMob::l_native_mob_processing_conflicts_with_build(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int api = 1;
	const int job = 2;
	const int village_id = 3;
	lua_getfield(L, job, "kind");
	const bool process = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "process";
	lua_pop(L, 1);
	lua_getfield(L, job, "inputs");
	const bool has_inputs = lua_istable(L, -1);
	lua_pop(L, 1);
	if (!process || !has_inputs) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 32, "processing build-conflict stack");
	const int base = lua_gettop(L);
	const auto callApi = [L, api](const char *name, int arguments, int results) {
		lua_getfield(L, api, name);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, arguments + 1);
			return false;
		}
		lua_insert(L, lua_gettop(L) - arguments);
		lua_call(L, arguments, results);
		return true;
	};

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_fields");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_createtable(L, 3, 0);
		for (const char *field : {"residents", "setup_actor", "building_wood"}) {
			lua_pushstring(L, field);
			lua_rawseti(L, -2, lua_objlen(L, -2) + 1);
		}
		lua_call(L, 2, 1);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, api, "_load");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, village_id);
			lua_call(L, 1, 1);
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	}
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const int village = lua_gettop(L);
	lua_getfield(L, village, "setup_actor");
	const int actor = lua_gettop(L);

	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	if (!callApi("get_stockpile", 2, 1))
		lua_newtable(L);
	const int stock = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	if (!callApi("get_stockpile_slot_locks", 2, 1))
		lua_newtable(L);
	const int locks = lua_gettop(L);
	std::map<std::string, lua_Integer> available;
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	if (lua_istable(L, stock)) {
		const std::size_t count = lua_objlen(L, stock);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
			const bool locked = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (locked)
				continue;
			lua_rawgeti(L, stock, static_cast<lua_Integer>(index));
			if (lua_type(L, -1) == LUA_TSTRING) {
				ItemStack stack;
				try {
					stack.deSerialize(lua_tostring(L, -1), itemdef);
				} catch (const SerializationError &) {
					stack.clear();
				}
				if (!stack.empty())
					available[stack.name] += stack.count;
			}
			lua_pop(L, 1);
		}
	}

	lua_pushvalue(L, village_id);
	if (!callApi("get_build_bill", 1, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const int bills = lua_gettop(L);
	for (std::size_t bill_index = 1, bill_count = lua_objlen(L, bills);
			bill_index <= bill_count; ++bill_index) {
		lua_rawgeti(L, bills, static_cast<lua_Integer>(bill_index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int bill = lua_gettop(L);
		lua_getfield(L, bill, "actor");
		const bool actor_matches = lua_equal(L, -1, actor);
		lua_pop(L, 1);
		if (!actor_matches) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushnil(L);
		while (lua_next(L, bill)) {
			const int iteration_top = lua_gettop(L);
			const bool output_key = lua_type(L, -2) == LUA_TSTRING &&
									std::string_view(lua_tostring(L, -2)) != "actor" &&
									std::string_view(lua_tostring(L, -2)) != "project";
			const bool positive =
					lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) > 0;
			bool conflict = false;
			if (output_key && positive) {
				const std::string output(lua_tostring(L, -2));
				lua_pushvalue(L, village_id);
				lua_pushvalue(L, actor);
				lua_pushlstring(L, output.data(), output.size());
				const bool slot_api = callApi("find_unreserved_stockpile_slot", 3, 1);
				const bool already_stocked = slot_api && !lua_isnil(L, -1);
				if (slot_api)
					lua_pop(L, 1);
				if (slot_api && !already_stocked) {
					lua_getfield(L, api, "tool_recipe_options");
					if (lua_isfunction(L, -1)) {
						lua_pushlstring(L, output.data(), output.size());
						lua_pushvalue(L, village);
						lua_call(L, 2, 1);
						if (lua_istable(L, -1)) {
							const int recipes = lua_gettop(L);
							for (std::size_t recipe_index = 1,
											 recipe_count = lua_objlen(L, recipes);
									recipe_index <= recipe_count; ++recipe_index) {
								lua_rawgeti(L, recipes,
										static_cast<lua_Integer>(recipe_index));
								if (!lua_istable(L, -1)) {
									lua_pop(L, 1);
									continue;
								}
								const int inputs = lua_gettop(L);
								bool partial = false;
								lua_pushnil(L);
								while (lua_next(L, inputs)) {
									if (lua_type(L, -2) == LUA_TSTRING &&
											lua_isnumber(L, -1)) {
										const std::string input(lua_tostring(L, -2));
										const lua_Integer required = lua_tointeger(L, -1);
										const lua_Integer have = available[input];
										if (have > 0 && have < required) {
											partial = true;
											lua_getfield(L, job, "inputs");
											lua_getfield(L, -1, input.c_str());
											conflict = lua_isnumber(L, -1) &&
													   lua_tonumber(L, -1) > 0;
											lua_pop(L, 2);
										}
									}
									lua_pop(L, 1);
									if (conflict) {
										lua_pop(L, 1); // Iteration key left by lua_next.
										break;
									}
								}
								lua_pop(L, 1); // Input table.
								if (conflict)
									break;
								if (partial)
									break;
							}
						}
						lua_pop(L, 1); // Recipe options or nil.
					} else {
						lua_pop(L, 1);
					}
				}
			}
			lua_settop(L, iteration_top);
			if (conflict) {
				lua_pushboolean(L, true);
				return 1;
			}
			lua_pop(L, 1); // Current bill value; retain key for lua_next.
		}
		lua_pop(L, 1); // Bill.
	}
	lua_settop(L, base);
	lua_pushboolean(L, false);
	return 1;
}
