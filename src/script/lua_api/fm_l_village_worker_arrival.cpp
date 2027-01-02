// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <string_view>

namespace
{
bool push_api_function(lua_State *L, int api, const char *name)
{
	lua_getfield(L, api, name);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}

bool push_core_function(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}

bool invoke_core(lua_State *L, const char *name, int argument_count, int result_count)
{
	if (!push_core_function(L, name))
		return false;
	lua_insert(L, lua_gettop(L) - argument_count);
	return lua_pcall(L, argument_count, result_count, 0) == 0;
}

} // namespace

int ModApiFmMob::l_native_mob_worker_arrival_preempt(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker arrival preemption stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isboolean(L, 4) || !lua_isboolean(L, 5)) {
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	}
	const int worker = 1;
	const int travel = 2;
	const int api = 3;
	const bool cargo_was_checked = lua_toboolean(L, 4) != 0;
	const bool cached_cargo_return = lua_toboolean(L, 5) != 0;
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	}
	const int job = lua_gettop(L);
	lua_getfield(L, job, "kind");
	const int kind = lua_gettop(L);
	lua_getfield(L, worker, "village");
	const int village = lua_gettop(L);
	lua_getfield(L, worker, "resident");
	const int resident = lua_gettop(L);
	lua_getfield(L, worker, "object");
	const int object = lua_gettop(L);
	const char *reason = nullptr;
	if (lua_type(L, kind) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, kind)) == "process") {
		if (push_api_function(L, api, "processing_conflicts_with_build")) {
			lua_pushvalue(L, job);
			lua_pushvalue(L, village);
			if (lua_pcall(L, 2, 1, 0) != 0)
				return lua_error(L);
			const bool conflicts = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (conflicts)
				reason = "active build reserves recipe inputs";
		}
	}
	if (!reason && lua_type(L, kind) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, kind)) != "deliver") {
		bool quarry_escape = false;
		if (std::string_view(lua_tostring(L, kind)) == "gather") {
			lua_getfield(L, job, "managed_adapter");
			const bool adapter_matches =
					lua_type(L, -1) == LUA_TSTRING &&
					std::string_view(lua_tostring(L, -1)) == "quarry_escape";
			lua_pop(L, 1);
			lua_getfield(L, job, "resident");
			lua_getfield(L, worker, "resident");
			const bool resident_matches = lua_equal(L, -1, -2);
			lua_pop(L, 2);
			quarry_escape = adapter_matches && resident_matches;
		}
		bool cargo_return = cargo_was_checked && cached_cargo_return;
		if (!cargo_was_checked && !quarry_escape &&
				push_api_function(L, api, "quarry_cargo_return_needed")) {
			lua_pushvalue(L, village);
			lua_pushvalue(L, resident);
			lua_pushvalue(L, object);
			if (lua_pcall(L, 3, 1, 0) != 0)
				return lua_error(L);
			cargo_return = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		if (!quarry_escape) {
			if (cargo_return)
				reason = "quarry cargo return has priority";
		}
	}
	if (!reason) {
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	}
	if (!push_api_function(L, api, "end_travel"))
		return luaL_error(L, "worker end_travel callback is unavailable");
	lua_pushvalue(L, travel);
	lua_pushboolean(L, false);
	if (lua_pcall(L, 2, 0, 0) != 0)
		return lua_error(L);
	lua_pushnil(L);
	lua_setfield(L, worker, "travel");
	lua_pushvalue(L, kind);
	lua_pushstring(L, reason);
	return 2;
}

int ModApiFmMob::l_native_mob_worker_validate_target(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker target validation stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isfunction(L, 4) || !lua_isfunction(L, 5)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int worker = 1;
	const int travel = 2;
	const int api = 3;
	const int postpone = 4;
	const int record_failure = 5;
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int job = lua_gettop(L);
	lua_getfield(L, job, "target");
	const int target = lua_gettop(L);
	lua_pushvalue(L, target);
	if (!invoke_core(L, "native_mob_safe_node_position", 1, 1))
		return luaL_error(L, "native worker target position check failed");
	const bool safe_position = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	bool target_exists = false;
	if (safe_position) {
		lua_pushvalue(L, target);
		if (!invoke_core(L, "get_node_or_nil", 1, 1))
			return lua_error(L);
		target_exists = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	if (safe_position && target_exists) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, postpone);
	lua_pushvalue(L, travel);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const bool record = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!push_api_function(L, api, "end_travel"))
		return luaL_error(L, "worker end_travel callback is unavailable");
	lua_pushvalue(L, travel);
	lua_pushboolean(L, false);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const bool released = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (released && record) {
		lua_pushvalue(L, record_failure);
		lua_pushvalue(L, travel);
		if (lua_pcall(L, 1, 0, 0) != 0)
			return lua_error(L);
	}
	lua_pushnil(L);
	lua_setfield(L, worker, "travel");
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_refresh_blocked_approach(lua_State *L)
{
	luaL_checkstack(L, 12, "native blocked approach refresh stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int travel = 1;
	const int object = 2;
	const int api = 3;
	lua_getfield(L, travel, "blocked_approach_retry");
	const bool already_retried = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (already_retried) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, true);
	lua_setfield(L, travel, "blocked_approach_retry");
	const char *callbacks[] = {"refresh_gather_standing", "refresh_build_standing",
			"refresh_soil_standing", "refresh_wheat_standing", "refresh_cook_standing",
			"refresh_water_standing", "refresh_bootstrap_standing",
			"refresh_stock_standing"};
	for (const char *callback : callbacks) {
		if (!push_api_function(L, api, callback))
			continue;
		lua_pushvalue(L, travel);
		lua_pushvalue(L, object);
		int argument_count = 2;
		if (std::string_view(callback) == "refresh_build_standing") {
			lua_pushboolean(L, true);
			++argument_count;
		}
		if (lua_pcall(L, argument_count, 1, 0) != 0)
			return lua_error(L);
		const bool refreshed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (refreshed) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_recovery_retry(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker recovery retry stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isfunction(L, 4) || !lua_isfunction(L, 5)) {
		lua_pushboolean(L, false);
		lua_pushnumber(L, 0);
		return 2;
	}
	const int worker = 1;
	const int travel = 2;
	const int api = 3;
	const int postpone = 4;
	const int record_failure = 5;
	lua_getfield(L, travel, "recovery_attempts");
	const lua_Number attempts = (lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0) + 1;
	lua_pop(L, 1);
	lua_pushnumber(L, attempts);
	lua_setfield(L, travel, "recovery_attempts");
	const bool reached_limit = attempts >= 2;
	if (!reached_limit) {
		lua_getfield(L, worker, "object");
		const int object = lua_gettop(L);
		const char *callbacks[] = {"refresh_gather_standing", "refresh_build_standing",
				"refresh_soil_standing", "refresh_wheat_standing",
				"refresh_cook_standing", "refresh_water_standing",
				"refresh_bootstrap_standing", "refresh_stock_standing"};
		bool refreshed = false;
		for (const char *callback : callbacks) {
			if (!push_api_function(L, api, callback))
				continue;
			lua_pushvalue(L, travel);
			lua_pushvalue(L, object);
			if (lua_pcall(L, 2, 1, 0) != 0)
				return lua_error(L);
			refreshed = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (refreshed)
				break;
		}
		if (refreshed) {
			lua_pushboolean(L, false);
			lua_pushnumber(L, attempts);
			return 2;
		}
	}
	bool resident_scoped = true;
	if (reached_limit) {
		lua_getfield(L, travel, "job");
		lua_getfield(L, -1, "managed_adapter");
		resident_scoped = lua_type(L, -1) != LUA_TSTRING ||
						  std::strcmp(lua_tostring(L, -1), "stuck_path_cut") != 0;
		lua_pop(L, 2);
	}
	lua_pushvalue(L, postpone);
	lua_pushvalue(L, travel);
	lua_pushboolean(L, resident_scoped);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const bool record = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!push_api_function(L, api, "end_travel"))
		return luaL_error(L, "worker end_travel callback is unavailable");
	lua_pushvalue(L, travel);
	lua_pushboolean(L, false);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const bool released = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (released && record) {
		lua_pushvalue(L, record_failure);
		lua_pushvalue(L, travel);
		if (lua_pcall(L, 1, 0, 0) != 0)
			return lua_error(L);
	}
	lua_pushnil(L);
	lua_setfield(L, worker, "travel");
	lua_pushboolean(L, reached_limit);
	lua_pushnumber(L, attempts);
	return 2;
}
