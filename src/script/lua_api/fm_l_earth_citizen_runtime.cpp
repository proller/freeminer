// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_converter.h"

#include <cmath>
#include <initializer_list>
#include <string>

int ModApiFmMob::l_native_earth_position_key(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "x");
	lua_pushliteral(L, ":");
	lua_getfield(L, 1, "y");
	lua_pushliteral(L, ":");
	lua_getfield(L, 1, "z");
	lua_concat(L, 5);
	return 1;
}

int ModApiFmMob::l_native_earth_position_equal(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	bool same = true;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, 1, axis);
		lua_getfield(L, 2, axis);
		same = same && lua_equal(L, -1, -2);
		lua_pop(L, 2);
		if (!same)
			break;
	}
	lua_pushboolean(L, same);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_has_connected_street_destination(lua_State *L)
{
	luaL_checkstack(L, 12, "Earth citizen street destination stack");
	const v3opos_t origin = check_v3o(L, 1);
	size_t key_length = 0;
	const char *key_data = luaL_checklstring(L, 2, &key_length);
	const std::string source_key(key_data, key_length);
	luaL_checktype(L, 3, LUA_TTABLE);
	const double roam_radius = luaL_checknumber(L, 4);
	if (!std::isfinite(roam_radius) || roam_radius < 0.0)
		return luaL_argerror(L, 4, "invalid street roam radius");
	luaL_checktype(L, 5, LUA_TFUNCTION);
	const bool path_available = lua_isfunction(L, 6);
	int path_checks = 0;
	for (int i = 1, count = lua_objlen(L, 3); i <= count; ++i) {
		lua_rawgeti(L, 3, i);
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "key");
		const bool same_anchor = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 2);
		lua_pop(L, 1);
		if (same_anchor) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, entry, "anchor");
		const int anchor = lua_gettop(L);
		lua_getfield(L, anchor, "pos");
		const int position = lua_gettop(L);
		const v3opos_t target = check_v3o(L, position);
		const double dx = static_cast<double>(target.X) - origin.X;
		const double dy = static_cast<double>(target.Y) - origin.Y;
		const double dz = static_cast<double>(target.Z) - origin.Z;
		const double distance2 = dx * dx + dy * dy + dz * dz;
		lua_pop(L, 1);
		if (distance2 < 9.0 || distance2 > 1024.0 ||
				distance2 > roam_radius * roam_radius) {
			lua_pop(L, 2);
			continue;
		}
		lua_pushvalue(L, 5);
		lua_pushvalue(L, anchor);
		lua_pushliteral(L, "");
		lua_call(L, 2, 1);
		const bool site_valid = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!site_valid) {
			lua_pop(L, 2);
			continue;
		}
		if (++path_checks > 8) {
			lua_pop(L, 2);
			break;
		}
		if (path_available) {
			lua_pushvalue(L, 6);
			lua_pushvalue(L, 1);
			lua_getfield(L, anchor, "pos");
			lua_pushinteger(L, 1);
			lua_pushinteger(L, 2);
			lua_call(L, 4, 1);
			const bool connected = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (connected) {
				lua_pushboolean(L, true);
				return 1;
			}
		}
		lua_pop(L, 2);
	}
	lua_pushboolean(L, false);
	return 1;
}

namespace
{
bool registerPeriodicStep(lua_State *L, double interval, int callback_index)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "register_native_periodic_step");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushnumber(L, interval);
	lua_pushvalue(L, callback_index);
	lua_pushnumber(L, 10.0);
	lua_call(L, 3, 1);
	const bool registered = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return registered;
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_runtime_route_step(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "settings");
	lua_getfield(L, -1, "get_bool");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "core.settings:get_bool is unavailable");
	lua_pushvalue(L, -2);
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_pushboolean(L, 1);
	lua_call(L, 3, 1);
	const bool enabled = lua_toboolean(L, -1) != 0;
	lua_pop(L, 3);
	if (!enabled)
		return 0;
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 0, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_runtime_recovery_step(lua_State *L)
{
	for (int i = 1; i <= 2; ++i) {
		lua_pushvalue(L, lua_upvalueindex(i));
		lua_call(L, 0, 0);
	}
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_runtime_storage_step(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushinteger(L, 8);
	lua_call(L, 1, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_register_runtime_steps(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	luaL_checktype(L, 5, LUA_TSTRING);
	luaL_checkstack(L, 12, "Earth citizen runtime registration stack");

	lua_pushvalue(L, 1);
	lua_pushvalue(L, 5);
	lua_pushcclosure(L, l_native_earth_citizen_runtime_route_step, 2);
	const int route_step = lua_gettop(L);
	const bool route_registered = registerPeriodicStep(L, 2.0, route_step);
	lua_pop(L, 1);
	if (!route_registered) {
		lua_pushboolean(L, false);
		return 1;
	}

	const int base = lua_gettop(L);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_earth_citizen_runtime_storage_step, 1);
	const int storage_step = lua_gettop(L);
	const bool storage_registered = registerPeriodicStep(L, 30.0, storage_step);
	lua_settop(L, base);
	if (!storage_registered) {
		lua_pushboolean(L, false);
		return 1;
	}

	for (int i = 3; i <= 4; ++i)
		lua_pushvalue(L, i);
	lua_pushcclosure(L, l_native_earth_citizen_runtime_recovery_step, 2);
	const int recovery_step = lua_gettop(L);
	const bool recovery_registered = registerPeriodicStep(L, 10.0, recovery_step);
	lua_pop(L, 1);
	lua_pushboolean(L, recovery_registered);
	return 1;
}
