// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

namespace
{
enum class GrowthApiOperation : lua_Integer
{
	CONFIGURE,
	ASSIGN_BEDS,
	SET_ENTRANCE,
	PLAN_FOOD,
	TICK_GROWTH,
	RECRUIT,
	CREATE_SETTLEMENT,
	PLAN_INITIAL_HOUSING,
	PLAN_HOUSING,
	CONSUME_HOUSEHOLD_FOOD,
	RECONCILE_HOUSEHOLD_MEAL,
};

void pushGameTime(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_gametime");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_call(L, 0, 1);
		if (lua_toboolean(L, -1))
			return;
		lua_pop(L, 1);
	} else
		lua_pop(L, 1);
	lua_getglobal(L, "os");
	lua_getfield(L, -1, "time");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1))
		lua_call(L, 0, 1);
	else {
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
	}
}

void pushApiCall(
		lua_State *L, lua_CFunction function, int caller_args, bool meals, bool game_time)
{
	lua_pushcfunction(L, function);
	lua_pushvalue(L, lua_upvalueindex(2));
	for (int index = 1; index <= caller_args; ++index)
		lua_pushvalue(L, index);
	int argument_count = caller_args + 1;
	if (meals) {
		lua_pushvalue(L, lua_upvalueindex(3));
		++argument_count;
	}
	if (game_time) {
		pushGameTime(L);
		++argument_count;
	}
	lua_call(L, argument_count, LUA_MULTRET);
}
} // namespace

int ModApiFmVillagePlanning::l_native_village_growth_api_dispatch(lua_State *L)
{
	const int base = lua_gettop(L);
	const auto operation =
			static_cast<GrowthApiOperation>(lua_tointeger(L, lua_upvalueindex(1)));
	if (operation == GrowthApiOperation::ASSIGN_BEDS) {
		lua_pushcfunction(L, l_native_village_release_orphan_beds);
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_pushvalue(L, 1);
		lua_call(L, 2, 2);
		if (lua_isnil(L, base + 1))
			return lua_gettop(L) - base;
		lua_settop(L, base);
		pushApiCall(L, l_native_village_assign_homeless_beds, 1, false, false);
		return lua_gettop(L) - base;
	}

	switch (operation) {
	case GrowthApiOperation::CONFIGURE:
		pushApiCall(L, l_native_village_configure, 4, false, false);
		break;
	case GrowthApiOperation::SET_ENTRANCE:
		pushApiCall(L, l_native_village_set_entrance, 3, false, false);
		break;
	case GrowthApiOperation::PLAN_FOOD:
		pushApiCall(L, l_native_village_plan_default_food, 1, true, false);
		break;
	case GrowthApiOperation::TICK_GROWTH:
		pushApiCall(L, l_native_village_tick_growth, 1, true, true);
		break;
	case GrowthApiOperation::RECRUIT:
		pushApiCall(L, l_native_village_recruit_resident, 2, true, true);
		break;
	case GrowthApiOperation::CREATE_SETTLEMENT:
		pushApiCall(L, l_native_village_create_settlement, 5, false, false);
		break;
	case GrowthApiOperation::PLAN_INITIAL_HOUSING:
		pushApiCall(L, l_native_village_plan_initial_housing, 1, false, false);
		break;
	case GrowthApiOperation::PLAN_HOUSING:
		pushApiCall(L, l_native_village_plan_default_housing, 1, false, false);
		break;
	case GrowthApiOperation::CONSUME_HOUSEHOLD_FOOD:
		pushApiCall(L, l_native_village_consume_household_food, 2, false, true);
		break;
	case GrowthApiOperation::RECONCILE_HOUSEHOLD_MEAL:
		pushApiCall(L, l_native_village_reconcile_household_meal, 3, false, false);
		break;
	case GrowthApiOperation::ASSIGN_BEDS:
		return 0;
	}
	return lua_gettop(L) - base;
}

int ModApiFmVillagePlanning::l_native_village_growth_register_templates(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_register_builtin_templates);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 1, 2);
	if (!lua_istable(L, -2)) {
		const char *message = lua_type(L, -1) == LUA_TSTRING
									  ? lua_tostring(L, -1)
									  : "could not register native village templates";
		return luaL_error(L, "%s", message);
	}
	lua_pushvalue(L, -2);
	lua_setfield(L, lua_upvalueindex(1), "_house_plank_templates");
	return 0;
}

int ModApiFmVillagePlanning::l_native_village_register_growth_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "_meal_values");
	if (!lua_istable(L, -1))
		return luaL_error(L, "native village growth requires meal values");
	const int meals = lua_gettop(L);

	struct Method
	{
		const char *name;
		GrowthApiOperation operation;
	};
	static constexpr Method methods[] = {
			{"configure_village", GrowthApiOperation::CONFIGURE},
			{"assign_homeless_beds", GrowthApiOperation::ASSIGN_BEDS},
			{"set_village_entrance", GrowthApiOperation::SET_ENTRANCE},
			{"plan_default_food", GrowthApiOperation::PLAN_FOOD},
			{"tick_village_growth", GrowthApiOperation::TICK_GROWTH},
			{"recruit_resident", GrowthApiOperation::RECRUIT},
			{"create_settlement", GrowthApiOperation::CREATE_SETTLEMENT},
			{"plan_initial_housing", GrowthApiOperation::PLAN_INITIAL_HOUSING},
			{"plan_default_housing", GrowthApiOperation::PLAN_HOUSING},
			{"consume_household_food", GrowthApiOperation::CONSUME_HOUSEHOLD_FOOD},
			{"reconcile_household_meal", GrowthApiOperation::RECONCILE_HOUSEHOLD_MEAL},
	};
	for (const Method &method : methods) {
		lua_pushinteger(L, static_cast<lua_Integer>(method.operation));
		lua_pushvalue(L, 1);
		lua_pushvalue(L, meals);
		lua_pushcclosure(L, l_native_village_growth_api_dispatch, 3);
		lua_setfield(L, 1, method.name);
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_on_mods_loaded");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 1);
		lua_pushcclosure(L, l_native_village_growth_register_templates, 1);
		lua_call(L, 1, 0);
	} else {
		lua_pop(L, 1);
		return luaL_error(L, "native village template lifecycle API is unavailable");
	}
	return 0;
}
