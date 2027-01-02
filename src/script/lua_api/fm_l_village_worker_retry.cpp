// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <cstring>

namespace
{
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

bool push_api_callback(lua_State *L, int api, const char *name)
{
	lua_getfield(L, api, name);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}
} // namespace

int ModApiFmMob::l_native_village_worker_postpone(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker postpone stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 3) || !lua_isuserdata(L, 4) ||
			!lua_isnumber(L, 5)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int travel = 1;
	const int resident_scoped = lua_toboolean(L, 2);
	const int api = 3;
	const int retry_context = 4;
	const lua_Number retry_now = lua_tonumber(L, 5);
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int job = lua_gettop(L);
	lua_getfield(L, travel, "village");
	const int village = lua_gettop(L);
	lua_getfield(L, travel, "resident");
	const int resident = lua_gettop(L);
	lua_getfield(L, travel, "token");
	const int token = lua_gettop(L);
	lua_getfield(L, job, "id");
	const int job_id = lua_gettop(L);
	lua_getfield(L, job, "actor");
	const int actor = lua_gettop(L);
	lua_getfield(L, job, "kind");
	const bool returns_seed =
			lua_type(L, -1) == LUA_TSTRING &&
			(std::strcmp(lua_tostring(L, -1), "replant") == 0 ||
					std::strcmp(lua_tostring(L, -1), "plant_crop") == 0 ||
					std::strcmp(lua_tostring(L, -1), "plant_wheat") == 0);
	lua_pop(L, 1);
	if (returns_seed && push_api_callback(L, api, "return_unplanted_seed")) {
		lua_pushvalue(L, village);
		lua_pushvalue(L, resident);
		lua_pushvalue(L, job_id);
		lua_pushvalue(L, actor);
		lua_pushvalue(L, token);
		if (lua_pcall(L, 5, 1, 0) != 0)
			return lua_error(L);
		const bool seed_returned = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (seed_returned) {
			lua_pushboolean(L, false);
			return 1;
		}
	}

	lua_pushvalue(L, job);
	lua_pushvalue(L, resident);
	lua_pushboolean(L, resident_scoped);
	if (!invoke_core(L, "native_village_postpone_retry", 3, 2))
		return lua_error(L);
	const int resident_delay = lua_gettop(L) - 1;
	const int job_delay = lua_gettop(L);
	if (lua_tonumber(L, resident_delay) > 0) {
		lua_pushvalue(L, village);
		lua_pushvalue(L, job);
		lua_pushvalue(L, resident);
		if (!invoke_core(L, "native_village_retry_key", 3, 1))
			return lua_error(L);
		const int key = lua_gettop(L);
		lua_pushvalue(L, retry_context);
		lua_pushvalue(L, key);
		lua_pushnumber(L, retry_now + lua_tonumber(L, resident_delay));
		if (!invoke_core(L, "native_village_retry_set", 3, 1))
			return lua_error(L);
		lua_pop(L, 2);
	}
	if (lua_tonumber(L, job_delay) > 0) {
		lua_pushvalue(L, village);
		lua_pushvalue(L, job);
		if (!invoke_core(L, "native_village_retry_key", 2, 1))
			return lua_error(L);
		const int key = lua_gettop(L);
		lua_pushvalue(L, retry_context);
		lua_pushvalue(L, key);
		lua_pushnumber(L, retry_now + lua_tonumber(L, job_delay));
		if (!invoke_core(L, "native_village_retry_set", 3, 1))
			return lua_error(L);
		lua_pop(L, 2);
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_travel_retry(lua_State *L)
{
	luaL_checkstack(L, 28, "native worker travel retry stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isboolean(L, 4) || !lua_istable(L, 5) || !lua_isuserdata(L, 6)) {
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	}
	const int travel = 2;
	const lua_Number now = lua_tonumber(L, 3);
	const bool released = lua_toboolean(L, 4) != 0;
	const int api = 5;
	const int retry_context = 6;
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	}
	const int job = lua_gettop(L);
	lua_getfield(L, travel, "village");
	const int village = lua_gettop(L);
	lua_getfield(L, travel, "resident");
	const int resident = lua_gettop(L);
	lua_getfield(L, job, "id");
	const int job_id = lua_gettop(L);
	lua_getfield(L, job, "kind");
	const int kind = lua_gettop(L);

	lua_pushnil(L);
	int route_failures = lua_gettop(L);
	const bool is_gather = lua_type(L, kind) == LUA_TSTRING &&
						   std::strcmp(lua_tostring(L, kind), "gather") == 0;
	if (released && is_gather && push_api_callback(L, api, "get")) {
		lua_pushvalue(L, village);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const int saved = lua_gettop(L);
		if (lua_istable(L, saved)) {
			lua_getfield(L, saved, "jobs");
			const int saved_jobs = lua_gettop(L);
			if (lua_istable(L, saved_jobs) &&
					push_core_function(L, "native_mob_job_index")) {
				lua_pushvalue(L, saved_jobs);
				lua_pushvalue(L, job_id);
				if (lua_pcall(L, 2, 1, 0) == 0) {
					const bool numeric_index = lua_type(L, -1) == LUA_TNUMBER &&
											   std::isfinite(lua_tonumber(L, -1));
					const lua_Number index_number =
							numeric_index ? lua_tonumber(L, -1) : 0;
					const lua_Number max_index = lua_objlen(L, saved_jobs);
					if (numeric_index && index_number >= 1 && index_number <= max_index &&
							std::floor(index_number) == index_number) {
						const lua_Integer index = static_cast<lua_Integer>(index_number);
						lua_rawgeti(L, saved_jobs, index);
						if (lua_istable(L, -1)) {
							lua_getfield(L, -1, "route_failure_count");
							if (lua_isnumber(L, -1)) {
								lua_replace(L, route_failures);
							} else {
								lua_pop(L, 1);
							}
							lua_pop(L, 1);
						} else {
							lua_pop(L, 1);
						}
					} else {
						lua_pop(L, 1);
					}
				} else {
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (released && lua_isnil(L, route_failures) &&
			push_core_function(L, "native_village_store_record_route_failure")) {
		lua_pushvalue(L, village);
		lua_pushvalue(L, job_id);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		lua_replace(L, route_failures);
	}
	if (!lua_toboolean(L, route_failures)) {
		lua_getfield(L, job, "route_failure_count");
		const lua_Number previous = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
		lua_pop(L, 1);
		lua_pushnumber(L, previous + 1);
		lua_replace(L, route_failures);
	}
	if (!push_core_function(L, "native_village_blocked_route_delay"))
		return luaL_error(L, "native blocked route delay is unavailable");
	lua_pushvalue(L, route_failures);
	if (lua_pcall(L, 1, 2, 0) != 0)
		return lua_error(L);
	const int route_delay = lua_gettop(L) - 1;
	const int normalized_failures = lua_gettop(L);

	lua_newtable(L);
	const int retry_job = lua_gettop(L);
	lua_pushvalue(L, job_id);
	lua_setfield(L, retry_job, "id");
	lua_pushvalue(L, kind);
	lua_setfield(L, retry_job, "kind");
	lua_pushvalue(L, village);
	lua_pushvalue(L, retry_job);
	lua_pushvalue(L, resident);
	if (!invoke_core(L, "native_village_retry_key", 3, 1))
		return lua_error(L);
	const int retry_key = lua_gettop(L);
	lua_pushvalue(L, retry_context);
	lua_pushvalue(L, retry_key);
	lua_pushnumber(L, now + lua_tonumber(L, route_delay));
	if (!invoke_core(L, "native_village_retry_set", 3, 1))
		return lua_error(L);
	lua_pop(L, 1);
	lua_pushvalue(L, normalized_failures);
	lua_pushvalue(L, route_delay);
	return 2;
}

int ModApiFmMob::l_native_mob_worker_fail_travel(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker travel failure stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_istable(L, 4) || !lua_isfunction(L, 5) || !lua_isfunction(L, 6) ||
			!lua_isuserdata(L, 7) || lua_type(L, 8) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 5;
	}
	const int worker = 1;
	const int travel = 2;
	const lua_Number now = lua_tonumber(L, 3);
	const int api = 4;
	const int postpone = 5;
	const int record_failure = 6;
	const int retry_context = 7;
	const int status = 8;
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1))
		return luaL_error(L, "worker travel has no job table");
	const int job = lua_gettop(L);
	if (!push_core_function(L, "native_mob_execution_step"))
		return luaL_error(L, "native worker execution step is unavailable");
	lua_getfield(L, travel, "village");
	lua_getfield(L, travel, "resident");
	lua_getfield(L, job, "id");
	lua_getfield(L, travel, "token");
	lua_pushnumber(L, now);
	lua_pushvalue(L, status);
	if (lua_pcall(L, 6, 1, 0) != 0)
		return lua_error(L);
	const bool has_native_action = lua_toboolean(L, -1) != 0;
	const bool keep_native_travel = has_native_action && lua_type(L, -1) == LUA_TSTRING &&
									std::strcmp(lua_tostring(L, -1), "travel") == 0;
	lua_pop(L, 1);
	if (keep_native_travel) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 5;
	}
	if (!has_native_action && std::strcmp(lua_tostring(L, status), "moving") == 0) {
		lua_getfield(L, worker, "started");
		const lua_Number started = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
		lua_pop(L, 1);
		if (now - started <= 60) {
			lua_pushboolean(L, false);
			lua_pushboolean(L, false);
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushnil(L);
			return 5;
		}
	}
	lua_getfield(L, job, "managed_adapter");
	const bool resident_scoped = lua_type(L, -1) != LUA_TSTRING ||
								 std::strcmp(lua_tostring(L, -1), "stuck_path_cut") != 0;
	lua_pop(L, 1);
	lua_pushvalue(L, postpone);
	lua_pushvalue(L, travel);
	lua_pushboolean(L, resident_scoped);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const bool record = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!push_api_callback(L, api, "end_travel"))
		return luaL_error(L, "worker end_travel callback is unavailable");
	lua_pushvalue(L, travel);
	lua_pushboolean(L, false);
	if (lua_pcall(L, 2, 2, 0) != 0)
		return lua_error(L);
	const int released = lua_gettop(L) - 1;
	const int release_error = lua_gettop(L);
	if (lua_toboolean(L, released) && record) {
		lua_pushvalue(L, record_failure);
		lua_pushvalue(L, travel);
		if (lua_pcall(L, 1, 0, 0) != 0)
			return lua_error(L);
	}
	lua_pushcfunction(L, l_native_mob_worker_travel_retry);
	lua_pushvalue(L, worker);
	lua_pushvalue(L, travel);
	lua_pushnumber(L, now);
	lua_pushboolean(L, lua_toboolean(L, released));
	lua_pushvalue(L, api);
	lua_pushvalue(L, retry_context);
	if (lua_pcall(L, 6, 2, 0) != 0)
		return lua_error(L);
	const int route_failures = lua_gettop(L) - 1;
	const int route_delay = lua_gettop(L);
	lua_pushboolean(L, true);
	lua_pushvalue(L, released);
	lua_pushvalue(L, release_error);
	lua_pushvalue(L, route_failures);
	lua_pushvalue(L, route_delay);
	return 5;
}
