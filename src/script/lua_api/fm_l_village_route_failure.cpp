// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
constexpr lua_Integer FM_ROUTE_FAILURE_MAX = 8;
constexpr lua_Integer FM_ROUTE_FAILURE_SCAN_LIMIT = 4096;
} // namespace

int ModApiFmMob::l_native_village_record_route_failure(lua_State *L)
{
	if (!lua_istable(L, 1) ||
			(lua_type(L, 2) != LUA_TSTRING && lua_type(L, 2) != LUA_TNUMBER)) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	const lua_Integer count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, 1)), FM_ROUTE_FAILURE_SCAN_LIMIT);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 1, index);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "id");
		const bool matches = lua_rawequal(L, -1, 2);
		lua_pop(L, 1);
		if (!matches) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, job, "route_failure_count");
		const bool has_previous = lua_isnumber(L, -1);
		const lua_Integer previous =
				has_previous ? std::clamp<lua_Integer>(
									   static_cast<lua_Integer>(lua_tonumber(L, -1)), 0,
									   FM_ROUTE_FAILURE_MAX)
							 : 0;
		lua_pop(L, 1);
		const lua_Integer failures =
				std::min<lua_Integer>(FM_ROUTE_FAILURE_MAX, previous + 1);
		lua_pushinteger(L, failures);
		lua_setfield(L, job, "route_failure_count");
		lua_settop(L, base);
		lua_pushinteger(L, index);
		if (has_previous)
			lua_pushinteger(L, previous);
		else
			lua_pushnil(L);
		lua_pushinteger(L, failures);
		return 3;
	}
	lua_settop(L, base);
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_village_blocked_route_delay(lua_State *L)
{
	lua_Number failures = lua_isnumber(L, 1) ? lua_tonumber(L, 1) : 1.0;
	if (!std::isfinite(failures))
		failures = 1.0;
	failures = std::clamp<lua_Number>(failures, 1.0, 8.0);
	const lua_Number delay =
			std::min<lua_Number>(1800.0, 60.0 * std::pow(2.0, failures - 1.0));
	lua_pushnumber(L, delay);
	lua_pushnumber(L, failures);
	return 2;
}

int ModApiFmMob::l_native_village_postpone_retry(lua_State *L)
{
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && lua_type(L, 2) != LUA_TSTRING) ||
			!lua_isboolean(L, 3)) {
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		return 2;
	}
	std::size_t resident_length = 0;
	const char *resident_text = lua_tolstring(L, 2, &resident_length);
	const bool has_resident = resident_text && resident_length > 0;
	const bool resident_scoped = lua_toboolean(L, 3);
	lua_getfield(L, 1, "managed_adapter");
	const bool flora = lua_type(L, -1) == LUA_TSTRING &&
					   (std::strcmp(lua_tostring(L, -1), "bootstrap_flora") == 0 ||
							   std::strcmp(lua_tostring(L, -1), "field_flora") == 0);
	lua_pop(L, 1);
	lua_Integer resident_delay = 0;
	lua_Integer job_delay = 0;
	if (has_resident && (resident_scoped || flora))
		resident_delay = flora ? 30 : 15;
	if (!resident_scoped && !(has_resident && flora))
		job_delay = 15;
	lua_pushinteger(L, resident_delay);
	lua_pushinteger(L, job_delay);
	return 2;
}

int ModApiFmMob::l_native_village_record_pickup_failure(lua_State *L)
{
	if (!lua_istable(L, 1) ||
			(lua_type(L, 2) != LUA_TSTRING && lua_type(L, 2) != LUA_TNUMBER) ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	const lua_Integer count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, 1)), FM_ROUTE_FAILURE_SCAN_LIMIT);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 1, index);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "id");
		const bool id_matches = lua_rawequal(L, -1, 2);
		lua_pop(L, 1);
		lua_getfield(L, job, "kind");
		const bool kind_matches = lua_type(L, -1) == LUA_TSTRING &&
								  std::strcmp(lua_tostring(L, -1), "gather") == 0;
		lua_pop(L, 1);
		lua_getfield(L, job, "harvest_phase");
		const bool phase_matches = lua_type(L, -1) == LUA_TSTRING &&
								   std::strcmp(lua_tostring(L, -1), "harvested") == 0;
		lua_pop(L, 1);
		lua_getfield(L, job, "source_guid");
		const bool guid_matches = lua_rawequal(L, -1, 3);
		lua_pop(L, 1);
		if (!id_matches || !kind_matches || !phase_matches || !guid_matches) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, job, "pickup_failures");
		const bool has_previous = lua_isnumber(L, -1);
		const lua_Integer previous =
				has_previous
						? std::clamp<lua_Integer>(
								  static_cast<lua_Integer>(lua_tonumber(L, -1)), 0, 3)
						: 0;
		lua_pop(L, 1);
		const lua_Integer failures = std::min<lua_Integer>(3, previous + 1);
		lua_pushinteger(L, failures);
		lua_setfield(L, job, "pickup_failures");
		lua_settop(L, base);
		lua_pushinteger(L, index);
		if (has_previous)
			lua_pushinteger(L, previous);
		else
			lua_pushnil(L);
		lua_pushinteger(L, failures);
		return 3;
	}
	lua_settop(L, base);
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_village_copy_job(lua_State *L)
{
	if (!lua_istable(L, 1) ||
			(lua_type(L, 2) != LUA_TSTRING && lua_type(L, 2) != LUA_TNUMBER) ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	const lua_Integer count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, 1)), FM_ROUTE_FAILURE_SCAN_LIMIT);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 1, index);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "id");
		const bool id_matches = lua_rawequal(L, -1, 2);
		lua_pop(L, 1);
		lua_getfield(L, job, "kind");
		const bool kind_matches =
				lua_type(L, -1) == LUA_TSTRING &&
				std::strcmp(lua_tostring(L, -1), lua_tostring(L, 3)) == 0;
		lua_pop(L, 1);
		if (!id_matches || !kind_matches) {
			lua_pop(L, 1);
			continue;
		}
		lua_newtable(L);
		lua_pushnil(L);
		while (lua_next(L, job) != 0) {
			lua_pushvalue(L, -2);
			lua_insert(L, -2);
			lua_settable(L, -4);
		}
		lua_pushvalue(L, -1);
		lua_replace(L, base + 1);
		lua_settop(L, base + 1);
		return 1;
	}
	lua_settop(L, base);
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_village_job_field(lua_State *L)
{
	if (!lua_istable(L, 1) ||
			(lua_type(L, 2) != LUA_TSTRING && lua_type(L, 2) != LUA_TNUMBER) ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	const lua_Integer count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, 1)), FM_ROUTE_FAILURE_SCAN_LIMIT);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 1, index);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "id");
		const bool matches = lua_rawequal(L, -1, 2);
		lua_pop(L, 1);
		if (!matches) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, job, lua_tostring(L, 3));
		lua_replace(L, base + 1);
		lua_settop(L, base + 1);
		return 1;
	}
	lua_settop(L, base);
	lua_pushnil(L);
	return 1;
}
