// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <initializer_list>
#include <vector>

namespace
{

int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

std::vector<int> pinArguments(lua_State *L, std::initializer_list<int> arguments)
{
	std::vector<int> result;
	result.reserve(arguments.size());
	for (int argument : arguments)
		result.push_back(absoluteIndex(L, argument));
	return result;
}

bool callField(lua_State *L, int table, const char *field,
		std::initializer_list<int> arguments, int results)
{
	const std::vector<int> pinned = pinArguments(L, arguments);
	table = absoluteIndex(L, table);
	lua_getfield(L, table, field);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	for (int argument : pinned)
		lua_pushvalue(L, argument);
	lua_call(L, static_cast<int>(pinned.size()), results);
	return true;
}

bool callApi(lua_State *L, const char *field, std::initializer_list<int> arguments,
		int results)
{
	return callField(L, lua_upvalueindex(1), field, arguments, results);
}

bool callDependency(lua_State *L, const char *field, std::initializer_list<int> arguments,
		int results)
{
	return callField(L, lua_upvalueindex(3), field, arguments, results);
}

bool callCore(lua_State *L, const char *field, std::initializer_list<int> arguments,
		int results)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	if (!callField(L, -1, field, arguments, results)) {
		lua_settop(L, base);
		return false;
	}
	lua_remove(L, base + 1);
	return true;
}

bool sameField(lua_State *L, int table, const char *field, int value)
{
	table = absoluteIndex(L, table);
	value = absoluteIndex(L, value);
	lua_getfield(L, table, field);
	const bool equal = lua_rawequal(L, -1, value);
	lua_pop(L, 1);
	return equal;
}

void pushFalse(lua_State *L)
{
	lua_pushboolean(L, false);
}

bool setTaskTarget(lua_State *L, int object, int target, int reach)
{
	object = absoluteIndex(L, object);
	target = absoluteIndex(L, target);
	reach = absoluteIndex(L, reach);
	const int base = lua_gettop(L);
	if (!callCore(L, "set_native_mob_task_target", {object, target, reach}, 1))
		return false;
	const bool started = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return started;
}

bool clearTaskTarget(lua_State *L, int object)
{
	object = absoluteIndex(L, object);
	const int base = lua_gettop(L);
	lua_pushnil(L);
	const int no_target = absoluteIndex(L, -1);
	if (!callCore(L, "set_native_mob_task_target", {object, no_target}, 1)) {
		lua_settop(L, base);
		return false;
	}
	const bool cleared = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return cleared;
}

} // namespace

int ModApiFmMob::l_native_mob_retarget_work_api(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TUSERDATA || !lua_istable(L, 2) ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TSTRING)
		return (pushFalse(L), 1);
	lua_pushboolean(L, true);
	const int validate_reach = absoluteIndex(L, -1);
	if (!callDependency(L, "position", {2, validate_reach}, 1))
		return (pushFalse(L), 1);
	const bool valid_target = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	if (!valid_target)
		return (pushFalse(L), 1);
	const int workers = absoluteIndex(L, lua_upvalueindex(2));
	if (!lua_istable(L, workers))
		return (pushFalse(L), 1);
	for (int worker_index = 1; worker_index <= static_cast<int>(lua_objlen(L, workers));
			++worker_index) {
		lua_rawgeti(L, workers, worker_index);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int worker = absoluteIndex(L, -1);
		if (!sameField(L, worker, "object", 1) || !sameField(L, worker, "village", 3) ||
				!sameField(L, worker, "resident", 4)) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, worker, "travel");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		const int travel = absoluteIndex(L, -1);
		lua_getfield(L, travel, "job");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 3);
			continue;
		}
		const int travel_job = absoluteIndex(L, -1);
		lua_getfield(L, travel_job, "id");
		const int job_id = absoluteIndex(L, -1);
		lua_getfield(L, travel, "token");
		const int token = absoluteIndex(L, -1);
		if (!callApi(L, "has_job_lease", {3, 4, job_id, token}, 1)) {
			lua_settop(L, worker - 1);
			return (pushFalse(L), 1);
		}
		const bool lease_held = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!lease_held) {
			lua_settop(L, worker - 1);
			return (pushFalse(L), 1);
		}
		lua_getfield(L, travel_job, "target");
		const int previous_target = absoluteIndex(L, -1);
		if (!callDependency(L, "load", {3}, 1) || !lua_istable(L, -1)) {
			lua_settop(L, worker - 1);
			return (pushFalse(L), 1);
		}
		const int village = absoluteIndex(L, -1);
		lua_getfield(L, village, "jobs");
		const int jobs = absoluteIndex(L, -1);
		int queued_job = 0;
		if (lua_istable(L, jobs)) {
			for (int index = 1; index <= static_cast<int>(lua_objlen(L, jobs)); ++index) {
				lua_rawgeti(L, jobs, index);
				if (lua_istable(L, -1) && sameField(L, -1, "id", job_id)) {
					queued_job = absoluteIndex(L, -1);
					break;
				}
				lua_pop(L, 1);
			}
		}
		if (!queued_job) {
			lua_settop(L, worker - 1);
			return (pushFalse(L), 1);
		}
		lua_getfield(L, queued_job, "target");
		const int original_queued_target = absoluteIndex(L, -1);
		if (!callDependency(L, "copy", {original_queued_target}, 1)) {
			lua_settop(L, worker - 1);
			return (pushFalse(L), 1);
		}
		const int queued_target = absoluteIndex(L, -1);
		int waypoints = 0;
		lua_getfield(L, travel, "waypoints");
		const bool was_waypoint_travel = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (was_waypoint_travel) {
			lua_getfield(L, lua_upvalueindex(1), "quarry_descent_travel_waypoints");
			if (lua_isfunction(L, -1)) {
				const int waypoint_function = absoluteIndex(L, -1);
				lua_getfield(L, 1, "get_pos");
				if (lua_isfunction(L, -1)) {
					lua_pushvalue(L, 1);
					lua_call(L, 1, 1);
				} else {
					lua_pop(L, 1);
					lua_pushnil(L);
				}
				const int origin = absoluteIndex(L, -1);
				lua_pushvalue(L, 3);
				lua_pushvalue(L, origin);
				lua_pushvalue(L, 2);
				lua_call(L, 3, 1);
				waypoints = absoluteIndex(L, -1);
				(void)waypoint_function;
			} else {
				lua_pop(L, 1);
			}
		}
		int movement_target = 2;
		if (waypoints && lua_istable(L, waypoints)) {
			lua_rawgeti(L, waypoints, 1);
			if (!lua_isnil(L, -1))
				movement_target = absoluteIndex(L, -1);
			else
				lua_pop(L, 1);
		}
		lua_Number movement_reach =
				waypoints && lua_istable(L, waypoints)
						? 1.0
						: (lua_isnoneornil(L, 5) ? 1.0 : lua_tonumber(L, 5));
		const int base = lua_gettop(L);
		lua_pushnumber(L, movement_reach);
		const int reach = absoluteIndex(L, -1);
		if (!clearTaskTarget(L, 1)) {
			lua_settop(L, worker - 1);
			return (pushFalse(L), 1);
		}
		if (!setTaskTarget(L, 1, movement_target, reach)) {
			lua_getfield(L, travel, "reach");
			const lua_Number old_reach = lua_toboolean(L, -1) ? lua_tonumber(L, -1) : 1.0;
			lua_pop(L, 1);
			lua_pushnumber(L, old_reach);
			const int rollback_reach = absoluteIndex(L, -1);
			setTaskTarget(L, 1, previous_target, rollback_reach);
			lua_settop(L, worker - 1);
			return (pushFalse(L), 1);
		}
		if (!callDependency(L, "copy", {2}, 1)) {
			lua_settop(L, base);
			lua_pushnil(L);
		}
		const int new_target = absoluteIndex(L, -1);
		lua_pushvalue(L, new_target);
		lua_setfield(L, queued_job, "target");
		if (!callDependency(L, "save", {village}, 1) || !lua_toboolean(L, -1)) {
			lua_settop(L, base);
			lua_pushvalue(L, queued_target);
			lua_setfield(L, queued_job, "target");
			clearTaskTarget(L, 1);
			lua_getfield(L, travel, "reach");
			const lua_Number old_reach = lua_toboolean(L, -1) ? lua_tonumber(L, -1) : 1.0;
			lua_pop(L, 1);
			lua_pushnumber(L, old_reach);
			const int rollback_reach = absoluteIndex(L, -1);
			setTaskTarget(L, 1, previous_target, rollback_reach);
			lua_settop(L, worker - 1);
			return (pushFalse(L), 1);
		}
		lua_settop(L, base);
		if (callDependency(L, "expire", {3}, 2) && lua_istable(L, -2)) {
			const int active = absoluteIndex(L, -2);
			lua_pushvalue(L, job_id);
			lua_gettable(L, active);
			if (lua_istable(L, -1) && sameField(L, -1, "token", token)) {
				if (callDependency(L, "copy", {2}, 1))
					lua_setfield(L, -2, "target");
			}
		}
		lua_settop(L, base);
		if (!callCore(L, "get_us_time", {}, 1)) {
			lua_settop(L, worker - 1);
			return (pushFalse(L), 1);
		}
		const lua_Number started = lua_tonumber(L, -1) / 1000000.0;
		lua_settop(L, base);
		lua_pushnumber(L, started);
		const int started_index = absoluteIndex(L, -1);
		lua_pushvalue(L, started_index);
		lua_setfield(L, worker, "started");
		if (callCore(L, "native_mob_execution_retarget",
					{3, 4, job_id, token, started_index}, 1)) {
			const bool retargeted = lua_toboolean(L, -1) != 0;
			lua_settop(L, base);
			if (!retargeted) {
				clearTaskTarget(L, 1);
				lua_settop(L, worker - 1);
				return (pushFalse(L), 1);
			}
		}
		if (!callDependency(L, "copy", {2}, 1))
			lua_pushvalue(L, 2);
		lua_setfield(L, travel_job, "target");
		if (waypoints)
			lua_pushvalue(L, waypoints);
		else
			lua_pushnil(L);
		lua_setfield(L, travel, "waypoints");
		if (waypoints && lua_istable(L, waypoints))
			lua_pushinteger(L, 1);
		else
			lua_pushnil(L);
		lua_setfield(L, travel, "waypoint_index");
		lua_getfield(L, travel_job, "reach");
		const lua_Number final_reach =
				!lua_toboolean(L, 5) ? (lua_toboolean(L, -1) ? lua_tonumber(L, -1) : 1.0)
									 : lua_tonumber(L, 5);
		lua_pop(L, 1);
		lua_pushnumber(L, final_reach);
		lua_setfield(L, travel, "final_reach");
		lua_settop(L, worker - 1);
		lua_pushboolean(L, true);
		return 1;
	}
	pushFalse(L);
	return 1;
}

int ModApiFmMob::l_native_mob_register_retarget_work_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushcclosure(L, l_native_mob_retarget_work_api, 3);
	lua_setfield(L, 1, "retarget_work");
	lua_pushboolean(L, 1);
	return 1;
}
