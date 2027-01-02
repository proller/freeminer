// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

namespace
{
constexpr std::size_t FM_EARTH_MAX_ANCHORS = 128;

bool readAnchorRoute(lua_State *L, std::size_t index, std::string &route_id)
{
	lua_rawgeti(L, 1, static_cast<lua_Integer>(index));
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, "anchor");
	const bool has_anchor = lua_istable(L, -1);
	if (has_anchor) {
		lua_getfield(L, -1, "route_id");
		if (lua_type(L, -1) == LUA_TSTRING) {
			std::size_t length = 0;
			const char *text = lua_tolstring(L, -1, &length);
			route_id.assign(text, length);
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 2);
	return has_anchor && !route_id.empty();
}
} // namespace

int ModApiFmMob::l_native_earth_mob_population_target(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_isnumber(L, 2) || !lua_isstring(L, 3)) {
		lua_pushinteger(L, 0);
		return 1;
	}
	const lua_Number maximum_number = lua_tonumber(L, 2);
	if (!std::isfinite(maximum_number) || maximum_number < 0 || maximum_number > 1024 ||
			std::floor(maximum_number) != maximum_number) {
		lua_pushinteger(L, 0);
		return 1;
	}
	const lua_Integer maximum = static_cast<lua_Integer>(maximum_number);
	if (maximum == 0) {
		lua_pushinteger(L, 0);
		return 1;
	}
	const lua_Integer available = lua_objlen(L, 1);
	const lua_Integer count = std::min<lua_Integer>(
			available, static_cast<lua_Integer>(FM_EARTH_MAX_ANCHORS));
	if (count <= 0) {
		lua_pushinteger(L, 0);
		return 1;
	}
	std::set<std::string> routes;
	for (lua_Integer index = 1; index <= count; ++index) {
		std::string route_id;
		if (readAnchorRoute(L, static_cast<std::size_t>(index), route_id))
			routes.insert(std::move(route_id));
	}
	const lua_Integer independent_ways =
			std::min<lua_Integer>(static_cast<lua_Integer>(routes.size()),
					static_cast<lua_Integer>(FM_EARTH_MAX_ANCHORS));
	lua_Integer target = std::min<lua_Integer>(maximum, (count + 3) / 4);
	if (count < 16 || independent_ways <= 2)
		target = std::min<lua_Integer>(target, 4);
	const std::string schedule(lua_tostring(L, 3));
	if (schedule == "home")
		target = std::max<lua_Integer>(1, (target + 1) / 2);
	else if (schedule == "weekend")
		target = std::max<lua_Integer>(1, (target * 3 + 3) / 4);
	lua_pushinteger(L, target);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_population_factory(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_earth_mob_population_step, 2);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_population_step(lua_State *L)
{
	lua_pushcfunction(L, l_native_earth_mob_population_target);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushliteral(L, "fm_earth_mob_max_pedestrians");
	lua_pushinteger(L, 12);
	lua_pushinteger(L, 64);
	lua_call(L, 3, 1);
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	lua_call(L, 3, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_home_factory(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_earth_citizen_home_find, 2);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_home_find(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushinteger(L, 2);
	lua_pushinteger(L, 32);
	lua_pushinteger(L, 4);
	lua_call(L, 4, 1);
	luaL_checktype(L, -1, LUA_TTABLE);
	const int entries = lua_gettop(L);
	lua_pushnil(L);
	const int found = lua_gettop(L);
	int matches = 0;
	for (int i = 1, count = lua_objlen(L, entries); i <= count; ++i) {
		lua_rawgeti(L, entries, i);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "anchor");
		lua_getfield(L, -1, "pos");
		const int position = lua_gettop(L);
		bool same = lua_istable(L, position);
		if (same) {
			for (const char *axis : {"x", "y", "z"}) {
				lua_getfield(L, position, axis);
				lua_getfield(L, 1, axis);
				const bool equal = lua_equal(L, -1, -2);
				lua_pop(L, 2);
				if (!equal) {
					same = false;
					break;
				}
			}
		}
		lua_pop(L, 2);
		if (same) {
			lua_pushliteral(L, "citizen:");
			lua_getfield(L, entry, "key");
			lua_concat(L, 2);
			const int candidate = lua_gettop(L);
			lua_pushvalue(L, lua_upvalueindex(2));
			lua_pushvalue(L, candidate);
			lua_call(L, 1, 1);
			lua_pushliteral(L, "citizen:v1:");
			lua_pushvalue(L, 2);
			lua_concat(L, 2);
			const bool match = lua_equal(L, -1, -2);
			lua_pop(L, 2);
			if (match) {
				++matches;
				lua_pushvalue(L, candidate);
				lua_replace(L, found);
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (matches != 1)
		lua_pushnil(L);
	else
		lua_pushvalue(L, found);
	return 1;
}

int ModApiFmMob::l_native_mob_bounded_integer_setting(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	const double fallback = luaL_checknumber(L, 2);
	const double minimum = luaL_optnumber(L, 3, 0.0);
	const double maximum = luaL_optnumber(L, 4, 100.0);
	if (!std::isfinite(fallback) || !std::isfinite(minimum) || !std::isfinite(maximum) ||
			minimum > maximum) {
		lua_pushnumber(L, fallback);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "settings");
	lua_remove(L, -2);
	const int settings = lua_gettop(L);
	lua_getfield(L, settings, "get");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushnumber(L, std::clamp(std::floor(fallback), minimum, maximum));
		return 1;
	}
	lua_pushvalue(L, settings);
	lua_pushvalue(L, 1);
	lua_call(L, 2, 1);
	double value = fallback;
	if (lua_isnumber(L, -1)) {
		const double configured = lua_tonumber(L, -1);
		if (std::isfinite(configured))
			value = configured;
	}
	lua_settop(L, base);
	lua_pushnumber(L, std::clamp(std::floor(value), minimum, maximum));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_record_api(lua_State *L)
{
	luaL_checkany(L, 1);
	lua_newtable(L);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_spawn_record_read, 1);
	lua_setfield(L, -2, "read");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_spawn_record_write, 1);
	lua_setfield(L, -2, "write");
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_record_read(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	lua_getfield(L, lua_upvalueindex(1), "get_string");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_record_write(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	lua_getfield(L, lua_upvalueindex(1), "set_string");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 3, 0, 0) != 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, lua_upvalueindex(1), "get_string");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool matches = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 2);
	lua_pushboolean(L, matches);
	return 1;
}
