// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <string>

namespace
{

void pushStringified(lua_State *L, int index)
{
	if (index < 0 && index > LUA_REGISTRYINDEX)
		index = lua_gettop(L) + index + 1;
	lua_getglobal(L, "tostring");
	lua_pushvalue(L, index);
	lua_call(L, 1, 1);
}

bool validGoalKind(const char *text, size_t length, size_t limit)
{
	if (length == 0 || length > limit)
		return false;
	for (size_t i = 0; i < length; ++i) {
		const unsigned char value = static_cast<unsigned char>(text[i]);
		if (!std::isalnum(value) && value != '_' && value != ':' && value != '/' &&
				value != '-' && value != '.')
			return false;
	}
	return true;
}

void installDispatch(lua_State *L, int api, const char *method, const char *native_name,
		bool pass_api, lua_CFunction function)
{
	lua_pushvalue(L, api);
	lua_pushstring(L, native_name);
	lua_pushboolean(L, pass_api);
	lua_pushcclosure(L, function, 3);
	lua_setfield(L, api, method);
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_goal_tree_dispatch(lua_State *L)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, lua_tostring(L, lua_upvalueindex(2)));
	lua_remove(L, -2);
	int argument_count = 0;
	if (lua_toboolean(L, lua_upvalueindex(3))) {
		lua_pushvalue(L, lua_upvalueindex(1));
		++argument_count;
	}
	for (int index = 1; index <= base; ++index) {
		lua_pushvalue(L, index);
		++argument_count;
	}
	lua_call(L, argument_count, LUA_MULTRET);
	return lua_gettop(L) - base;
}

int ModApiFmVillagePlanning::l_native_village_goal_tree_register_handler(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TFUNCTION) {
		lua_pushboolean(L, false);
		return 1;
	}
	size_t length = 0;
	const char *kind = lua_tolstring(L, 1, &length);
	const size_t limit = static_cast<size_t>(lua_tointeger(L, lua_upvalueindex(2)));
	if (!validGoalKind(kind, length, limit)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_gettable(L, lua_upvalueindex(1));
	if (!lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_settable(L, lua_upvalueindex(1));
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_goal_tree_reconcile_one(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	const int base = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "_load");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "goal planner unavailable");
		return 2;
	}
	const int village = lua_gettop(L);
	lua_getfield(L, village, "goals");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "goal planner unavailable");
		return 2;
	}
	lua_pushvalue(L, 2);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "goal planner unavailable");
		return 2;
	}
	const int goal = lua_gettop(L);
	lua_getfield(L, goal, "kind");
	lua_gettable(L, lua_upvalueindex(2));
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "goal planner unavailable");
		return 2;
	}
	const int planner = lua_gettop(L);
	double budget_number = 8.0;
	if (base >= 3 && lua_isnumber(L, 3))
		budget_number = lua_tonumber(L, 3);
	if (!std::isfinite(budget_number))
		budget_number = 8.0;
	const lua_Integer budget =
			static_cast<lua_Integer>(std::clamp(std::floor(budget_number), 1.0, 256.0));
	lua_pushvalue(L, planner);
	lua_getfield(L, lua_upvalueindex(1), "_copy");
	lua_pushvalue(L, village);
	lua_call(L, 1, 1);
	lua_getfield(L, lua_upvalueindex(1), "_copy");
	lua_pushvalue(L, goal);
	lua_call(L, 1, 1);
	lua_pushinteger(L, budget);
	if (lua_pcall(L, 3, 2, 0) != 0) {
		pushStringified(L, -1);
		const char *message = lua_tostring(L, -1);
		const std::string error = message ? message : "goal planner failed";
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	const int plan = lua_gettop(L) - 1;
	const int planner_error = lua_gettop(L);
	if (!lua_istable(L, plan)) {
		std::string error = "planner returned no plan";
		if (!lua_isnil(L, planner_error) && lua_toboolean(L, planner_error)) {
			pushStringified(L, planner_error);
			const char *message = lua_tostring(L, -1);
			if (message)
				error = message;
		}
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	const int before_native = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_reconcile_goal_plan");
	lua_remove(L, -2);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushinteger(L, budget);
	lua_pushvalue(L, plan);
	lua_call(L, 5, LUA_MULTRET);
	return lua_gettop(L) - before_native;
}

int ModApiFmVillagePlanning::l_native_village_register_goal_tree_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_newtable(L);
	lua_pushvalue(L, -1);
	lua_setfield(L, 1, "_goal_planners");
	const int planners = lua_gettop(L);
	lua_newtable(L);
	lua_pushvalue(L, -1);
	lua_setfield(L, 1, "_goal_admissions");
	const int admissions = lua_gettop(L);
	const struct
	{
		const char *name;
		int table;
	} registrations[] = {
			{"register_goal_planner", planners}, {"register_goal_admission", admissions}};
	for (const auto &registration : registrations) {
		lua_pushvalue(L, registration.table);
		lua_pushinteger(L, 64);
		lua_pushcclosure(L, l_native_village_goal_tree_register_handler, 2);
		lua_setfield(L, 1, registration.name);
	}
	const struct
	{
		const char *method;
		const char *native;
		bool pass_api;
	} methods[] = {{"upsert_goal", "native_village_upsert_goal", true},
			{"admit_goal_jobs", "native_village_admit_goal_jobs", true},
			{"reconcile_goals", "native_village_reconcile_goals", true},
			{"explain_goal", "native_village_explain_goal", true},
			{"record_goal_result", "native_village_record_goal_result", true},
			{"_apply_goal_job_result", "native_village_apply_goal_job_result", true},
			{"_mark_goal_job_queued", "native_village_mark_goal_job_queued", true},
			{"_restore_goal_job_result", "native_village_restore_goal_job_result", false},
			{"ensure_build_project_goal", "native_village_ensure_build_project_goal",
					true},
			{"attach_build_job_goal", "native_village_attach_build_job_goal", true}};
	for (const auto &method : methods)
		installDispatch(L, 1, method.method, method.native, method.pass_api,
				l_native_village_goal_tree_dispatch);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, planners);
	lua_pushcclosure(L, l_native_village_goal_tree_reconcile_one, 2);
	lua_setfield(L, 1, "reconcile_goal");
	return 0;
}
