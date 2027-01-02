// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cstring>
#include <string>

namespace
{
void replace_error_with_traceback(lua_State *L, int error_index)
{
	if (error_index < 0)
		error_index = lua_gettop(L) + error_index + 1;
	lua_getglobal(L, "tostring");
	lua_pushvalue(L, error_index);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		lua_pushliteral(L, "worker job handler failed");
	}
	const int message = lua_gettop(L);
	lua_getglobal(L, "debug");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "traceback");
		lua_remove(L, -2);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, message);
		lua_pushinteger(L, 2);
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pushvalue(L, message);
		}
	} else {
		lua_pop(L, 1);
		lua_pushvalue(L, message);
	}
	std::size_t length = 0;
	const char *text = lua_tolstring(L, -1, &length);
	const std::string copy =
			text ? std::string(text, length) : std::string("worker job handler failed");
	lua_settop(L, error_index - 1);
	lua_pushlstring(L, copy.data(), copy.size());
}

bool push_api_function(lua_State *L, int api, const char *name)
{
	lua_getfield(L, api, name);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}

bool call_end_travel(lua_State *L, int api, int travel, bool complete, int result_count)
{
	if (!push_api_function(L, api, "end_travel")) {
		lua_pushliteral(L, "worker end_travel callback is unavailable");
		return false;
	}
	lua_pushvalue(L, travel);
	lua_pushboolean(L, complete);
	return lua_pcall(L, 2, result_count, 0) == 0;
}

bool call_travel_callback(lua_State *L, int callback, int travel, int result_count)
{
	lua_pushvalue(L, callback);
	lua_pushvalue(L, travel);
	return lua_pcall(L, 1, result_count, 0) == 0;
}
} // namespace

int ModApiFmMob::l_native_mob_worker_execute_handler(lua_State *L)
{
	luaL_checkstack(L, 28, "native worker handler execution stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isfunction(L, 4) || !lua_istable(L, 5) || !lua_isnumber(L, 7)) {
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		return 3;
	}
	const int worker = 1;
	const int travel = 2;
	const int handlers = 3;
	const int copy_function = 4;
	const int api = 5;
	const int receipt = 6;
	const lua_Number now = lua_tonumber(L, 7);
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		return 3;
	}
	const int job = lua_gettop(L);
	lua_getfield(L, job, "kind");
	lua_gettable(L, handlers);
	const int handler = lua_gettop(L);
	bool ok = true;
	lua_pushvalue(L, copy_function);
	lua_pushvalue(L, job);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		ok = false;
		replace_error_with_traceback(L, -1);
	}
	const int handler_job = lua_gettop(L);
	int result = handler_job;
	if (ok) {
		lua_pushvalue(L, handler);
		lua_pushvalue(L, handler_job);
		lua_getfield(L, worker, "object");
		lua_getfield(L, travel, "village");
		lua_getfield(L, travel, "resident");
		lua_newtable(L);
		const int lease = lua_gettop(L);
		lua_getfield(L, job, "id");
		lua_setfield(L, lease, "job_id");
		lua_getfield(L, travel, "token");
		lua_setfield(L, lease, "token");
		if (lua_pcall(L, 5, 1, 0) != 0) {
			ok = false;
			replace_error_with_traceback(L, -1);
		}
		result = lua_gettop(L);
	}
	int execution_result = 0;
	if (lua_toboolean(L, receipt)) {
		lua_getglobal(L, "core");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "native_mob_execution_finish");
			lua_remove(L, -2);
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
		if (!lua_isfunction(L, -1))
			return luaL_error(L, "native worker execution finish is unavailable");
		lua_getfield(L, travel, "village");
		lua_getfield(L, travel, "resident");
		lua_getfield(L, job, "id");
		lua_getfield(L, travel, "token");
		lua_pushvalue(L, receipt);
		if (ok && lua_toboolean(L, result))
			lua_pushvalue(L, result);
		else
			lua_pushliteral(L, "fail");
		lua_pushnumber(L, now);
		if (lua_pcall(L, 7, 1, 0) != 0)
			return lua_error(L);
		execution_result = lua_gettop(L);
	}
	lua_pushboolean(L, ok);
	lua_pushvalue(L, result);
	if (execution_result)
		lua_pushvalue(L, execution_result);
	else
		lua_pushnil(L);
	return 3;
}

int ModApiFmMob::l_native_mob_worker_finish_arrived(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker arrival completion stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isboolean(L, 3) ||
			!lua_istable(L, 7) || !lua_isfunction(L, 8) || !lua_isfunction(L, 9)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		return 4;
	}
	const int worker = 1;
	const int travel = 2;
	const bool handler_ok = lua_toboolean(L, 3) != 0;
	const int handler_result = 4;
	const int receipt = 5;
	const int execution_result = 6;
	const int api = 7;
	const int postpone = 8;
	const int record_failure = 9;
	const bool has_receipt = lua_toboolean(L, receipt) != 0;
	const bool execution_wait =
			has_receipt
					? (lua_type(L, execution_result) == LUA_TSTRING &&
							  std::strcmp(lua_tostring(L, execution_result), "wait") == 0)
					: (handler_ok && lua_type(L, handler_result) == LUA_TSTRING &&
							  std::strcmp(lua_tostring(L, handler_result), "wait") == 0);
	if (execution_wait) {
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		return 4;
	}
	const bool execution_done =
			has_receipt
					? (lua_type(L, execution_result) == LUA_TSTRING &&
							  std::strcmp(lua_tostring(L, execution_result), "done") == 0)
					: (handler_ok && lua_type(L, handler_result) == LUA_TSTRING &&
							  std::strcmp(lua_tostring(L, handler_result), "done") == 0);
	bool reconciled = false;
	int completion_error = 0;
	int release_error = 0;
	if (execution_done) {
		if (!call_end_travel(L, api, travel, true, 2))
			return lua_error(L);
		const int completed = lua_gettop(L) - 1;
		completion_error = lua_gettop(L);
		if (!lua_toboolean(L, completed)) {
			reconciled = true;
			if (!call_travel_callback(L, postpone, travel, 1))
				return lua_error(L);
			const bool record = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!call_end_travel(L, api, travel, false, 2))
				return lua_error(L);
			const int released = lua_gettop(L) - 1;
			release_error = lua_gettop(L);
			if (lua_toboolean(L, released) && record &&
					!call_travel_callback(L, record_failure, travel, 0))
				return lua_error(L);
		}
	} else {
		if (!call_travel_callback(L, postpone, travel, 1))
			return lua_error(L);
		const bool record = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!call_end_travel(L, api, travel, false, 1))
			return lua_error(L);
		const bool released = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (released && record && !call_travel_callback(L, record_failure, travel, 0))
			return lua_error(L);
	}
	lua_getfield(L, travel, "job");
	const int job = lua_gettop(L);
	lua_getfield(L, job, "managed_adapter");
	const bool quarry_escape = lua_type(L, -1) == LUA_TSTRING &&
							   std::strcmp(lua_tostring(L, -1), "quarry_escape") == 0;
	lua_pop(L, 1);
	if (quarry_escape) {
		lua_pushnil(L);
		lua_setfield(L, worker, "quarry_route_blocked_at");
		lua_pushnil(L);
		lua_setfield(L, worker, "quarry_route_blocked_pos");
	}
	lua_pushnil(L);
	lua_setfield(L, worker, "travel");
	lua_pushboolean(L, false);
	lua_pushboolean(L, reconciled);
	if (completion_error)
		lua_pushvalue(L, completion_error);
	else
		lua_pushnil(L);
	if (release_error)
		lua_pushvalue(L, release_error);
	else
		lua_pushnil(L);
	return 4;
}
