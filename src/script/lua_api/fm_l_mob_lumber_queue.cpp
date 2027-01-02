// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace
{
bool lumberCallCore(lua_State *L, const char *name, int arguments, int results)
{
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
}

bool lumberCallApi(lua_State *L, int api, const char *name, int arguments, int results)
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

void lumberPushPosition(lua_State *L, lua_Number x, lua_Number y, lua_Number z)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool lumberReadPosition(
		lua_State *L, int position, lua_Number *x, lua_Number *y, lua_Number *z)
{
	if (!lua_istable(L, position))
		return false;
	lua_getfield(L, position, "x");
	const bool valid_x = lua_isnumber(L, -1);
	*x = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, position, "y");
	const bool valid_y = lua_isnumber(L, -1);
	*y = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, position, "z");
	const bool valid_z = lua_isnumber(L, -1);
	*z = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid_x && valid_y && valid_z;
}

bool lumberNode(lua_State *L, int position, int *node, std::string *name)
{
	lua_pushvalue(L, position);
	if (!lumberCallCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1))
		return false;
	*node = lua_gettop(L);
	lua_getfield(L, *node, "name");
	if (lua_type(L, -1) != LUA_TSTRING)
		return false;
	*name = lua_tostring(L, -1);
	lua_pop(L, 1);
	return true;
}

bool lumberSafePosition(lua_State *L, int api, int position)
{
	lua_pushvalue(L, position);
	if (!lumberCallApi(L, api, "is_safe_node_position", 1, 1))
		return false;
	const bool safe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return safe;
}

bool lumberToString(lua_State *L, int value, std::string *result)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "tostring");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return false;
	}
	*result = lua_tostring(L, -1);
	lua_settop(L, base);
	return true;
}

bool lumberFindArea(lua_State *L, int api, int village, int area_id, int *area)
{
	lua_pushvalue(L, village);
	lua_pushvalue(L, area_id);
	if (!lumberCallApi(L, api, "area_for", 2, 1) || !lua_istable(L, -1))
		return false;
	*area = lua_gettop(L);
	return true;
}

int l_lumberStandingFeet(lua_State *L)
{
	if (!lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 2, "name");
	const bool clear = lua_type(L, -1) == LUA_TSTRING &&
					   std::string_view(lua_tostring(L, -1)) == "air";
	lua_pop(L, 1);
	lua_pushboolean(L, clear);
	return 1;
}
} // namespace

int ModApiFmMob::l_native_mob_register_tree_queue(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2))
		return luaL_argerror(L, !lua_istable(L, 1) ? 1 : 2,
				"villager API and tree definitions expected");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_mob_queue_tree, 2);
	lua_setfield(L, 1, "queue_tree");
	return 0;
}

int ModApiFmMob::l_native_mob_queue_tree(lua_State *L)
{
	if (!lua_istable(L, lua_upvalueindex(1)) || !lua_istable(L, lua_upvalueindex(2)))
		return luaL_error(L, "native tree queue context is unavailable");
	luaL_checkstack(L, 36, "native lumber queue stack");
	const int base_stack = lua_gettop(L);
	const auto fail = [L, base_stack](const char *message) {
		lua_settop(L, base_stack);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	const int api = lua_upvalueindex(1), trunks = lua_upvalueindex(2);
	const int village_id = 1, area_id = 2, requested_base = 3;
	if (!lua_isstring(L, village_id) || !lumberSafePosition(L, api, requested_base))
		return fail("invalid tree site");
	lua_createtable(L, 2, 0);
	for (const char *field : {"jobs", "resource_areas"}) {
		lua_pushstring(L, field);
		lua_rawseti(L, -2, lua_objlen(L, -2) + 1);
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, -2);
	if (!lumberCallCore(L, "native_village_store_fields", 2, 1) || !lua_istable(L, -1))
		return fail("invalid tree site");
	const int village = lua_gettop(L);
	int area = 0;
	if (!lumberFindArea(L, api, village, area_id, &area))
		return fail("invalid tree site");
	int observed_node = 0;
	std::string observed_name;
	if (!lumberNode(L, requested_base, &observed_node, &observed_name))
		return fail("tree unavailable");
	lua_pushvalue(L, trunks);
	lua_pushlstring(L, observed_name.data(), observed_name.size());
	lua_gettable(L, -2);
	if (!lua_isstring(L, -1))
		return fail("tree unavailable");
	lua_pop(L, 2);
	lua_Number x = 0, y = 0, z = 0;
	if (!lumberReadPosition(L, requested_base, &x, &y, &z))
		return fail("invalid tree site");
	lumberPushPosition(L, x, y, z);
	const int tree_base = lua_gettop(L);
	for (int depth = 1; depth <= 3; ++depth) {
		const int loop_base = lua_gettop(L);
		lumberPushPosition(L, x, y - depth, z);
		const int below = lua_gettop(L);
		if (!lumberSafePosition(L, api, below))
			return fail("tree base unavailable");
		int lower_node = 0;
		std::string lower_name;
		if (!lumberNode(L, below, &lower_node, &lower_name) || lower_name == "ignore")
			return fail("tree base unavailable");
		if (lower_name != observed_name) {
			lua_settop(L, loop_base);
			break;
		}
		lua_pushvalue(L, village);
		lua_pushvalue(L, below);
		lua_pushvalue(L, area_id);
		if (!lumberCallApi(L, api, "in_approved_area", 3, 1) || !lua_toboolean(L, -1))
			return fail("tree base outside resource area");
		lua_pop(L, 1);
		lua_getfield(L, below, "x");
		x = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, below, "y");
		y = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, below, "z");
		z = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_pushvalue(L, below);
		lua_replace(L, tree_base);
		lua_settop(L, loop_base);
	}
	lumberPushPosition(L, x, y - 1, z);
	const int bottom = lua_gettop(L);
	int bottom_node = 0;
	std::string bottom_name;
	if (!lumberNode(L, bottom, &bottom_node, &bottom_name) || bottom_name == "ignore" ||
			bottom_name == observed_name)
		return fail("tree exceeds supported height");
	std::string area_text;
	if (!lumberToString(L, area_id, &area_text))
		return fail("invalid tree site");
	const std::string tree_key = area_text + ":" +
								 std::to_string(static_cast<int64_t>(x)) + ":" +
								 std::to_string(static_cast<int64_t>(y)) + ":" +
								 std::to_string(static_cast<int64_t>(z));
	lua_getfield(L, village, "jobs");
	if (!lua_istable(L, -1))
		return fail("invalid tree site");
	const int jobs = lua_gettop(L);
	for (size_t index = 1; index <= lua_objlen(L, jobs); ++index) {
		lua_rawgeti(L, jobs, index);
		lua_getfield(L, -1, "tree_key");
		const bool reserved = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == tree_key;
		lua_pop(L, 2);
		if (reserved)
			return fail("tree already reserved");
	}
	int node = 0;
	std::string node_name;
	if (!lumberNode(L, tree_base, &node, &node_name))
		return fail("not a harvestable tree or no reserved sapling");
	lua_pushvalue(L, trunks);
	lua_pushlstring(L, node_name.data(), node_name.size());
	lua_gettable(L, -2);
	if (!lua_isstring(L, -1))
		return fail("not a harvestable tree or no reserved sapling");
	const int seed = lua_gettop(L);
	lua_remove(L, -2);
	lua_getfield(L, area, "actor");
	const int actor = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	lua_pushvalue(L, seed);
	if (!lumberCallApi(L, api, "find_unreserved_stockpile_slot", 3, 1) ||
			!lua_toboolean(L, -1))
		return fail("not a harvestable tree or no reserved sapling");
	const int seed_index = lua_gettop(L);
	lua_createtable(L, 4, 0);
	const int cells = lua_gettop(L);
	lua_pushvalue(L, tree_base);
	lua_rawseti(L, cells, 1);
	for (int height = 1; height <= 3; ++height) {
		const int loop_base = lua_gettop(L);
		lumberPushPosition(L, x, y + height, z);
		const int above = lua_gettop(L);
		int above_node = 0;
		std::string above_name;
		if (lumberNode(L, above, &above_node, &above_name) && above_name == node_name) {
			lua_pushvalue(L, above);
			lua_rawseti(L, cells, lua_objlen(L, cells) + 1);
		}
		lua_settop(L, loop_base);
	}
	lua_rawgeti(L, cells, 1);
	const int cut = lua_gettop(L);
	if (lua_toboolean(L, 4)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, cut);
		if (!lumberCallApi(L, api, "is_gather_site_avoided", 2, 1) ||
				lua_toboolean(L, -1))
			return fail("tree temporarily avoided");
		lua_pop(L, 1);
	}
	lua_getfield(L, api, "find_standing");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base_stack);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, cut);
	lua_pushvalue(L, actor);
	lua_pushinteger(L, 2);
	lua_call(L, 3, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base_stack);
		lua_pushnil(L);
		return 1;
	}
	const int standing = lua_gettop(L);
	lua_createtable(L, 0, 4);
	const int managed = lua_gettop(L);
	lua_pushliteral(L, "lumber");
	lua_setfield(L, managed, "adapter");
	lua_pushliteral(L, "lumberjack");
	lua_setfield(L, managed, "role");
	lua_pushvalue(L, seed);
	lua_setfield(L, managed, "seed");
	lua_createtable(L, 0, 4);
	lua_pushvalue(L, cells);
	lua_setfield(L, -2, "tree_cells");
	lua_pushlstring(L, tree_key.data(), tree_key.size());
	lua_setfield(L, -2, "tree_key");
	lua_pushvalue(L, tree_base);
	lua_setfield(L, -2, "tree_base");
	lua_createtable(L, 0, 3);
	lua_pushvalue(L, seed_index);
	lua_setfield(L, -2, "index");
	lua_pushvalue(L, seed);
	lua_setfield(L, -2, "name");
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "count");
	lua_setfield(L, -2, "sapling_reservation");
	lua_setfield(L, managed, "fields");
	lua_getfield(L, node, "name");
	const int expected_name = lua_gettop(L);
	lua_getfield(L, api, "queue_gather");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base_stack);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, area_id);
	lua_pushvalue(L, cut);
	lua_pushvalue(L, standing);
	lua_pushvalue(L, expected_name);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, expected_name);
	lua_pushvalue(L, managed);
	lua_call(L, 8, 1);
	const bool queued = lua_toboolean(L, -1) != 0;
	if (!queued) {
		lua_settop(L, base_stack);
		lua_pushnil(L);
		return 1;
	}
	const int job_id = lua_gettop(L);
	lua_pushvalue(L, job_id);
	return 1;
}
