// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace
{
bool soilCallCore(lua_State *L, const char *name, int arguments, int results)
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

bool soilCallApi(lua_State *L, int api, const char *name, int arguments, int results)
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

bool soilProtected(lua_State *L, int position, int actor)
{
	lua_pushvalue(L, position);
	lua_pushvalue(L, actor);
	if (!soilCallCore(L, "is_protected", 2, 1))
		return true;
	const bool result = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return result;
}

bool soilPosition(lua_State *L, int position, lua_Number *x, lua_Number *y, lua_Number *z)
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

void soilPushPosition(lua_State *L, lua_Number x, lua_Number y, lua_Number z)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool soilNodeName(lua_State *L, int position, std::string *name)
{
	const int base = lua_gettop(L);
	lua_pushvalue(L, position);
	if (!soilCallCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "name");
	const bool valid = lua_type(L, -1) == LUA_TSTRING;
	if (valid)
		*name = lua_tostring(L, -1);
	lua_settop(L, base);
	return valid;
}

bool soilApproved(lua_State *L, int api, int village, int position, int area_id)
{
	lua_pushvalue(L, village);
	lua_pushvalue(L, position);
	lua_pushvalue(L, area_id);
	if (!soilCallApi(L, api, "in_approved_area", 3, 1))
		return false;
	const bool approved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return approved;
}

bool soilPositionEqual(lua_State *L, int first, int second)
{
	if (!lua_istable(L, first) || !lua_istable(L, second))
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, first, axis);
		lua_getfield(L, second, axis);
		const bool equal = lua_isnumber(L, -2) && lua_isnumber(L, -1) &&
						   lua_tonumber(L, -2) == lua_tonumber(L, -1);
		lua_pop(L, 2);
		if (!equal)
			return false;
	}
	return true;
}

int l_soilStandingFeet(lua_State *L)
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

int l_soilStandingCandidate(lua_State *L)
{
	const int base = lua_gettop(L);
	const int api = lua_upvalueindex(1);
	const int work = lua_upvalueindex(2);
	const int old = lua_upvalueindex(3);
	const int actor = lua_upvalueindex(4);
	if (!lua_istable(L, 1) || soilPositionEqual(L, 1, old)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, actor);
	if (!soilCallCore(L, "is_protected", 2, 1) || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "");
	if (!soilCallCore(L, "is_protected", 2, 1) || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, work);
	if (!soilCallApi(L, api, "line_to_node_clear", 2, 1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const bool clear = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	lua_pushboolean(L, clear);
	return 1;
}
} // namespace

int ModApiFmMob::l_native_mob_register_soil_retarget(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "villager API table expected");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_refresh_soil_standing, 1);
	lua_setfield(L, 1, "refresh_soil_standing");
	return 0;
}

int ModApiFmMob::l_native_mob_refresh_soil_standing(lua_State *L)
{
	if (!lua_istable(L, lua_upvalueindex(1)) || !lua_istable(L, 1) ||
			(!lua_istable(L, 2) && !lua_isuserdata(L, 2))) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 32, "soil standing refresh stack");
	const int base = lua_gettop(L);
	const auto finish = [L, base](bool accepted) {
		lua_settop(L, base);
		lua_pushboolean(L, accepted);
		return 1;
	};
	const int api = lua_upvalueindex(1);
	const int travel = 1, object = 2;
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1))
		return finish(false);
	const int travel_job = lua_gettop(L);
	lua_getfield(L, travel_job, "kind");
	const bool prepare_soil = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "prepare_soil";
	lua_pop(L, 1);
	if (!prepare_soil)
		return finish(false);
	lua_getfield(L, travel, "village");
	const int village = lua_gettop(L);
	lua_getfield(L, travel, "resident");
	const int resident = lua_gettop(L);
	lua_getfield(L, travel, "token");
	const int token = lua_gettop(L);
	lua_getfield(L, travel_job, "id");
	const int job_id = lua_gettop(L);
	lua_createtable(L, 7, 0);
	const int fields = lua_gettop(L);
	for (const char *name : {"kind", "till_phase", "work_pos", "expected", "resident",
				 "target", "actor"}) {
		lua_pushstring(L, name);
		lua_rawseti(L, fields, lua_objlen(L, fields) + 1);
	}
	lua_pushvalue(L, village);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, fields);
	if (!soilCallCore(L, "native_village_store_job_fields", 3, 1) || !lua_istable(L, -1))
		return finish(false);
	const int job = lua_gettop(L);
	lua_getfield(L, job, "kind");
	const bool valid_kind = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "prepare_soil";
	lua_pop(L, 1);
	lua_getfield(L, job, "till_phase");
	const bool has_till_phase = !lua_isnil(L, -1) && !lua_isboolean(L, -1);
	const bool truthy_till_phase = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, job, "work_pos");
	const int work = lua_gettop(L);
	lua_getfield(L, job, "expected");
	const int expected = lua_gettop(L);
	lua_getfield(L, job, "resident");
	const bool assigned_elsewhere = !lua_isnil(L, -1) && !lua_equal(L, -1, resident);
	lua_pop(L, 1);
	lua_getfield(L, job, "actor");
	const int actor = lua_gettop(L);
	if (!valid_kind || (has_till_phase && truthy_till_phase) || !lua_istable(L, work) ||
			!lua_istable(L, expected) || assigned_elsewhere)
		return finish(false);
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, token);
	if (!soilCallApi(L, api, "has_job_lease", 4, 1) || !lua_toboolean(L, -1))
		return finish(false);
	lua_pop(L, 1);
	lua_pushvalue(L, work);
	if (!soilCallCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1))
		return finish(false);
	const int node = lua_gettop(L);
	lua_getfield(L, node, "name");
	lua_getfield(L, expected, "name");
	const bool same_name = lua_equal(L, -2, -1) != 0;
	lua_pop(L, 2);
	lua_getfield(L, node, "param2");
	const lua_Number node_param2 = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	lua_getfield(L, expected, "param2");
	const lua_Number expected_param2 = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	if (!same_name || node_param2 != expected_param2)
		return finish(false);
	lua_getfield(L, object, "get_pos");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	const int origin = lua_gettop(L);
	if (!lua_istable(L, origin))
		return finish(false);
	lua_getfield(L, job, "target");
	const int old_target = lua_gettop(L);
	lua_getfield(L, api, "find_reachable_standing");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, origin);
	lua_pushvalue(L, work);
	lua_pushvalue(L, actor);
	lua_pushnil(L);
	lua_pushcfunction(L, l_soilStandingFeet);
	lua_pushvalue(L, api);
	lua_pushvalue(L, work);
	lua_pushvalue(L, old_target);
	lua_pushvalue(L, actor);
	lua_pushcclosure(L, l_soilStandingCandidate, 4);
	lua_pushinteger(L, 1);
	lua_pushinteger(L, 1);
	lua_call(L, 8, 1);
	if (!lua_istable(L, -1))
		return finish(false);
	const int target = lua_gettop(L);
	lua_getfield(L, api, "_copy");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, target);
	lua_call(L, 1, 1);
	const int saved_target = lua_gettop(L);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, saved_target);
	lua_setfield(L, -2, "target");
	const int update = lua_gettop(L);
	lua_pushvalue(L, village);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, update);
	if (!soilCallCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1))
		return finish(false);
	lua_pop(L, 1);
	lua_pushvalue(L, object);
	lua_pushvalue(L, target);
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	if (soilCallApi(L, api, "retarget_work", 4, 1) && lua_toboolean(L, -1))
		return finish(true);
	lua_createtable(L, 0, 1);
	if (!lua_isnil(L, old_target)) {
		lua_pushvalue(L, old_target);
		lua_setfield(L, -2, "target");
	}
	const int restore = lua_gettop(L);
	lua_pushvalue(L, village);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, restore);
	soilCallCore(L, "native_village_store_set_job_fields", 3, 1);
	return finish(false);
}

int ModApiFmMob::l_native_mob_register_quarry_overburden_validation(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "villager API table expected");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_validate_quarry_overburden_cut, 1);
	lua_setfield(L, 1, "validate_quarry_overburden_cut");
	return 0;
}

int ModApiFmMob::l_native_mob_validate_quarry_overburden_cut(lua_State *L)
{
	if (!lua_istable(L, lua_upvalueindex(1)) || !lua_isstring(L, 1) ||
			!lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 24, "quarry overburden validation stack");
	const int base = lua_gettop(L);
	const auto finish = [L, base](bool accepted) {
		lua_settop(L, base);
		lua_pushboolean(L, accepted);
		return 1;
	};
	const int api = lua_upvalueindex(1), village_id = 1, job = 2;
	lua_createtable(L, 2, 0);
	const int fields = lua_gettop(L);
	for (const char *name : {"resource_areas", "setup_actor"}) {
		lua_pushstring(L, name);
		lua_rawseti(L, fields, lua_objlen(L, fields) + 1);
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, fields);
	if (!soilCallCore(L, "native_village_store_fields", 2, 1) || !lua_istable(L, -1))
		return finish(false);
	const int village = lua_gettop(L);
	lua_getfield(L, job, "area_id");
	const int area_id = lua_gettop(L);
	lua_getfield(L, api, "area_for");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, village);
	lua_pushvalue(L, area_id);
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1))
		return finish(false);
	const int area = lua_gettop(L);
	lua_getfield(L, village, "setup_actor");
	const int setup_actor = lua_gettop(L);
	lua_getfield(L, area, "kind");
	const bool stone_area = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "stone";
	lua_pop(L, 1);
	lua_getfield(L, area, "actor");
	const bool area_actor_matches = lua_equal(L, -1, setup_actor) != 0;
	lua_pop(L, 1);
	lua_getfield(L, job, "actor");
	const int actor = lua_gettop(L);
	const bool job_actor_matches = lua_equal(L, actor, setup_actor) != 0;
	lua_getfield(L, job, "work_pos");
	const int position = lua_gettop(L);
	lua_getfield(L, job, "expected");
	const int expected = lua_gettop(L);
	if (!stone_area || !area_actor_matches || !job_actor_matches ||
			!lua_istable(L, expected))
		return finish(false);
	lua_getfield(L, expected, "name");
	const bool soil =
			lua_type(L, -1) == LUA_TSTRING &&
			(std::string_view(lua_tostring(L, -1)) == "default:dirt" ||
					std::string_view(lua_tostring(L, -1)) == "default:dirt_with_grass" ||
					std::string_view(lua_tostring(L, -1)) ==
							"default:dirt_with_dry_grass" ||
					std::string_view(lua_tostring(L, -1)) == "default:dirt_with_snow");
	lua_pop(L, 1);
	if (!soil || !soilApproved(L, api, village, position, area_id))
		return finish(false);
	lua_Number x = 0, y = 0, z = 0;
	if (!soilPosition(L, position, &x, &y, &z))
		return finish(false);
	soilPushPosition(L, x, y + 1, z);
	std::string above;
	if (!soilNodeName(L, -1, &above) || above != "air")
		return finish(false);
	lua_pop(L, 1);
	for (int depth = 1; depth <= 8; ++depth) {
		soilPushPosition(L, x, y - depth, z);
		const int cursor = lua_gettop(L);
		std::string name;
		if (!soilNodeName(L, cursor, &name))
			return finish(false);
		if (name == "default:stone") {
			lua_pushliteral(L, "");
			const int empty_actor = lua_gettop(L);
			const bool protected_cut = soilProtected(L, position, actor) ||
									   soilProtected(L, position, empty_actor) ||
									   soilProtected(L, cursor, actor) ||
									   soilProtected(L, cursor, empty_actor);
			return finish(!protected_cut);
		}
		const bool soil_layer =
				name == "default:dirt" || name == "default:dirt_with_grass" ||
				name == "default:dirt_with_dry_grass" || name == "default:dirt_with_snow";
		if (!soil_layer || soilProtected(L, cursor, actor))
			return finish(false);
		lua_pushliteral(L, "");
		const int empty_actor = lua_gettop(L);
		if (soilProtected(L, cursor, empty_actor))
			return finish(false);
		lua_pop(L, 1);
	}
	return finish(false);
}

int ModApiFmMob::l_native_mob_register_wheat_retarget(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "villager API table expected");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_refresh_wheat_standing, 1);
	lua_setfield(L, 1, "refresh_wheat_standing");
	return 0;
}

int ModApiFmMob::l_native_mob_refresh_wheat_standing(lua_State *L)
{
	if (!lua_istable(L, lua_upvalueindex(1)) || !lua_istable(L, 1) ||
			(!lua_istable(L, 2) && !lua_isuserdata(L, 2))) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 32, "wheat standing refresh stack");
	const int base = lua_gettop(L);
	const auto finish = [L, base](bool accepted) {
		lua_settop(L, base);
		lua_pushboolean(L, accepted);
		return 1;
	};
	const int api = lua_upvalueindex(1), travel = 1, object = 2;
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1))
		return finish(false);
	const int travel_job = lua_gettop(L);
	lua_getfield(L, travel_job, "kind");
	const bool plant_wheat = lua_type(L, -1) == LUA_TSTRING &&
							 std::string_view(lua_tostring(L, -1)) == "plant_wheat";
	lua_pop(L, 1);
	if (!plant_wheat)
		return finish(false);
	lua_getfield(L, travel, "village");
	const int village = lua_gettop(L);
	lua_getfield(L, travel, "resident");
	const int resident = lua_gettop(L);
	lua_getfield(L, travel, "token");
	const int token = lua_gettop(L);
	lua_getfield(L, travel_job, "id");
	const int job_id = lua_gettop(L);
	lua_createtable(L, 7, 0);
	const int fields = lua_gettop(L);
	for (const char *name : {"kind", "plant_phase", "returning_seed", "work_pos",
				 "resident", "target", "area_id"}) {
		lua_pushstring(L, name);
		lua_rawseti(L, fields, lua_objlen(L, fields) + 1);
	}
	lua_pushvalue(L, village);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, fields);
	if (!soilCallCore(L, "native_village_store_job_fields", 3, 1) || !lua_istable(L, -1))
		return finish(false);
	const int job = lua_gettop(L);
	lua_getfield(L, job, "kind");
	const bool valid_kind = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "plant_wheat";
	lua_pop(L, 1);
	lua_getfield(L, job, "plant_phase");
	const bool plant_phase = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, job, "returning_seed");
	const bool returning_seed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, job, "resident");
	const bool assigned_elsewhere = !lua_isnil(L, -1) && !lua_equal(L, -1, resident);
	lua_pop(L, 1);
	lua_getfield(L, job, "work_pos");
	const int work = lua_gettop(L);
	lua_getfield(L, job, "area_id");
	const int area_id = lua_gettop(L);
	if (!valid_kind || plant_phase || returning_seed || !lua_istable(L, work) ||
			assigned_elsewhere)
		return finish(false);
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, token);
	if (!soilCallApi(L, api, "has_job_lease", 4, 1) || !lua_toboolean(L, -1))
		return finish(false);
	lua_pop(L, 1);
	lua_getfield(L, object, "get_pos");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	const int origin = lua_gettop(L);
	lua_Number x = 0, y = 0, z = 0;
	if (!lua_istable(L, origin) || !soilPosition(L, work, &x, &y, &z))
		return finish(false);
	lua_getfield(L, job, "target");
	const int old_target = lua_gettop(L);
	lua_createtable(L, 4, 0);
	const int candidates = lua_gettop(L);
	for (const auto [dx, dz] : {std::pair<int, int>{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
		soilPushPosition(L, x + dx, y + 1, z + dz);
		const int candidate = lua_gettop(L);
		if (soilPositionEqual(L, candidate, old_target)) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushvalue(L, village);
		lua_pushvalue(L, area_id);
		lua_pushvalue(L, work);
		lua_pushvalue(L, candidate);
		if (!soilCallApi(L, api, "inspect_default_wheat_plant_site", 4, 1) ||
				!lua_toboolean(L, -1)) {
			lua_settop(L, candidate);
			lua_pop(L, 1);
			continue;
		}
		lua_pop(L, 1);
		lua_pushvalue(L, candidate);
		lua_rawseti(L, candidates, lua_objlen(L, candidates) + 1);
		lua_pop(L, 1);
	}
	lua_getfield(L, api, "find_reachable_candidate");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, origin);
	lua_pushvalue(L, candidates);
	lua_pushinteger(L, 1);
	lua_pushinteger(L, 1);
	lua_call(L, 4, 1);
	if (!lua_istable(L, -1))
		return finish(false);
	const int target = lua_gettop(L);
	lua_getfield(L, api, "_copy");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, target);
	lua_call(L, 1, 1);
	const int saved_target = lua_gettop(L);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, saved_target);
	lua_setfield(L, -2, "target");
	const int update = lua_gettop(L);
	lua_pushvalue(L, village);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, update);
	if (!soilCallCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1))
		return finish(false);
	lua_pop(L, 1);
	lua_pushvalue(L, object);
	lua_pushvalue(L, target);
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	if (soilCallApi(L, api, "retarget_work", 4, 1) && lua_toboolean(L, -1))
		return finish(true);
	if (lua_isnil(L, old_target)) {
		lua_pushvalue(L, village);
		lua_pushvalue(L, job_id);
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "target");
		lua_rawseti(L, -2, 1);
		soilCallCore(L, "native_village_store_clear_job_fields", 3, 1);
	} else {
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, old_target);
		lua_setfield(L, -2, "target");
		const int restore = lua_gettop(L);
		lua_pushvalue(L, village);
		lua_pushvalue(L, job_id);
		lua_pushvalue(L, restore);
		soilCallCore(L, "native_village_store_set_job_fields", 3, 1);
	}
	return finish(false);
}

int ModApiFmMob::l_native_mob_register_wheat_harvest_queue(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "villager API table expected");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_queue_wheat_harvest, 1);
	lua_setfield(L, 1, "queue_wheat_harvest");
	return 0;
}

int ModApiFmMob::l_native_mob_queue_wheat_harvest(lua_State *L)
{
	if (!lua_istable(L, lua_upvalueindex(1)))
		return luaL_error(L, "villager API table is unavailable");
	luaL_checkstack(L, 32, "wheat harvest queue stack");
	const int base = lua_gettop(L);
	const auto finish_error = [L, base](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	const int api = lua_upvalueindex(1), village_id = 1, area_id = 2, soil = 3;
	lua_pushvalue(L, soil);
	if (!soilCallApi(L, api, "is_safe_node_position", 1, 1) || !lua_toboolean(L, -1))
		return finish_error("crop is outside its approved field");
	lua_pop(L, 1);
	lua_createtable(L, 1, 0);
	lua_pushliteral(L, "resource_areas");
	lua_rawseti(L, -2, 1);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, -2);
	if (!soilCallCore(L, "native_village_store_fields", 2, 1) || !lua_istable(L, -1))
		return finish_error("crop is outside its approved field");
	const int village = lua_gettop(L);
	lua_pushvalue(L, village);
	lua_pushvalue(L, area_id);
	if (!soilCallApi(L, api, "area_for", 2, 1) || !lua_istable(L, -1))
		return finish_error("crop is outside its approved field");
	const int area = lua_gettop(L);
	lua_getfield(L, area, "kind");
	const bool field_area = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "field";
	lua_pop(L, 1);
	lua_pushvalue(L, village);
	lua_pushvalue(L, soil);
	lua_pushvalue(L, area_id);
	if (!soilCallApi(L, api, "in_approved_area", 3, 1) || !lua_toboolean(L, -1) ||
			!field_area)
		return finish_error("crop is outside its approved field");
	lua_pop(L, 1);
	lua_getfield(L, area, "actor");
	const int actor = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	lua_pushliteral(L, "farming:seed_wheat");
	if (!soilCallApi(L, api, "find_unreserved_stockpile_slot", 3, 1) ||
			!lua_toboolean(L, -1))
		return finish_error("no reserved seed or field");
	const int seed_index = lua_gettop(L);
	lua_Number x = 0, y = 0, z = 0;
	if (!soilPosition(L, soil, &x, &y, &z))
		return finish_error("crop is outside its approved field");
	soilPushPosition(L, x, y + 1, z);
	const int work = lua_gettop(L);
	const bool planned = lua_toboolean(L, 4) != 0;
	if (planned) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, work);
		if (!soilCallApi(L, api, "is_gather_site_avoided", 2, 1) || lua_toboolean(L, -1))
			return finish_error("crop temporarily avoided");
		lua_pop(L, 1);
	}
	lua_pushvalue(L, work);
	if (!soilCallCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1))
		return finish_error("crop not mature or unloaded");
	const int crop_node = lua_gettop(L);
	lua_pushvalue(L, soil);
	if (!soilCallCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1))
		return finish_error("crop soil is not wet or loaded");
	const int soil_node = lua_gettop(L);
	lua_getfield(L, crop_node, "name");
	const bool mature = lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "farming:wheat_8";
	lua_pop(L, 1);
	lua_getfield(L, soil_node, "name");
	const bool wet_soil = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "farming:soil_wet";
	lua_pop(L, 1);
	if (!mature)
		return finish_error("crop not mature or unloaded");
	if (!wet_soil)
		return finish_error("crop soil is not wet or loaded");
	lua_getfield(L, api, "find_standing");
	if (!lua_isfunction(L, -1))
		return finish_error("no safe harvest position");
	lua_pushvalue(L, work);
	lua_pushvalue(L, actor);
	lua_pushnil(L);
	lua_pushcfunction(L, l_soilStandingFeet);
	lua_call(L, 4, 1);
	if (!lua_istable(L, -1))
		return finish_error("no safe harvest position");
	const int standing = lua_gettop(L);
	lua_pushvalue(L, standing);
	lua_pushvalue(L, work);
	if (!soilCallApi(L, api, "line_to_node_clear", 2, 1) || !lua_toboolean(L, -1))
		return finish_error("crop approach obstructed");
	lua_pop(L, 1);
	lua_createtable(L, 0, 3);
	lua_pushliteral(L, "wheat");
	lua_setfield(L, -2, "adapter");
	lua_pushliteral(L, "farmer");
	lua_setfield(L, -2, "role");
	lua_pushliteral(L, "farming:seed_wheat");
	lua_setfield(L, -2, "seed");
	lua_createtable(L, 0, 1);
	lua_createtable(L, 0, 3);
	lua_pushvalue(L, seed_index);
	lua_setfield(L, -2, "index");
	lua_pushliteral(L, "farming:seed_wheat");
	lua_setfield(L, -2, "name");
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "count");
	lua_setfield(L, -2, "sapling_reservation");
	lua_setfield(L, -2, "fields");
	const int managed = lua_gettop(L);
	lua_getfield(L, crop_node, "name");
	const int node_name = lua_gettop(L);
	lua_getfield(L, api, "queue_gather");
	if (!lua_isfunction(L, -1))
		return finish_error("could not queue crop harvest");
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, area_id);
	lua_pushvalue(L, work);
	lua_pushvalue(L, standing);
	lua_pushvalue(L, node_name);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, node_name);
	lua_pushvalue(L, managed);
	lua_call(L, 8, 1);
	if (!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	const int job_id = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, job_id);
	if (!soilCallCore(L, "native_village_store_job", 2, 1))
		lua_pushnil(L);
	const int job = lua_gettop(L);
	lua_pushvalue(L, job);
	lua_pushvalue(L, job_id);
	return 2;
}
