// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <string>
#include <string_view>

namespace
{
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

int apiUpvalue(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	return 1;
}

bool callItemMethod(lua_State *L, int stack, const char *method)
{
	lua_getfield(L, stack, method);
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, stack);
	lua_call(L, 1, 1);
	return true;
}

bool stackEmpty(lua_State *L, int stack)
{
	if (!lua_istable(L, stack) && !lua_isuserdata(L, stack))
		return false;
	if (!callItemMethod(L, stack, "is_empty"))
		return false;
	const bool empty = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return empty;
}

bool stackName(lua_State *L, int stack, std::string *name)
{
	if (!callItemMethod(L, stack, "get_name"))
		return false;
	const bool valid = lua_type(L, -1) == LUA_TSTRING;
	if (valid)
		*name = lua_tostring(L, -1);
	lua_pop(L, 1);
	return valid;
}

bool stackCount(lua_State *L, int stack, lua_Integer *count)
{
	if (!callItemMethod(L, stack, "get_count"))
		return false;
	const bool valid = lua_isnumber(L, -1);
	if (valid)
		*count = lua_tointeger(L, -1);
	lua_pop(L, 1);
	return valid;
}

bool validItemName(const std::string &name)
{
	const std::size_t separator = name.find(':');
	if (separator == std::string::npos || separator == 0 ||
			separator + 1 >= name.size() ||
			name.find(':', separator + 1) != std::string::npos)
		return false;
	for (std::size_t index = 0; index < name.size(); ++index) {
		if (index == separator)
			continue;
		const unsigned char value = static_cast<unsigned char>(name[index]);
		if (!((value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
					(value >= '0' && value <= '9') || value == '_' || value == '-'))
			return false;
	}
	return true;
}

bool itemStack(lua_State *L, int value)
{
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	return true;
}

bool emptyReplacements(lua_State *L, int result)
{
	lua_getfield(L, result, "replacements");
	if (lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1))) {
		lua_pop(L, 1);
		return true;
	}
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int replacements = lua_gettop(L);
	lua_pushnil(L);
	const bool empty = lua_next(L, replacements) == 0;
	if (!empty)
		lua_pop(L, 2);
	lua_pop(L, 1);
	return empty;
}

bool pushCraftResult(
		lua_State *L, const char *method, int item, int *result, int *remaining)
{
	lua_createtable(L, 1, 2);
	const int recipe = lua_gettop(L);
	lua_pushstring(L, method);
	lua_setfield(L, recipe, "method");
	lua_pushinteger(L, 1);
	lua_setfield(L, recipe, "width");
	lua_createtable(L, 1, 0);
	lua_pushvalue(L, item);
	lua_rawseti(L, -2, 1);
	lua_setfield(L, recipe, "items");
	if (!pushCoreFunction(L, "get_craft_result"))
		return false;
	lua_pushvalue(L, recipe);
	lua_call(L, 1, 2);
	*result = lua_gettop(L) - 1;
	*remaining = lua_gettop(L);
	return true;
}

bool craftTime(lua_State *L, int result, double minimum, double maximum, double *time)
{
	lua_getfield(L, result, "time");
	const bool valid = lua_isnumber(L, -1);
	if (valid) {
		const double value = lua_tonumber(L, -1);
		if (std::isfinite(value) && value >= minimum && value <= maximum) {
			*time = value;
			lua_pop(L, 1);
			return true;
		}
	}
	lua_pop(L, 1);
	return false;
}

bool replacementFreeRemaining(lua_State *L, int remaining)
{
	lua_getfield(L, remaining, "items");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_rawgeti(L, -1, 1);
	const bool empty = lua_isnil(L, -1) ||
					   (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) ||
					   stackEmpty(L, lua_gettop(L));
	lua_pop(L, 2);
	return empty;
}

void pushFailure(lua_State *L, int base, const char *reason)
{
	lua_settop(L, base);
	lua_pushnil(L);
	lua_pushstring(L, reason);
}

bool sameValue(lua_State *L, int first, int second)
{
	return lua_equal(L, first, second) != 0;
}
} // namespace

int ModApiFmMob::l_native_mob_register_furnace_api(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "villager API table expected");
	const auto install = [L](const char *name, lua_CFunction callback) {
		lua_pushvalue(L, 1);
		lua_pushcclosure(L, callback, 1);
		lua_setfield(L, 1, name);
	};
	install("inspect_default_furnace", l_native_mob_furnace_inspect_callback);
	install("set_default_furnace", l_native_mob_furnace_set_callback);
	install("get_default_furnace", l_native_mob_furnace_get_callback);
	install("_choose_default_fuel", l_native_mob_choose_default_fuel_callback);
	install("find_default_cooking_inputs",
			l_native_mob_find_default_cooking_inputs_callback);
	return 0;
}

int ModApiFmMob::l_native_mob_furnace_inspect(lua_State *L)
{
	luaL_checkstack(L, 24, "furnace inspection stack");
	const int base = lua_gettop(L);
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			(!lua_istable(L, 3) && !lua_isuserdata(L, 3)) ||
			lua_type(L, 4) != LUA_TSTRING) {
		pushFailure(L, base, "invalid furnace worksite");
		return 2;
	}
	const int api = 1, village_id = 2, position = 3, actor = 4;
	lua_pushvalue(L, village_id);
	if (!callApi(L, api, "get", 1, 1) || !lua_istable(L, -1)) {
		pushFailure(L, base, "invalid furnace worksite");
		return 2;
	}
	const int village = lua_gettop(L);
	lua_getfield(L, village, "setup_actor");
	const bool actor_matches = sameValue(L, -1, actor);
	lua_pop(L, 1);
	if (!actor_matches) {
		pushFailure(L, base, "invalid furnace worksite");
		return 2;
	}
	lua_pushvalue(L, position);
	if (!callApi(L, api, "is_safe_node_position", 1, 1) || !lua_toboolean(L, -1)) {
		pushFailure(L, base, "invalid furnace worksite");
		return 2;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, village);
	lua_pushvalue(L, position);
	if (!callApi(L, api, "inside_village", 2, 1) || !lua_toboolean(L, -1)) {
		pushFailure(L, base, "invalid furnace worksite");
		return 2;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, position);
	if (!callCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1)) {
		pushFailure(L, base, "furnace unavailable");
		return 2;
	}
	const int node = lua_gettop(L);
	lua_getfield(L, node, "name");
	const bool node_valid =
			lua_type(L, -1) == LUA_TSTRING &&
			(std::string_view(lua_tostring(L, -1)) == "default:furnace" ||
					std::string_view(lua_tostring(L, -1)) == "default:furnace_active");
	lua_pop(L, 1);
	if (!node_valid) {
		pushFailure(L, base, "furnace unavailable");
		return 2;
	}
	lua_pushvalue(L, position);
	lua_pushvalue(L, actor);
	if (!callCore(L, "is_protected", 2, 1) || lua_toboolean(L, -1)) {
		pushFailure(L, base, "furnace protected");
		return 2;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, position);
	if (!callCore(L, "get_meta", 1, 1)) {
		pushFailure(L, base, "invalid furnace inventory");
		return 2;
	}
	const int metadata = lua_gettop(L);
	lua_getfield(L, metadata, "get_inventory");
	if (!lua_isfunction(L, -1)) {
		pushFailure(L, base, "invalid furnace inventory");
		return 2;
	}
	lua_pushvalue(L, metadata);
	lua_call(L, 1, 1);
	const int inventory = lua_gettop(L);
	constexpr const char *furnace_lists[] = {"src", "fuel", "dst"};
	constexpr lua_Integer furnace_sizes[] = {1, 1, 4};
	for (std::size_t index = 0; index < 3; ++index) {
		const char *list = furnace_lists[index];
		const lua_Integer expected = furnace_sizes[index];
		lua_getfield(L, inventory, "get_size");
		if (!lua_isfunction(L, -1)) {
			pushFailure(L, base, "invalid furnace inventory");
			return 2;
		}
		lua_pushvalue(L, inventory);
		lua_pushstring(L, list);
		lua_call(L, 2, 1);
		const bool size_valid = lua_isnumber(L, -1) && lua_tointeger(L, -1) == expected;
		lua_pop(L, 1);
		if (!size_valid) {
			pushFailure(L, base, "invalid furnace inventory");
			return 2;
		}
	}
	lua_pushvalue(L, position);
	lua_pushvalue(L, actor);
	if (!callApi(L, api, "find_standing", 2, 1) || !lua_istable(L, -1)) {
		pushFailure(L, base, "furnace inaccessible");
		return 2;
	}
	const int standing = lua_gettop(L);
	lua_pushvalue(L, standing);
	lua_pushvalue(L, position);
	if (!callApi(L, api, "line_to_node_clear", 2, 1) || !lua_toboolean(L, -1)) {
		pushFailure(L, base, "furnace inaccessible");
		return 2;
	}
	lua_pop(L, 1);
	lua_createtable(L, 0, 4);
	const int site = lua_gettop(L);
	lua_getfield(L, api, "_copy");
	if (!lua_isfunction(L, -1)) {
		pushFailure(L, base, "furnace position copy failed");
		return 2;
	}
	lua_pushvalue(L, position);
	lua_call(L, 1, 1);
	lua_setfield(L, site, "pos");
	lua_pushvalue(L, standing);
	lua_setfield(L, site, "standing");
	lua_pushvalue(L, actor);
	lua_setfield(L, site, "actor");
	lua_getfield(L, node, "name");
	lua_setfield(L, site, "node");
	return 1;
}

int ModApiFmMob::l_native_mob_furnace_set(lua_State *L)
{
	luaL_checkstack(L, 24, "furnace configuration stack");
	const int base = lua_gettop(L);
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			(lua_type(L, 3) != LUA_TNIL && !lua_istable(L, 3) && !lua_isuserdata(L, 3) &&
					!(lua_isboolean(L, 3) && !lua_toboolean(L, 3))) ||
			lua_type(L, 4) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid furnace configuration");
		return 2;
	}
	const int api = 1, village_id = 2, position = 3, actor = 4;
	lua_pushvalue(L, village_id);
	if (!callApi(L, api, "_load", 1, 1) || !lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "village actor required");
		return 2;
	}
	const int village = lua_gettop(L);
	lua_getfield(L, village, "setup_actor");
	const bool actor_matches = sameValue(L, -1, actor);
	lua_pop(L, 1);
	if (!actor_matches) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "village actor required");
		return 2;
	}
	lua_getfield(L, village, "jobs");
	const int jobs = lua_gettop(L);
	const std::size_t count = lua_objlen(L, jobs);
	for (std::size_t index = 1; index <= count; ++index) {
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		const std::string kind = lua_istable(L, -1) ? [&]() {
			lua_getfield(L, -1, "kind");
			const std::string value =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
			lua_pop(L, 1);
			return value;
		}()
													: std::string{};
		lua_pop(L, 1);
		if (kind == "cook" || kind == "return_fuel") {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "cooking work is pending");
			return 2;
		}
	}
	const bool has_position =
			!lua_isnil(L, position) &&
			!(lua_isboolean(L, position) && !lua_toboolean(L, position));
	if (has_position) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, position);
		lua_pushvalue(L, actor);
		if (!callApi(L, api, "inspect_default_furnace", 3, 2) || !lua_istable(L, -2)) {
			const int error = lua_gettop(L);
			lua_pushboolean(L, false);
			if (lua_type(L, error) == LUA_TSTRING)
				lua_pushvalue(L, error);
			else
				lua_pushliteral(L, "furnace unavailable");
			return 2;
		}
		const int site = lua_gettop(L) - 1;
		lua_getfield(L, site, "pos");
		lua_setfield(L, village, "furnace");
	} else {
		lua_pushnil(L);
		lua_setfield(L, village, "furnace");
	}
	lua_pushvalue(L, village);
	if (!callApi(L, api, "_save", 1, 1) || !lua_toboolean(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_furnace_get(lua_State *L)
{
	luaL_checkstack(L, 16, "configured furnace lookup stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "unknown village");
		return 2;
	}
	const int api = 1;
	lua_pushvalue(L, 2);
	if (!callApi(L, api, "get", 1, 1) || !lua_istable(L, -1)) {
		lua_pushnil(L);
		lua_pushliteral(L, "unknown village");
		return 2;
	}
	const int village = lua_gettop(L);
	lua_getfield(L, village, "furnace");
	const int furnace = lua_gettop(L);
	if (lua_isnil(L, furnace) ||
			(lua_isboolean(L, furnace) && !lua_toboolean(L, furnace))) {
		lua_pushnil(L);
		lua_pushliteral(L, "no furnace configured");
		return 2;
	}
	lua_getfield(L, village, "setup_actor");
	const int actor = lua_gettop(L);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, furnace);
	lua_pushvalue(L, actor);
	if (!callApi(L, api, "inspect_default_furnace", 3, 2)) {
		lua_pushnil(L);
		lua_pushliteral(L, "furnace inspection is unavailable");
		return 2;
	}
	return 2;
}

int ModApiFmMob::l_native_mob_choose_default_fuel(lua_State *L)
{
	luaL_checkstack(L, 24, "cooking fuel selection stack");
	if ((!lua_istable(L, 1) && !(lua_isboolean(L, 1) && !lua_toboolean(L, 1)) &&
				!lua_isnil(L, 1)) ||
			(lua_type(L, 2) != LUA_TNIL && !lua_istable(L, 2) &&
					!(lua_isboolean(L, 2) && !lua_toboolean(L, 2))) ||
			!lua_isnumber(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	const double cook_time = lua_tonumber(L, 4);
	if (!std::isfinite(cook_time) || cook_time <= 0.0 || cook_time > 86400.0) {
		lua_pushnil(L);
		return 1;
	}
	const int stacks = 1, locks = 2, excluded = 3;
	const std::size_t count = lua_objlen(L, stacks);
	for (std::size_t index = 1; index <= count; ++index) {
		lua_rawgeti(L, stacks, static_cast<lua_Integer>(index));
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		const int encoded = lua_gettop(L);
		bool locked = false;
		if (lua_istable(L, locks)) {
			lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
			locked = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		const bool is_excluded =
				lua_isnumber(L, excluded) &&
				lua_tonumber(L, excluded) == static_cast<lua_Number>(index);
		if (locked || is_excluded) {
			lua_pop(L, 1);
			continue;
		}
		if (!itemStack(L, encoded)) {
			lua_pop(L, 1);
			continue;
		}
		const int fuel_stack = lua_gettop(L);
		std::string name;
		if (!stackName(L, fuel_stack, &name) ||
				(name != "default:coal_lump" && name != "default:tree" &&
						name != "default:wood" && name != "default:stick") ||
				stackEmpty(L, fuel_stack)) {
			lua_settop(L, encoded - 1);
			continue;
		}
		lua_getfield(L, fuel_stack, "set_count");
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, encoded - 1);
			continue;
		}
		lua_pushvalue(L, fuel_stack);
		lua_pushinteger(L, 1);
		lua_call(L, 2, 0);
		int result = 0, remaining = 0;
		if (!pushCraftResult(L, "fuel", fuel_stack, &result, &remaining)) {
			lua_settop(L, encoded - 1);
			continue;
		}
		double fuel_time = 0.0;
		const bool accepted = lua_istable(L, result) && lua_istable(L, remaining) &&
							  craftTime(L, result, cook_time, 86400.0, &fuel_time) &&
							  emptyReplacements(L, result) &&
							  replacementFreeRemaining(L, remaining);
		if (!accepted) {
			lua_settop(L, encoded - 1);
			continue;
		}
		lua_pushinteger(L, static_cast<lua_Integer>(index));
		lua_pushlstring(L, name.data(), name.size());
		lua_pushnumber(L, fuel_time);
		return 3;
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_find_default_cooking_inputs(lua_State *L)
{
	luaL_checkstack(L, 48, "cooking input discovery stack");
	const int base = lua_gettop(L);
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING) {
		pushFailure(L, base, "unknown village");
		return 2;
	}
	const int api = 1, village_id = 2;
	std::string input_name = "farming:flour", output_name = "farming:bread";
	const bool input_default =
			lua_isnil(L, 3) || (lua_isboolean(L, 3) && !lua_toboolean(L, 3));
	const bool output_default =
			lua_isnil(L, 4) || (lua_isboolean(L, 4) && !lua_toboolean(L, 4));
	if (!input_default && lua_type(L, 3) == LUA_TSTRING)
		input_name = lua_tostring(L, 3);
	else if (!input_default) {
		pushFailure(L, base, "invalid cooking recipe");
		return 2;
	}
	if (!output_default && lua_type(L, 4) == LUA_TSTRING)
		output_name = lua_tostring(L, 4);
	else if (!output_default) {
		pushFailure(L, base, "invalid cooking recipe");
		return 2;
	}
	if (!validItemName(input_name) || !validItemName(output_name)) {
		pushFailure(L, base, "invalid cooking recipe");
		return 2;
	}
	lua_pushvalue(L, village_id);
	if (!callApi(L, api, "get", 1, 1) || !lua_istable(L, -1)) {
		pushFailure(L, base, "unknown village");
		return 2;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, village_id);
	if (!callApi(L, api, "get_default_furnace", 1, 2) || !lua_istable(L, -2)) {
		const int error = lua_gettop(L);
		lua_pushnil(L);
		if (lua_type(L, error) == LUA_TSTRING)
			lua_pushvalue(L, error);
		else
			lua_pushliteral(L, "no furnace configured");
		return 2;
	}
	const int site = lua_gettop(L) - 1;
	lua_pop(L, 1); // site error
	lua_getfield(L, site, "pos");
	const int position = lua_gettop(L);
	lua_pushvalue(L, position);
	if (!callCore(L, "get_meta", 1, 1)) {
		pushFailure(L, base, "furnace inventory unavailable");
		return 2;
	}
	const int metadata = lua_gettop(L);
	lua_getfield(L, metadata, "get_inventory");
	if (!lua_isfunction(L, -1)) {
		pushFailure(L, base, "furnace inventory unavailable");
		return 2;
	}
	lua_pushvalue(L, metadata);
	lua_call(L, 1, 1);
	const int inventory = lua_gettop(L);
	for (const char *list : {"src", "fuel", "dst"}) {
		lua_getfield(L, inventory, "is_empty");
		if (!lua_isfunction(L, -1)) {
			pushFailure(L, base, "furnace inventory unavailable");
			return 2;
		}
		lua_pushvalue(L, inventory);
		lua_pushstring(L, list);
		lua_call(L, 2, 1);
		const bool empty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!empty) {
			pushFailure(L, base, "furnace already in use");
			return 2;
		}
	}
	lua_getfield(L, site, "actor");
	const int actor = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	if (!callApi(L, api, "get_stockpile", 2, 2) || !lua_istable(L, -2)) {
		const int error = lua_gettop(L);
		const std::string reason = lua_type(L, error) == LUA_TSTRING
										   ? lua_tostring(L, error)
										   : "stockpile unavailable";
		pushFailure(L, base, reason.c_str());
		return 2;
	}
	const int stacks = lua_gettop(L) - 1;
	const int stock_error = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	if (!callApi(L, api, "get_stockpile_slot_locks", 2, 2) || !lua_istable(L, -2)) {
		const int error = lua_gettop(L);
		const std::string reason =
				lua_type(L, error) == LUA_TSTRING
						? lua_tostring(L, error)
						: (lua_type(L, stock_error) == LUA_TSTRING
										  ? lua_tostring(L, stock_error)
										  : "stockpile unavailable");
		pushFailure(L, base, reason.c_str());
		return 2;
	}
	const int locks = lua_gettop(L) - 1;
	int input_index = 0;
	const std::size_t stack_count = lua_objlen(L, stacks);
	for (std::size_t index = 1; index <= stack_count; ++index) {
		lua_rawgeti(L, stacks, static_cast<lua_Integer>(index));
		const int encoded = lua_gettop(L);
		lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
		const bool locked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (locked || !itemStack(L, encoded)) {
			lua_settop(L, encoded - 1);
			continue;
		}
		const int stack = lua_gettop(L);
		std::string name;
		lua_Integer count = 0;
		if (stackName(L, stack, &name) && name == input_name &&
				stackCount(L, stack, &count) && count > 0) {
			input_index = static_cast<int>(index);
			lua_settop(L, encoded - 1);
			break;
		}
		lua_settop(L, encoded - 1);
	}
	if (!input_index) {
		pushFailure(L, base, "no available cooking input");
		return 2;
	}
	lua_pushlstring(L, input_name.data(), input_name.size());
	const int input_stack_argument = lua_gettop(L);
	if (!itemStack(L, input_stack_argument)) {
		pushFailure(L, base, "item stack support is unavailable");
		return 2;
	}
	const int input_stack = lua_gettop(L);
	int cooked = 0, after = 0;
	if (!pushCraftResult(L, "cooking", input_stack, &cooked, &after)) {
		pushFailure(L, base, "cooking recipe unavailable");
		return 2;
	}
	lua_getfield(L, cooked, "item");
	const int cooked_item = lua_gettop(L);
	std::string cooked_name;
	lua_Integer cooked_count = 0;
	double cook_time = 0.0;
	const bool recipe_valid =
			(lua_istable(L, cooked_item) || lua_isuserdata(L, cooked_item)) &&
			stackName(L, cooked_item, &cooked_name) && cooked_name == output_name &&
			stackCount(L, cooked_item, &cooked_count) && cooked_count == 1 &&
			craftTime(L, cooked, 0.0, 86400.0, &cook_time) && cook_time > 0.0 &&
			emptyReplacements(L, cooked) && replacementFreeRemaining(L, after);
	if (!recipe_valid) {
		pushFailure(L, base, "unsupported cooking recipe");
		return 2;
	}
	lua_pushvalue(L, stacks);
	lua_pushvalue(L, locks);
	lua_pushinteger(L, input_index);
	lua_pushnumber(L, cook_time);
	if (!callApi(L, api, "_choose_default_fuel", 4, 3) || lua_isnil(L, -3)) {
		pushFailure(L, base, "no suitable fuel");
		return 2;
	}
	const int fuel_index = lua_gettop(L) - 2;
	const int fuel_name = lua_gettop(L) - 1;
	const int fuel_time = lua_gettop(L);
	lua_createtable(L, 0, 12);
	const int plan = lua_gettop(L);
	lua_pushvalue(L, site);
	lua_setfield(L, plan, "site");
	lua_pushinteger(L, input_index);
	lua_setfield(L, plan, "input_index");
	lua_rawgeti(L, stacks, input_index);
	lua_setfield(L, plan, "input");
	lua_pushlstring(L, input_name.data(), input_name.size());
	lua_setfield(L, plan, "input_name");
	lua_pushlstring(L, output_name.data(), output_name.size());
	lua_setfield(L, plan, "output_name");
	lua_pushvalue(L, fuel_index);
	lua_setfield(L, plan, "fuel_index");
	lua_rawgeti(L, stacks, static_cast<lua_Integer>(lua_tointeger(L, fuel_index)));
	lua_setfield(L, plan, "fuel");
	lua_pushvalue(L, fuel_name);
	lua_setfield(L, plan, "fuel_name");
	lua_getfield(L, cooked_item, "to_string");
	if (!lua_isfunction(L, -1)) {
		pushFailure(L, base, "cooking output unavailable");
		return 2;
	}
	lua_pushvalue(L, cooked_item);
	lua_call(L, 1, 1);
	lua_setfield(L, plan, "output");
	lua_pushnumber(L, cook_time);
	lua_setfield(L, plan, "cook_time");
	lua_pushvalue(L, fuel_time);
	lua_setfield(L, plan, "fuel_time");
	return 1;
}

int ModApiFmMob::l_native_mob_furnace_inspect_callback(lua_State *L)
{
	apiUpvalue(L);
	return l_native_mob_furnace_inspect(L);
}

int ModApiFmMob::l_native_mob_furnace_set_callback(lua_State *L)
{
	apiUpvalue(L);
	return l_native_mob_furnace_set(L);
}

int ModApiFmMob::l_native_mob_furnace_get_callback(lua_State *L)
{
	apiUpvalue(L);
	return l_native_mob_furnace_get(L);
}

int ModApiFmMob::l_native_mob_choose_default_fuel_callback(lua_State *L)
{
	apiUpvalue(L);
	return l_native_mob_choose_default_fuel(L);
}

int ModApiFmMob::l_native_mob_find_default_cooking_inputs_callback(lua_State *L)
{
	apiUpvalue(L);
	return l_native_mob_find_default_cooking_inputs(L);
}
