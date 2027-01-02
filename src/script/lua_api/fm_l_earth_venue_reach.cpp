// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <vector>

int ModApiFmMob::l_native_earth_mob_venue_reach(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_newtable(L);
	const int result = lua_gettop(L);
	for (int mode = 0; mode <= 1; ++mode) {
		lua_pushvalue(L, 1);
		lua_pushboolean(L, mode);
		lua_pushcclosure(L, l_native_earth_mob_venue_reach_entries, 2);
		lua_setfield(L, result, mode ? "parks" : "entries");
	}
	return 1;
}

int ModApiFmMob::l_native_earth_mob_venue_reach_entries(lua_State *L)
{
	const int arguments = lua_gettop(L);
	const bool park = lua_toboolean(L, lua_upvalueindex(2));
	luaL_checktype(L, 1, LUA_TTABLE);
	auto push_arg = [&](int index, int fallback) {
		if (index <= arguments && lua_toboolean(L, index))
			lua_pushvalue(L, index);
		else
			lua_pushinteger(L, fallback);
	};
	lua_getfield(L, 1, "home");
	const int home = lua_gettop(L);
	if (park)
		lua_pushinteger(L, 3);
	else if (arguments >= 2)
		lua_pushvalue(L, 2);
	else
		lua_pushnil(L);
	const int kind = lua_gettop(L);
	const int radius_arg = park ? 4 : 3;
	if (radius_arg <= arguments)
		lua_pushvalue(L, radius_arg);
	else
		lua_pushnil(L);
	const int radius = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "nearby_anchors");
	lua_pushvalue(L, home);
	lua_pushvalue(L, kind);
	lua_pushvalue(L, radius);
	push_arg(park ? 5 : 4, 32);
	push_arg(park ? 6 : 5, 16);
	lua_call(L, 5, 1);
	luaL_checktype(L, -1, LUA_TTABLE);
	const int found = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "route_component_for");
	lua_pushvalue(L, home);
	lua_getfield(L, 1, "home_route_id");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, 1, "route_id");
	}
	lua_call(L, 2, 1);
	const int component = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_mob_venue_filter);
	lua_pushvalue(L, found);
	lua_pushvalue(L, kind);
	lua_pushvalue(L, home);
	lua_pushvalue(L, radius);
	lua_pushvalue(L, component);
	if (park)
		lua_pushboolean(L, true);
	else if (6 <= arguments)
		lua_pushvalue(L, 6);
	else
		lua_pushnil(L);
	push_arg(park ? 2 : 7, 0);
	push_arg(park ? 3 : 8, 0);
	lua_getfield(L, lua_upvalueindex(1), "weekday_origin");
	if (lua_toboolean(L, -1)) {
		lua_call(L, 0, 1);
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushinteger(L, 0);
		}
	} else {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
	}
	lua_call(L, 9, 2);
	if (!lua_istable(L, -2))
		return luaL_error(L, "invalid native venue filter result");
	lua_pop(L, 1);
	const int indexes = lua_gettop(L);
	const int found_count = lua_objlen(L, found);
	std::vector<bool> seen(found_count + 1, false);
	lua_newtable(L);
	const int result = lua_gettop(L);
	int output = 0;
	for (int i = 1, count = lua_objlen(L, indexes); i <= count; ++i) {
		lua_rawgeti(L, indexes, i);
		const double value = lua_tonumber(L, -1);
		if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(value) ||
				std::floor(value) != value || value < 1 || value > found_count ||
				seen[static_cast<int>(value)])
			return luaL_error(L, "invalid native venue filter result");
		const int index = static_cast<int>(value);
		seen[index] = true;
		lua_pop(L, 1);
		lua_rawgeti(L, found, index);
		lua_rawseti(L, result, ++output);
	}
	return 1;
}
