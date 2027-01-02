// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cstring>
#include <string_view>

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

bool push_api_function(lua_State *L, int api, const char *name)
{
	lua_getfield(L, api, name);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}
} // namespace

int ModApiFmMob::l_native_mob_worker_recovery_reason(lua_State *L)
{
	luaL_checkstack(L, 32, "native worker recovery reason stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_isnil(L, 3) ||
			!lua_isnumber(L, 4) || !lua_istable(L, 5) || !lua_isfunction(L, 6) ||
			!lua_isfunction(L, 7) || !lua_isuserdata(L, 8)) {
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	}
	const int worker = 1;
	const int travel = 2;
	const int reason = 3;
	const lua_Number now = lua_tonumber(L, 4);
	const int api = 5;
	const int postpone = 6;
	const int record_failure = 7;
	const int retry_context = 8;
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1))
		return luaL_error(L, "worker recovery travel has no job table");
	const int job = lua_gettop(L);
	lua_getfield(L, travel, "village");
	const int village = lua_gettop(L);
	lua_getfield(L, travel, "resident");
	const int resident = lua_gettop(L);
	lua_getfield(L, worker, "object");
	const int object = lua_gettop(L);
	const bool position_recovery =
			lua_type(L, reason) == LUA_TSTRING &&
			(std::strcmp(lua_tostring(L, reason), "stuck_position") == 0 ||
					std::strcmp(lua_tostring(L, reason), "embedded") == 0);
	if (position_recovery &&
			push_core_function(L, "native_mob_refresh_recovered_route")) {
		lua_pushvalue(L, api);
		lua_pushvalue(L, travel);
		lua_pushvalue(L, object);
		if (lua_pcall(L, 3, 1, 0) != 0)
			return lua_error(L);
		const bool refreshed_route = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (refreshed_route) {
			lua_pushliteral(L, "routed");
			lua_pushnil(L);
			return 2;
		}
	}

	lua_getfield(L, job, "kind");
	const bool harvested_gather = lua_type(L, -1) == LUA_TSTRING &&
								  std::strcmp(lua_tostring(L, -1), "gather") == 0;
	lua_pop(L, 1);
	lua_getfield(L, job, "harvest_phase");
	const bool harvested = lua_type(L, -1) == LUA_TSTRING &&
						   std::strcmp(lua_tostring(L, -1), "harvested") == 0;
	lua_pop(L, 1);
	bool can_record_pickup = false;
	bool can_abandon_pickup = false;
	if (harvested_gather && harvested) {
		can_record_pickup = push_api_function(L, api, "record_unreachable_pickup");
		if (can_record_pickup)
			lua_pop(L, 1);
		can_abandon_pickup = push_api_function(L, api, "abandon_unreachable_pickup");
		if (can_abandon_pickup)
			lua_pop(L, 1);
	}
	if (can_record_pickup && can_abandon_pickup) {
		lua_newtable(L);
		const int lease = lua_gettop(L);
		lua_getfield(L, job, "id");
		lua_setfield(L, lease, "job_id");
		lua_getfield(L, travel, "token");
		lua_setfield(L, lease, "token");
		if (!push_api_function(L, api, "record_unreachable_pickup"))
			return luaL_error(L, "unreachable pickup record callback disappeared");
		lua_pushvalue(L, village);
		lua_pushvalue(L, resident);
		lua_pushvalue(L, lease);
		lua_pushvalue(L, job);
		if (lua_pcall(L, 4, 1, 0) != 0)
			return lua_error(L);
		const bool enough_failures = lua_isnumber(L, -1) && lua_tonumber(L, -1) >= 3;
		lua_pop(L, 1);
		if (enough_failures && push_api_function(L, api, "abandon_unreachable_pickup")) {
			lua_pushvalue(L, village);
			lua_pushvalue(L, resident);
			lua_pushvalue(L, lease);
			if (lua_pcall(L, 3, 1, 0) != 0)
				return lua_error(L);
			const bool abandoned = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (abandoned) {
				if (!push_api_function(L, api, "end_travel"))
					return luaL_error(L, "worker end_travel callback is unavailable");
				lua_pushvalue(L, travel);
				lua_pushboolean(L, false);
				if (lua_pcall(L, 2, 0, 0) != 0)
					return lua_error(L);
				lua_pushnil(L);
				lua_setfield(L, worker, "travel");
				lua_pushliteral(L, "abandoned");
				lua_pushnil(L);
				return 2;
			}
		}
	}

	lua_pushvalue(L, postpone);
	lua_pushvalue(L, travel);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	const bool record = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, api, "get");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "worker village get callback is unavailable");
	lua_pushvalue(L, village);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	const int saved = lua_gettop(L);
	bool carrying = false;
	if (lua_istable(L, saved)) {
		lua_getfield(L, saved, "residents");
		const int residents = lua_gettop(L);
		if (lua_istable(L, residents)) {
			lua_pushvalue(L, resident);
			lua_gettable(L, residents);
			const int resident_data = lua_gettop(L);
			if (lua_istable(L, resident_data)) {
				lua_getfield(L, resident_data, "transfer");
				carrying = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!carrying) {
					lua_getfield(L, resident_data, "carried");
					carrying = lua_toboolean(L, -1) != 0 &&
							   !(lua_type(L, -1) == LUA_TSTRING &&
									   std::strcmp(lua_tostring(L, -1), "") == 0);
					lua_pop(L, 1);
				}
			}
		}
	}
	lua_getfield(L, job, "kind");
	const bool deliver = lua_type(L, -1) == LUA_TSTRING &&
						 std::strcmp(lua_tostring(L, -1), "deliver") == 0;
	lua_pop(L, 1);
	const lua_Number retry_delay = carrying && deliver ? 15 : 60;
	if (!push_core_function(L, "native_village_retry_key"))
		return luaL_error(L, "native village retry key is unavailable");
	lua_pushvalue(L, village);
	lua_pushvalue(L, job);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const int retry_key = lua_gettop(L);
	if (!push_core_function(L, "native_village_retry_set"))
		return luaL_error(L, "native village retry setter is unavailable");
	lua_pushvalue(L, retry_context);
	lua_pushvalue(L, retry_key);
	lua_pushnumber(L, now + retry_delay);
	if (lua_pcall(L, 3, 1, 0) != 0)
		return lua_error(L);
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
	lua_pushliteral(L, "released");
	lua_pushnumber(L, retry_delay);
	return 2;
}
