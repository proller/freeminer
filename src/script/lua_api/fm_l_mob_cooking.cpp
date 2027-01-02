// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <array>
#include <string>
#include <string_view>

namespace
{
constexpr std::array<const char *, 3> furnace_lists = {"src", "fuel", "dst"};

int furnaceListSize(const char *list)
{
	return std::string(list) == "dst" ? 4 : 1;
}

bool inventoryStackString(
		lua_State *L, int inventory, const char *list, int index, std::string *value)
{
	const int base = lua_gettop(L);
	lua_getfield(L, inventory, "get_stack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, inventory);
	lua_pushstring(L, list);
	lua_pushinteger(L, index);
	lua_call(L, 3, 1);
	lua_getfield(L, -1, "to_string");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, -2);
	lua_call(L, 1, 1);
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return false;
	}
	*value = lua_tostring(L, -1);
	lua_settop(L, base);
	return true;
}

bool pushInventoryState(lua_State *L, int inventory)
{
	lua_createtable(L, 0, static_cast<int>(furnace_lists.size()));
	const int state = lua_gettop(L);
	for (const char *list : furnace_lists) {
		const int count = furnaceListSize(list);
		lua_createtable(L, count, 0);
		const int stacks = lua_gettop(L);
		for (int index = 1; index <= count; ++index) {
			std::string value;
			if (!inventoryStackString(L, inventory, list, index, &value)) {
				lua_pop(L, 1);
				return false;
			}
			lua_pushlstring(L, value.data(), value.size());
			lua_rawseti(L, stacks, index);
		}
		lua_setfield(L, state, list);
	}
	return true;
}

bool inventoryMatchesState(lua_State *L, int inventory, int expected)
{
	for (const char *list : furnace_lists) {
		lua_getfield(L, expected, list);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		const int stacks = lua_gettop(L);
		for (int index = 1; index <= furnaceListSize(list); ++index) {
			lua_rawgeti(L, stacks, index);
			if (lua_type(L, -1) != LUA_TSTRING) {
				lua_pop(L, 2);
				return false;
			}
			const std::string wanted = lua_tostring(L, -1);
			lua_pop(L, 1);
			std::string current;
			if (!inventoryStackString(L, inventory, list, index, &current) ||
					current != wanted) {
				lua_pop(L, 1);
				return false;
			}
		}
		lua_pop(L, 1);
	}
	return true;
}

bool pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	return lua_isfunction(L, -1);
}

bool callCore(lua_State *L, const char *name, int arguments, int results)
{
	if (!pushCoreFunction(L, name)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

bool writeInventoryStack(lua_State *L, int inventory, const char *list, int index,
		const std::string &value)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushlstring(L, value.data(), value.size());
	lua_call(L, 1, 1);
	const int stack = lua_gettop(L);
	lua_getfield(L, inventory, "set_stack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, inventory);
	lua_pushstring(L, list);
	lua_pushinteger(L, index);
	lua_pushvalue(L, stack);
	lua_call(L, 4, 0);
	lua_settop(L, base);
	return true;
}

bool fieldString(lua_State *L, int table, const char *field, std::string *value)
{
	lua_getfield(L, table, field);
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		return false;
	}
	*value = lua_tostring(L, -1);
	lua_pop(L, 1);
	return true;
}

bool residentCarryEmpty(lua_State *L, int resident)
{
	lua_getfield(L, resident, "carried");
	const bool empty = lua_isnil(L, -1) ||
					   (lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
	lua_pop(L, 1);
	return empty;
}

bool pendingListValid(lua_State *L, int pending)
{
	lua_getfield(L, pending, "list");
	const bool valid = lua_type(L, -1) == LUA_TSTRING &&
					   (std::string_view(lua_tostring(L, -1)) == "src" ||
							   std::string_view(lua_tostring(L, -1)) == "fuel" ||
							   std::string_view(lua_tostring(L, -1)) == "dst");
	lua_pop(L, 1);
	return valid;
}

bool callApi(lua_State *L, int api, const char *name, int arguments, int results)
{
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

void pushBoolean(lua_State *L, bool value)
{
	lua_pushboolean(L, value);
}
} // namespace

int ModApiFmMob::l_native_mob_furnace_inventory_state(lua_State *L)
{
	if (!lua_istable(L, 1) && !lua_isuserdata(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checkstack(L, 16, "furnace inventory snapshot stack");
	if (!pushInventoryState(L, 1))
		lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_furnace_state_matches(lua_State *L)
{
	if ((!lua_istable(L, 1) && !lua_isuserdata(L, 1)) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, inventoryMatchesState(L, 1, 2));
	return 1;
}

int ModApiFmMob::l_native_mob_furnace_outputs_empty(lua_State *L)
{
	if (!lua_istable(L, 1) && !lua_isuserdata(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	for (int index = 1; index <= furnaceListSize("dst"); ++index) {
		std::string value;
		if (!inventoryStackString(L, 1, "dst", index, &value) || !value.empty()) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_furnace_single_output(lua_State *L)
{
	if ((!lua_istable(L, 1) && !lua_isuserdata(L, 1)) || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string expected = lua_tostring(L, 2);
	for (int index = 1; index <= furnaceListSize("dst"); ++index) {
		std::string value;
		if (!inventoryStackString(L, 1, "dst", index, &value) ||
				(index == 1 ? value != expected : !value.empty())) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_validate_cooking_recipe(lua_State *L)
{
	const int base = lua_gettop(L);
	const auto finish = [L, base](bool valid) {
		lua_settop(L, base);
		lua_pushboolean(L, valid);
		return 1;
	};
	if (!lua_istable(L, 1))
		return finish(false);
	luaL_checkstack(L, 24, "cooking recipe validation stack");
	std::string input, output;
	if (lua_type(L, 2) == LUA_TSTRING)
		input = lua_tostring(L, 2);
	else if (!fieldString(L, 1, "input", &input))
		return finish(false);
	if (!fieldString(L, 1, "output", &output))
		return finish(false);
	lua_getfield(L, 1, "cook_time");
	if (!lua_isnumber(L, -1)) {
		lua_pop(L, 1);
		return finish(false);
	}
	const lua_Number cook_time = lua_tonumber(L, -1);
	lua_pop(L, 1);

	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushlstring(L, input.data(), input.size());
	lua_call(L, 1, 1);
	const int ingredient = lua_gettop(L);
	lua_createtable(L, 1, 2);
	const int recipe = lua_gettop(L);
	lua_pushliteral(L, "cooking");
	lua_setfield(L, recipe, "method");
	lua_pushinteger(L, 1);
	lua_setfield(L, recipe, "width");
	lua_createtable(L, 1, 0);
	lua_pushvalue(L, ingredient);
	lua_rawseti(L, -2, 1);
	lua_setfield(L, recipe, "items");
	if (!pushCoreFunction(L, "get_craft_result"))
		return finish(false);
	lua_pushvalue(L, recipe);
	if (lua_pcall(L, 1, 2, 0) != 0)
		return finish(false);
	const int result = lua_gettop(L) - 1;
	const int after = lua_gettop(L);
	if (!lua_istable(L, result) || !lua_istable(L, after))
		return finish(false);

	lua_getfield(L, result, "item");
	const int cooked = lua_gettop(L);
	if (lua_isnil(L, cooked))
		return finish(false);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushlstring(L, output.data(), output.size());
	lua_call(L, 1, 1);
	const int expected = lua_gettop(L);
	lua_getfield(L, expected, "equals");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, expected);
	lua_pushvalue(L, cooked);
	lua_call(L, 2, 1);
	const bool output_matches = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!output_matches)
		return finish(false);
	lua_getfield(L, cooked, "get_count");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, cooked);
	lua_call(L, 1, 1);
	const bool one_item = lua_isnumber(L, -1) && lua_tointeger(L, -1) == 1;
	lua_pop(L, 1);
	if (!one_item)
		return finish(false);
	lua_getfield(L, result, "time");
	const bool time_matches = lua_isnumber(L, -1) && lua_tonumber(L, -1) == cook_time;
	lua_pop(L, 1);
	if (!time_matches)
		return finish(false);

	lua_getfield(L, result, "replacements");
	if (lua_istable(L, -1)) {
		lua_pushnil(L);
		const bool has_replacement = lua_next(L, -2) != 0;
		if (has_replacement)
			lua_pop(L, 2);
		lua_pop(L, 1);
		if (has_replacement)
			return finish(false);
	} else {
		const bool replacement_value = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (replacement_value)
			return finish(false);
	}

	lua_getfield(L, after, "items");
	if (!lua_istable(L, -1))
		return finish(false);
	lua_rawgeti(L, -1, 1);
	if (!lua_isnil(L, -1)) {
		const int leftover = lua_gettop(L);
		lua_getfield(L, leftover, "is_empty");
		if (!lua_isfunction(L, -1))
			return finish(false);
		lua_pushvalue(L, leftover);
		lua_call(L, 1, 1);
		const bool empty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!empty)
			return finish(false);
	}
	return finish(true);
}

int ModApiFmMob::l_native_mob_furnace_commit_cooked_product(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			(!lua_istable(L, 4) && !lua_isuserdata(L, 4)) ||
			lua_type(L, 5) != LUA_TSTRING || lua_type(L, 6) != LUA_TSTRING ||
			lua_type(L, 7) != LUA_TSTRING) {
		pushBoolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 32, "cooking output commit stack");
	const int base = lua_gettop(L);
	if (!residentCarryEmpty(L, 3)) {
		pushBoolean(L, false);
		return 1;
	}
	const std::string output = lua_tostring(L, 6);
	const std::string remaining_fuel = lua_tostring(L, 7);
	std::string first_output;
	if (!inventoryStackString(L, 4, "dst", 1, &first_output) || first_output != output) {
		pushBoolean(L, false);
		return 1;
	}
	for (int index = 2; index <= furnaceListSize("dst"); ++index) {
		std::string value;
		if (!inventoryStackString(L, 4, "dst", index, &value) || !value.empty()) {
			pushBoolean(L, false);
			return 1;
		}
	}
	if (!pushInventoryState(L, 4)) {
		pushBoolean(L, false);
		return 1;
	}
	const int expected = lua_gettop(L);
	lua_createtable(L, 0, 6);
	const int pending = lua_gettop(L);
	lua_pushliteral(L, "dst");
	lua_setfield(L, pending, "list");
	lua_pushlstring(L, output.data(), output.size());
	lua_setfield(L, pending, "before");
	lua_pushliteral(L, "");
	lua_setfield(L, pending, "after");
	lua_pushliteral(L, "");
	lua_setfield(L, pending, "carry_before");
	lua_pushlstring(L, output.data(), output.size());
	lua_setfield(L, pending, "carry_after");
	lua_pushvalue(L, expected);
	lua_setfield(L, pending, "expected");

	lua_createtable(L, 0, static_cast<int>(furnace_lists.size()));
	const int return_state = lua_gettop(L);
	for (const char *name : furnace_lists) {
		lua_getfield(L, expected, name);
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			pushBoolean(L, false);
			return 1;
		}
		const int source = lua_gettop(L);
		const int count = furnaceListSize(name);
		lua_createtable(L, count, 0);
		const int copy = lua_gettop(L);
		for (int index = 1; index <= count; ++index) {
			if (index == 1 && std::string_view(name) == "dst") {
				lua_pushliteral(L, "");
			} else {
				lua_rawgeti(L, source, index);
			}
			lua_rawseti(L, copy, index);
		}
		lua_setfield(L, return_state, name);
		lua_pop(L, 1);
	}

	lua_pushvalue(L, pending);
	lua_setfield(L, 2, "pending");
	lua_getfield(L, 1, "id");
	lua_getfield(L, 2, "id");
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, pending);
	lua_setfield(L, -2, "pending");
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1)) {
		lua_pushnil(L);
		lua_setfield(L, 2, "pending");
		lua_settop(L, base);
		pushBoolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	if (!residentCarryEmpty(L, 3) || !inventoryMatchesState(L, 4, expected) ||
			!inventoryStackString(L, 4, "dst", 1, &first_output) ||
			first_output != output) {
		pushBoolean(L, false);
		return 1;
	}
	lua_pushvalue(L, return_state);
	lua_setfield(L, 2, "return_fuel_state");
	if (remaining_fuel.empty()) {
		lua_pushnil(L);
		lua_setfield(L, 2, "return_fuel");
	} else {
		lua_pushlstring(L, remaining_fuel.data(), remaining_fuel.size());
		lua_setfield(L, 2, "return_fuel");
	}
	lua_getfield(L, 1, "id");
	lua_getfield(L, 2, "id");
	lua_createtable(L, 0, 3);
	lua_pushvalue(L, pending);
	lua_setfield(L, -2, "pending");
	if (remaining_fuel.empty())
		lua_pushboolean(L, false);
	else
		lua_pushlstring(L, remaining_fuel.data(), remaining_fuel.size());
	lua_setfield(L, -2, "return_fuel");
	lua_pushvalue(L, return_state);
	lua_setfield(L, -2, "return_fuel_state");
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1)) {
		pushBoolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	if (!residentCarryEmpty(L, 3) || !inventoryMatchesState(L, 4, expected) ||
			!writeInventoryStack(L, 4, "dst", 1, "")) {
		pushBoolean(L, false);
		return 1;
	}
	std::string cleared;
	if (!inventoryStackString(L, 4, "dst", 1, &cleared) || !cleared.empty()) {
		pushBoolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 6);
	lua_pushvalue(L, -1);
	lua_setfield(L, 3, "carried");
	lua_pop(L, 1);
	lua_getfield(L, 1, "id");
	lua_pushvalue(L, 5);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, 6);
	lua_setfield(L, -2, "carried");
	const bool resident_saved =
			callCore(L, "native_village_store_set_resident_fields", 3, 1) &&
			lua_toboolean(L, -1);
	if (!resident_saved) {
		lua_pushliteral(L, "");
		lua_setfield(L, 3, "carried");
		lua_settop(L, base);
		pushBoolean(L, false);
		return 1;
	}
	lua_settop(L, base);
	pushBoolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_furnace_transfer_to_resident(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			(!lua_istable(L, 4) && !lua_isuserdata(L, 4)) ||
			lua_type(L, 5) != LUA_TSTRING || lua_type(L, 6) != LUA_TSTRING ||
			lua_type(L, 7) != LUA_TSTRING || !lua_istable(L, 8)) {
		pushBoolean(L, false);
		return 1;
	}
	const std::string list = lua_tostring(L, 6);
	if (list != "src" && list != "fuel" && list != "dst") {
		pushBoolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 28, "furnace resident transfer stack");
	const int base = lua_gettop(L);
	const std::string item = lua_tostring(L, 7);
	std::string current;
	if (!residentCarryEmpty(L, 3) || !inventoryMatchesState(L, 4, 8) ||
			!inventoryStackString(L, 4, list.c_str(), 1, &current) || current != item ||
			!pushInventoryState(L, 4)) {
		pushBoolean(L, false);
		return 1;
	}
	const int expected = lua_gettop(L);
	lua_createtable(L, 0, 6);
	const int pending = lua_gettop(L);
	lua_pushvalue(L, 6);
	lua_setfield(L, pending, "list");
	lua_pushlstring(L, item.data(), item.size());
	lua_setfield(L, pending, "before");
	lua_pushliteral(L, "");
	lua_setfield(L, pending, "after");
	lua_pushliteral(L, "");
	lua_setfield(L, pending, "carry_before");
	lua_pushlstring(L, item.data(), item.size());
	lua_setfield(L, pending, "carry_after");
	lua_pushvalue(L, expected);
	lua_setfield(L, pending, "expected");
	lua_pushvalue(L, pending);
	lua_setfield(L, 2, "pending");
	lua_getfield(L, 1, "id");
	lua_getfield(L, 2, "id");
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, pending);
	lua_setfield(L, -2, "pending");
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1)) {
		lua_pushnil(L);
		lua_setfield(L, 2, "pending");
		lua_settop(L, base);
		pushBoolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	if (!residentCarryEmpty(L, 3) || !inventoryMatchesState(L, 4, expected) ||
			!inventoryStackString(L, 4, list.c_str(), 1, &current) || current != item ||
			!writeInventoryStack(L, 4, list.c_str(), 1, "")) {
		pushBoolean(L, false);
		return 1;
	}
	if (!inventoryStackString(L, 4, list.c_str(), 1, &current) || !current.empty()) {
		pushBoolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 7);
	lua_pushvalue(L, -1);
	lua_setfield(L, 3, "carried");
	lua_pop(L, 1);
	lua_getfield(L, 1, "id");
	lua_pushvalue(L, 5);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, 7);
	lua_setfield(L, -2, "carried");
	const bool resident_saved =
			callCore(L, "native_village_store_set_resident_fields", 3, 1) &&
			lua_toboolean(L, -1);
	if (!resident_saved) {
		lua_pushliteral(L, "");
		lua_setfield(L, 3, "carried");
		lua_settop(L, base);
		pushBoolean(L, false);
		return 1;
	}
	lua_settop(L, base);
	pushBoolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_cooking_job_completed(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING) {
		pushBoolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	const auto finish = [L, base](bool accepted) {
		lua_settop(L, base);
		lua_pushboolean(L, accepted);
		return 1;
	};
	lua_getfield(L, 3, "kind");
	const bool is_cook = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "cook";
	lua_pop(L, 1);
	lua_getfield(L, 3, "return_fuel");
	const bool has_fuel = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!is_cook || !has_fuel)
		return finish(true);
	std::string fuel;
	if (!fieldString(L, 3, "return_fuel", &fuel) || fuel.empty())
		return finish(false);
	lua_getfield(L, 3, "return_fuel_state");
	const bool state_valid = lua_istable(L, -1);
	lua_pop(L, 1);
	if (!state_valid)
		return finish(false);

	auto pushApiFunction = [L](int api, const char *name) {
		lua_getfield(L, api, name);
		return lua_isfunction(L, -1);
	};
	auto copyValue = [L, &pushApiFunction](int api, int value) {
		if (value < 0 && value > LUA_REGISTRYINDEX)
			value = lua_gettop(L) + value + 1;
		if (!pushApiFunction(api, "_copy")) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushvalue(L, value);
		lua_call(L, 1, 1);
		return true;
	};
	auto samePosition = [L](int first, int second) {
		if (!lua_istable(L, first) || !lua_istable(L, second))
			return false;
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, first, axis);
			lua_getfield(L, second, axis);
			const bool same = lua_isnumber(L, -2) && lua_isnumber(L, -1) &&
							  lua_tonumber(L, -2) == lua_tonumber(L, -1);
			lua_pop(L, 2);
			if (!same)
				return false;
		}
		return true;
	};
	auto fieldsEqual = [L](int first, const char *first_field, int second,
							   const char *second_field) {
		lua_getfield(L, first, first_field);
		lua_getfield(L, second, second_field);
		const bool same = lua_equal(L, -2, -1) != 0;
		lua_pop(L, 2);
		return same;
	};
	auto fieldMatchesValue = [L](int table, const char *field, int value) {
		lua_getfield(L, table, field);
		const bool same = lua_equal(L, -1, value) != 0;
		lua_pop(L, 1);
		return same;
	};

	lua_getfield(L, 1, "get_default_furnace");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_getfield(L, 2, "id");
	lua_call(L, 1, 2);
	const int site = lua_gettop(L) - 1;
	if (!lua_istable(L, site) || !fieldsEqual(site, "actor", 3, "actor"))
		return finish(false);
	lua_getfield(L, site, "pos");
	const int site_position = lua_gettop(L);
	lua_getfield(L, 3, "work_pos");
	const int work_position = lua_gettop(L);
	const bool position_matches = samePosition(site_position, work_position);
	lua_pop(L, 2);
	if (!position_matches)
		return finish(false);

	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushlstring(L, fuel.data(), fuel.size());
	lua_call(L, 1, 1);
	const int fuel_stack = lua_gettop(L);
	lua_getfield(L, fuel_stack, "get_count");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, fuel_stack);
	lua_call(L, 1, 1);
	const bool single_fuel = lua_isnumber(L, -1) && lua_tointeger(L, -1) == 1;
	lua_pop(L, 1);
	if (!single_fuel)
		return finish(false);

	lua_getfield(L, 1, "_choose_default_fuel");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_createtable(L, 1, 0);
	lua_pushlstring(L, fuel.data(), fuel.size());
	lua_rawseti(L, -2, 1);
	lua_createtable(L, 0, 0);
	lua_pushnil(L);
	lua_getfield(L, 3, "cook_time");
	lua_call(L, 4, 3);
	const bool approved = !lua_isnil(L, -3);
	lua_pop(L, 3);
	if (!approved)
		return finish(false);

	lua_getfield(L, 2, "jobs");
	if (!lua_istable(L, -1))
		return finish(false);
	const int jobs = lua_gettop(L);
	const std::size_t job_count = lua_objlen(L, jobs);
	lua_getfield(L, 3, "id");
	const int source_job_id = lua_gettop(L);
	for (std::size_t index = 1; index <= job_count; ++index) {
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		const int queued = lua_gettop(L);
		if (lua_istable(L, queued)) {
			lua_getfield(L, queued, "kind");
			const bool is_return = lua_type(L, -1) == LUA_TSTRING &&
								   std::string_view(lua_tostring(L, -1)) == "return_fuel";
			lua_pop(L, 1);
			if (is_return) {
				lua_getfield(L, queued, "source_job_id");
				const bool already_linked = lua_equal(L, -1, source_job_id) != 0;
				const bool missing_link = lua_isnil(L, -1);
				lua_pop(L, 1);
				if (already_linked)
					return finish(true);
				if (missing_link && fieldMatchesValue(queued, "resident", 4) &&
						fieldsEqual(queued, "actor", 3, "actor") &&
						fieldsEqual(queued, "item", 3, "return_fuel")) {
					lua_getfield(L, queued, "work_pos");
					const int queued_position = lua_gettop(L);
					lua_getfield(L, 3, "work_pos");
					const int cook_position = lua_gettop(L);
					const bool same_work = samePosition(queued_position, cook_position);
					lua_pop(L, 2);
					if (!same_work)
						return finish(false);
					lua_pushvalue(L, source_job_id);
					lua_setfield(L, queued, "source_job_id");
					return finish(true);
				}
				return finish(false);
			}
		}
		lua_pop(L, 1);
	}

	int stock_target = 0;
	lua_getfield(L, 3, "stock_target");
	if (lua_istable(L, -1)) {
		const int source = lua_gettop(L);
		if (!copyValue(1, source))
			return finish(false);
		stock_target = lua_gettop(L);
	} else {
		lua_pop(L, 1);
		if (!pushApiFunction(1, "find_standing"))
			return finish(false);
		lua_getfield(L, 2, "stockpile");
		lua_getfield(L, 3, "actor");
		lua_call(L, 2, 1);
		if (!lua_istable(L, -1))
			return finish(false);
		const int source = lua_gettop(L);
		if (!copyValue(1, source))
			return finish(false);
		stock_target = lua_gettop(L);
	}

	lua_createtable(L, 0, 12);
	const int new_job = lua_gettop(L);
	lua_pushliteral(L, "return_fuel");
	lua_setfield(L, new_job, "kind");
	auto setCopiedField = [&](const char *field, int source) {
		if (!copyValue(1, source))
			return false;
		lua_setfield(L, new_job, field);
		return true;
	};
	lua_getfield(L, site, "standing");
	const int standing = lua_gettop(L);
	if (!setCopiedField("target", standing))
		return finish(false);
	lua_getfield(L, site, "pos");
	const int site_pos = lua_gettop(L);
	if (!setCopiedField("work_pos", site_pos))
		return finish(false);
	lua_getfield(L, site, "actor");
	lua_setfield(L, new_job, "actor");
	lua_pushliteral(L, "farmer");
	lua_setfield(L, new_job, "role");
	lua_pushinteger(L, 85);
	lua_setfield(L, new_job, "priority");
	lua_pushvalue(L, 4);
	lua_setfield(L, new_job, "resident");
	lua_pushlstring(L, fuel.data(), fuel.size());
	lua_setfield(L, new_job, "item");
	lua_getfield(L, 3, "return_fuel_state");
	const int fuel_state = lua_gettop(L);
	if (!setCopiedField("expected", fuel_state) ||
			!setCopiedField("stock_target", stock_target) ||
			!setCopiedField("source_job_id", source_job_id))
		return finish(false);
	if (!pushApiFunction(1, "append_job_saved"))
		return finish(false);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, new_job);
	lua_call(L, 2, 1);
	return finish(!lua_isnil(L, -1));
}

int ModApiFmMob::l_native_mob_pick_cooking_stock_item(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING || !lua_istable(L, 5) ||
			lua_type(L, 6) != LUA_TSTRING || lua_type(L, 7) != LUA_TSTRING ||
			!lua_istable(L, 8)) {
		lua_pushliteral(L, "retry");
		return 1;
	}
	luaL_checkstack(L, 24, "cooking stock pickup stack");
	const int base = lua_gettop(L);
	const auto retry = [L, base]() {
		lua_settop(L, base);
		lua_pushliteral(L, "retry");
		return 1;
	};
	const int api = 1, village = 2, job = 3, resident_id = 4, lease = 5, item_name = 6,
			  field = 7, fields = 8;
	auto pushReservation = [&]() {
		lua_getfield(L, village, "id");
		lua_pushvalue(L, resident_id);
		lua_getfield(L, lease, "job_id");
		lua_getfield(L, lease, "token");
		lua_getfield(L, job, "actor");
		if (!callApi(L, api, "get_stockpile_reservation", 5, 1)) {
			lua_settop(L, base);
			return false;
		}
		return true;
	};

	if (!pushReservation())
		return retry();
	int reservations = lua_gettop(L);
	if (!lua_istable(L, reservations)) {
		lua_pop(L, 1);
		lua_getfield(L, village, "id");
		lua_pushvalue(L, resident_id);
		lua_getfield(L, lease, "job_id");
		lua_getfield(L, lease, "token");
		lua_getfield(L, job, "actor");
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, item_name);
		lua_pushinteger(L, 1);
		lua_settable(L, -3);
		if (!callApi(L, api, "reserve_stockpile", 6, 1) || !lua_toboolean(L, -1))
			return retry();
		lua_pop(L, 1);
		if (!pushReservation())
			return retry();
		reservations = lua_gettop(L);
		if (!lua_istable(L, reservations))
			return retry();
	}

	std::string selected_stack;
	lua_Integer selected_slot = 0;
	lua_pushnil(L);
	while (lua_next(L, reservations) != 0) {
		const int key = lua_gettop(L) - 1;
		const int entry = lua_gettop(L);
		if (lua_istable(L, entry)) {
			lua_getfield(L, entry, "name");
			const bool name_matches = lua_equal(L, -1, item_name) != 0;
			lua_pop(L, 1);
			lua_getfield(L, entry, "count");
			const bool one_item = lua_isnumber(L, -1) && lua_tointeger(L, -1) == 1;
			lua_pop(L, 1);
			lua_getfield(L, entry, "stack");
			const bool has_stack = lua_type(L, -1) == LUA_TSTRING;
			if (name_matches && one_item && has_stack && lua_isnumber(L, key)) {
				const int encoded = lua_gettop(L);
				lua_getglobal(L, "ItemStack");
				if (!lua_isfunction(L, -1)) {
					lua_settop(L, entry);
					lua_pop(L, 2);
					return retry();
				}
				lua_pushvalue(L, encoded);
				lua_call(L, 1, 1);
				const int stack = lua_gettop(L);
				lua_getfield(L, stack, "set_count");
				if (!lua_isfunction(L, -1)) {
					lua_settop(L, entry);
					lua_pop(L, 2);
					return retry();
				}
				lua_pushvalue(L, stack);
				lua_pushinteger(L, 1);
				lua_call(L, 2, 0);
				lua_getfield(L, stack, "to_string");
				if (!lua_isfunction(L, -1)) {
					lua_settop(L, entry);
					lua_pop(L, 2);
					return retry();
				}
				lua_pushvalue(L, stack);
				lua_call(L, 1, 1);
				if (lua_type(L, -1) != LUA_TSTRING) {
					lua_settop(L, entry);
					lua_pop(L, 2);
					return retry();
				}
				selected_stack = lua_tostring(L, -1);
				selected_slot = lua_tointeger(L, key);
				lua_settop(L, reservations);
				break;
			}
		}
		lua_settop(L, key);
	}
	if (selected_slot <= 0 || selected_stack.empty())
		return retry();

	const std::string field_name = lua_tostring(L, field);
	lua_getfield(L, village, "id");
	lua_getfield(L, 3, "id");
	lua_createtable(L, 0, 1);
	lua_pushlstring(L, selected_stack.data(), selected_stack.size());
	lua_pushlstring(L, field_name.data(), field_name.size());
	lua_insert(L, -2);
	lua_settable(L, -3);
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1))
		return retry();
	lua_pop(L, 1);

	lua_getfield(L, village, "id");
	lua_pushvalue(L, resident_id);
	lua_getfield(L, lease, "job_id");
	lua_getfield(L, lease, "token");
	lua_getfield(L, job, "actor");
	lua_pushinteger(L, selected_slot);
	if (!callApi(L, api, "pickup_reserved_slot", 6, 1) || !lua_toboolean(L, -1))
		return retry();
	lua_pop(L, 1);

	lua_getfield(L, village, "id");
	lua_getfield(L, lease, "job_id");
	lua_pushvalue(L, fields);
	if (!callCore(L, "native_village_store_job_fields", 3, 1) || !lua_istable(L, -1))
		return retry();
	const int updated_job = lua_gettop(L);
	std::string stored_stack;
	if (!fieldString(L, updated_job, lua_tostring(L, field), &stored_stack) ||
			stored_stack != selected_stack)
		return retry();
	lua_getfield(L, village, "id");
	lua_pushvalue(L, resident_id);
	lua_getfield(L, lease, "job_id");
	lua_getfield(L, lease, "token");
	callApi(L, api, "release_stockpile", 4, 0);
	lua_pushliteral(L, "picked");
	lua_pushvalue(L, village);
	lua_pushvalue(L, updated_job);
	return 3;
}

int ModApiFmMob::l_native_mob_furnace_prepare_load(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			(!lua_istable(L, 4) && !lua_isuserdata(L, 4)) ||
			lua_type(L, 5) != LUA_TSTRING) {
		pushBoolean(L, false);
		return 1;
	}
	std::string carried;
	if (!fieldString(L, 3, "carried", &carried))
		carried.clear();
	if (!pushInventoryState(L, 4)) {
		pushBoolean(L, false);
		return 1;
	}
	const int state = lua_gettop(L);
	lua_createtable(L, 0, 6);
	const int pending = lua_gettop(L);
	lua_pushvalue(L, 5);
	lua_setfield(L, pending, "list");
	lua_pushliteral(L, "");
	lua_setfield(L, pending, "before");
	lua_pushlstring(L, carried.data(), carried.size());
	lua_setfield(L, pending, "after");
	lua_pushlstring(L, carried.data(), carried.size());
	lua_setfield(L, pending, "carry_before");
	lua_pushliteral(L, "");
	lua_setfield(L, pending, "carry_after");
	lua_pushvalue(L, state);
	lua_setfield(L, pending, "expected");
	lua_pushvalue(L, pending);
	lua_setfield(L, 2, "pending");
	lua_getfield(L, 1, "id");
	lua_getfield(L, 2, "id");
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, pending);
	lua_setfield(L, -2, "pending");
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1)) {
		lua_pushnil(L);
		lua_setfield(L, 2, "pending");
		pushBoolean(L, false);
		return 1;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_furnace_finish_load(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) ||
			(!lua_istable(L, 3) && !lua_isuserdata(L, 3)) ||
			lua_type(L, 4) != LUA_TSTRING) {
		pushBoolean(L, false);
		return 1;
	}
	lua_getfield(L, 1, "pending");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		pushBoolean(L, false);
		return 1;
	}
	const int pending = lua_gettop(L);
	std::string before, after, carry_before, list, actual;
	const bool valid = fieldString(L, pending, "before", &before) &&
					   fieldString(L, pending, "after", &after) &&
					   fieldString(L, pending, "carry_before", &carry_before) &&
					   fieldString(L, pending, "list", &list);
	if (!valid || list != lua_tostring(L, 4) ||
			!inventoryStackString(L, 3, list.c_str(), 1, &actual)) {
		pushBoolean(L, false);
		return 1;
	}
	std::string carried;
	if (!fieldString(L, 2, "carried", &carried))
		carried.clear();
	lua_getfield(L, pending, "expected");
	const bool state_matches =
			lua_istable(L, -1) && inventoryMatchesState(L, 3, lua_gettop(L));
	lua_pop(L, 1);
	if (actual != before || !state_matches || carried != carry_before ||
			!writeInventoryStack(L, 3, list.c_str(), 1, after)) {
		pushBoolean(L, false);
		return 1;
	}
	std::string written;
	const bool verified =
			inventoryStackString(L, 3, list.c_str(), 1, &written) && written == after;
	if (verified) {
		lua_pushliteral(L, "");
		lua_setfield(L, 2, "carried");
	}
	pushBoolean(L, verified);
	return 1;
}

int ModApiFmMob::l_native_mob_furnace_recover_pending(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			(!lua_istable(L, 4) && !lua_isuserdata(L, 4))) {
		lua_pushliteral(L, "conflict");
		return 1;
	}
	lua_getfield(L, 2, "pending");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "conflict");
		return 1;
	}
	const int pending = lua_gettop(L);
	std::string before, after, carry_before, carry_after;
	if (!pendingListValid(L, pending) || !fieldString(L, pending, "before", &before) ||
			!fieldString(L, pending, "after", &after) ||
			!fieldString(L, pending, "carry_before", &carry_before) ||
			!fieldString(L, pending, "carry_after", &carry_after)) {
		lua_pushliteral(L, "conflict");
		return 1;
	}
	lua_getfield(L, pending, "list");
	const std::string list = lua_tostring(L, -1);
	lua_pop(L, 1);
	std::string carried;
	if (!fieldString(L, 3, "carried", &carried))
		carried.clear();
	lua_getfield(L, pending, "expected");
	const int expected = lua_gettop(L);
	if (lua_istable(L, expected) && inventoryMatchesState(L, 4, expected) &&
			carried == carry_before) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_setfield(L, 2, "pending");
		const int base = lua_gettop(L);
		lua_getfield(L, 1, "id");
		lua_getfield(L, 2, "id");
		lua_createtable(L, 0, 1);
		lua_pushboolean(L, false);
		lua_setfield(L, -2, "pending");
		callCore(L, "native_village_store_set_job_fields", 3, 1);
		lua_settop(L, base);
		lua_pushliteral(L, "aborted");
		return 1;
	}
	if (!lua_istable(L, expected)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "conflict");
		return 1;
	}
	lua_createtable(L, 0, 3);
	const int after_state = lua_gettop(L);
	for (const char *name : furnace_lists) {
		lua_getfield(L, expected, name);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			lua_pushliteral(L, "conflict");
			return 1;
		}
		const int source = lua_gettop(L);
		const int size = furnaceListSize(name);
		lua_createtable(L, size, 0);
		const int destination = lua_gettop(L);
		for (int index = 1; index <= size; ++index) {
			lua_rawgeti(L, source, index);
			if (index == 1 && list == name) {
				lua_pop(L, 1);
				lua_pushlstring(L, after.data(), after.size());
			}
			lua_rawseti(L, destination, index);
		}
		lua_setfield(L, after_state, name);
		lua_pop(L, 1);
	}
	const bool committed =
			inventoryMatchesState(L, 4, after_state) && carried == carry_before;
	lua_pop(L, 2); // after state and expected state
	if (!committed) {
		lua_pushliteral(L, "conflict");
		return 1;
	}
	lua_pushlstring(L, carry_after.data(), carry_after.size());
	lua_pushvalue(L, -1);
	lua_setfield(L, 3, "carried");
	lua_pop(L, 1);
	lua_getfield(L, 1, "id");
	lua_getfield(L, 2, "resident");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	lua_createtable(L, 0, 1);
	lua_pushlstring(L, carry_after.data(), carry_after.size());
	lua_setfield(L, -2, "carried");
	const int resident_base = lua_gettop(L);
	callCore(L, "native_village_store_set_resident_fields", 3, 1);
	lua_settop(L, resident_base - 3);
	lua_pushnil(L);
	lua_setfield(L, 2, "pending");
	const int job_base = lua_gettop(L);
	lua_getfield(L, 1, "id");
	lua_getfield(L, 2, "id");
	lua_createtable(L, 0, 1);
	lua_pushboolean(L, false);
	lua_setfield(L, -2, "pending");
	callCore(L, "native_village_store_set_job_fields", 3, 1);
	lua_settop(L, job_base);
	lua_pushliteral(L, "committed");
	return 1;
}
