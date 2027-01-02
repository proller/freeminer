// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <cmath>
#include <initializer_list>

namespace
{

void pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
}

void pushApiFunction(lua_State *L, const char *name)
{
	lua_getfield(L, lua_upvalueindex(1), name);
}

void pushSectorDataFunction(lua_State *L, const char *name)
{
	lua_getfield(L, lua_upvalueindex(1), "_sector_goal_data");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
}

void pushVillageFields(
		lua_State *L, int id_index, std::initializer_list<const char *> fields)
{
	pushCoreFunction(L, "native_village_store_fields");
	lua_pushvalue(L, id_index);
	lua_createtable(L, static_cast<int>(fields.size()), 0);
	lua_Integer index = 1;
	for (const char *field : fields) {
		lua_pushstring(L, field);
		lua_rawseti(L, -2, index++);
	}
	lua_call(L, 2, 1);
}

int returnCalledValues(lua_State *L, int before_function)
{
	return lua_gettop(L) - before_function;
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_sector_goal_reconcile(lua_State *L)
{
	const int before_function = lua_gettop(L);
	pushCoreFunction(L, "native_village_plan_sector_goal");
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 3, LUA_MULTRET);
	return returnCalledValues(L, before_function);
}

int ModApiFmVillagePlanning::l_native_village_sector_goal_admit(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	pushVillageFields(L, 1,
			{"alarm", "beds", "building_wood", "goal_house_target", "goals", "id",
					"meeting", "pending_house_plot", "population_cap", "projects",
					"residents", "resource_areas", "sectors", "setup_actor"});
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
		return 1;
	}
	const int village = lua_gettop(L);
	lua_getfield(L, village, "goals");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
		return 1;
	}
	lua_pushvalue(L, 2);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
		return 1;
	}
	const int goal = lua_gettop(L);
	lua_getfield(L, goal, "desired");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
		return 1;
	}
	const int desired = lua_gettop(L);
	lua_getfield(L, desired, "sector");
	lua_getfield(L, village, "sectors");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		lua_pushinteger(L, 0);
		return 1;
	}
	lua_pushvalue(L, -2);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
		return 1;
	}
	const int sector = lua_gettop(L);

	pushSectorDataFunction(L, "road_receipt");
	lua_pushvalue(L, village);
	lua_pushvalue(L, sector);
	lua_call(L, 2, 2);
	const int road = lua_gettop(L) - 1;
	const int road_error = lua_gettop(L);
	const bool has_road = lua_toboolean(L, road) != 0;
	if (!has_road) {
		lua_getfield(L, sector, "road_ready");
		const bool road_marked_ready = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (road_marked_ready) {
			lua_pushnil(L);
			lua_pushliteral(L,
					"road receipt is invalid; repair is required before expansion continues");
			return 2;
		}
		lua_getfield(L, village, "pending_house_plot");
		if (lua_istable(L, -1)) {
			const int pending = lua_gettop(L);
			lua_getfield(L, pending, "template");
			const int template_index = lua_gettop(L);
			const int before_function = lua_gettop(L);
			pushApiFunction(L, "plan_plot");
			lua_pushvalue(L, 1);
			lua_pushvalue(L, template_index);
			lua_call(L, 2, LUA_MULTRET);
			return returnCalledValues(L, before_function);
		}
		lua_pop(L, 1);
		const int before_function = lua_gettop(L);
		pushCoreFunction(L, "native_village_request_sector_house");
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushvalue(L, village);
		lua_pushvalue(L, sector);
		lua_pushinteger(L, 1);
		lua_call(L, 4, LUA_MULTRET);
		return returnCalledValues(L, before_function);
	}

	pushSectorDataFunction(L, "houses_receipt");
	lua_pushvalue(L, village);
	lua_pushvalue(L, sector);
	lua_call(L, 2, 2);
	const int houses = lua_gettop(L) - 1;
	const int houses_error = lua_gettop(L);
	if (!lua_toboolean(L, houses)) {
		for (lua_Integer slot = 1; slot <= 4; ++slot) {
			pushSectorDataFunction(L, "house_witness");
			lua_pushvalue(L, village);
			lua_pushvalue(L, sector);
			lua_pushinteger(L, slot);
			lua_call(L, 3, 1);
			const bool has_witness = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!has_witness) {
				const int before_function = lua_gettop(L);
				pushCoreFunction(L, "native_village_request_sector_house");
				lua_pushvalue(L, lua_upvalueindex(1));
				lua_pushvalue(L, village);
				lua_pushvalue(L, sector);
				lua_pushinteger(L, slot);
				lua_call(L, 4, LUA_MULTRET);
				return returnCalledValues(L, before_function);
			}
		}
	}

	lua_getfield(L, desired, "population_target");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		pushSectorDataFunction(L, "population");
		lua_pushvalue(L, village);
		lua_call(L, 1, 1);
	}
	const double target = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	pushSectorDataFunction(L, "population");
	lua_pushvalue(L, village);
	lua_call(L, 1, 1);
	const double population = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (target > population) {
		const int before_function = lua_gettop(L);
		pushCoreFunction(L, "native_village_recruit_sector_candidate");
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushvalue(L, village);
		lua_call(L, 2, LUA_MULTRET);
		const int result_count = returnCalledValues(L, before_function);
		if (result_count == 0)
			return 0;
		const int result = lua_gettop(L) - result_count + 1;
		const bool recruited = lua_toboolean(L, result) != 0;
		if (recruited)
			lua_pushinteger(L, 1);
		else
			lua_pushnil(L);
		if (result_count > 1)
			lua_pushvalue(L, result + 1);
		else
			lua_pushnil(L);
		return 2;
	}
	(void)road_error;
	(void)houses_error;
	lua_pushinteger(L, 0);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_sector_goal_plan_house(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 5) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid sector house request");
		return 2;
	}
	const lua_Number slot_number = lua_tonumber(L, 3);
	const bool slot_valid = std::isfinite(slot_number) &&
							std::floor(slot_number) == slot_number && slot_number >= 1 &&
							slot_number <= 4;
	const lua_Integer slot = slot_valid ? static_cast<lua_Integer>(slot_number) : 0;
	const int base = lua_gettop(L);
	pushApiFunction(L, "_position");
	lua_pushvalue(L, 4);
	lua_call(L, 1, 1);
	const int origin = lua_gettop(L);
	pushVillageFields(
			L, 1, {"goal_house_target", "id", "meeting", "resource_areas", "sectors"});
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "invalid sector house request");
		return 2;
	}
	const int village = lua_gettop(L);
	lua_getfield(L, village, "sectors");
	if (lua_istable(L, -1)) {
		lua_pushvalue(L, 2);
		lua_gettable(L, -2);
		lua_remove(L, -2);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	const int sector = lua_gettop(L);
	pushSectorDataFunction(L, "plots");
	lua_pushvalue(L, village);
	lua_pushvalue(L, 2);
	lua_call(L, 2, 1);
	const int plots = lua_gettop(L);
	if (lua_istable(L, plots) && slot_valid)
		lua_rawgeti(L, plots, slot);
	else
		lua_pushnil(L);
	const int plot = lua_gettop(L);
	bool valid = lua_istable(L, sector) && lua_istable(L, origin) &&
				 lua_istable(L, plot) && lua_type(L, 5) == LUA_TSTRING;
	if (valid) {
		lua_getfield(L, plot, "origin");
		const int plot_origin = lua_gettop(L);
		lua_getfield(L, origin, "x");
		lua_getfield(L, plot_origin, "x");
		const bool same_x = lua_rawequal(L, -1, -2) != 0;
		lua_pop(L, 2);
		lua_getfield(L, origin, "z");
		lua_getfield(L, plot_origin, "z");
		const bool same_z = lua_rawequal(L, -1, -2) != 0;
		lua_pop(L, 3);
		valid = same_x && same_z;
	}
	if (valid) {
		pushApiFunction(L, "sector_for_origin");
		lua_pushvalue(L, village);
		lua_pushvalue(L, origin);
		lua_pushvalue(L, 2);
		lua_call(L, 3, 1);
		valid = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	if (!valid) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "invalid sector house request");
		return 2;
	}

	lua_getfield(L, village, "goal_house_target");
	if (lua_istable(L, -1)) {
		const int current = lua_gettop(L);
		lua_getfield(L, current, "template");
		if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushvalue(L, 5);
		}
		const int template_index = lua_gettop(L);
		const int before_function = lua_gettop(L);
		pushApiFunction(L, "plan_plot");
		lua_pushvalue(L, 1);
		lua_pushvalue(L, template_index);
		lua_call(L, 2, LUA_MULTRET);
		return returnCalledValues(L, before_function);
	}
	lua_pop(L, 1);

	lua_createtable(L, 0, 5);
	const int target = lua_gettop(L);
	lua_pushvalue(L, 2);
	lua_setfield(L, target, "sector_id");
	lua_pushinteger(L, slot);
	lua_setfield(L, target, "slot");
	pushApiFunction(L, "_copy");
	lua_pushvalue(L, origin);
	lua_call(L, 1, 1);
	lua_setfield(L, target, "origin");
	lua_pushvalue(L, 5);
	lua_setfield(L, target, "template");
	if (lua_isboolean(L, 6) && lua_toboolean(L, 6)) {
		lua_pushboolean(L, true);
		lua_setfield(L, target, "sector_grade_retry");
	}
	pushCoreFunction(L, "native_village_store_set_village_fields");
	lua_pushvalue(L, 1);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, target);
	lua_setfield(L, -2, "goal_house_target");
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "could not save sector house target");
		return 2;
	}
	const int before_function = lua_gettop(L);
	pushApiFunction(L, "plan_plot");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 5);
	lua_call(L, 2, LUA_MULTRET);
	return returnCalledValues(L, before_function);
}

int ModApiFmVillagePlanning::l_native_village_sector_goal_reconcile_all(lua_State *L)
{
	const int base = lua_gettop(L);
	pushSectorDataFunction(L, "ensure_all");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 2);
	if (lua_isnil(L, -2))
		return 2;
	lua_settop(L, base);
	const int before_function = lua_gettop(L);
	pushApiFunction(L, "reconcile_goals");
	lua_pushvalue(L, 1);
	if (base >= 2)
		lua_pushvalue(L, 2);
	else
		lua_pushnil(L);
	lua_call(L, 2, LUA_MULTRET);
	return returnCalledValues(L, before_function);
}

int ModApiFmVillagePlanning::l_native_village_register_sector_goals_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "_sector_goal_data");
	luaL_checktype(L, -1, LUA_TTABLE);
	lua_pop(L, 1);
	const struct
	{
		const char *name;
		lua_CFunction function;
	} methods[] = {{"plan_goal_house", l_native_village_sector_goal_plan_house},
			{"reconcile_sector_goals", l_native_village_sector_goal_reconcile_all}};
	for (const auto &method : methods) {
		lua_pushvalue(L, 1);
		lua_pushcclosure(L, method.function, 1);
		lua_setfield(L, 1, method.name);
	}
	lua_getfield(L, 1, "register_goal_planner");
	lua_pushliteral(L, "sector");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_sector_goal_reconcile, 1);
	lua_call(L, 2, 1);
	const bool planner_registered = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!planner_registered)
		return luaL_error(L, "could not register native sector goal planner");
	lua_getfield(L, 1, "register_goal_admission");
	lua_pushliteral(L, "sector");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_sector_goal_admit, 1);
	lua_call(L, 2, 1);
	const bool admission_registered = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!admission_registered)
		return luaL_error(L, "could not register native sector goal admission");
	return 0;
}
