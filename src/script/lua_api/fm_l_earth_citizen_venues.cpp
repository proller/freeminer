// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>

namespace
{
void bounded_setting(lua_State *L, const char *name, int fallback, int low, int high)
{
	lua_getfield(L, lua_upvalueindex(1), "bounded_integer_setting");
	lua_pushstring(L, name);
	lua_pushinteger(L, fallback);
	lua_pushinteger(L, low);
	lua_pushinteger(L, high);
	lua_call(L, 4, 1);
}

bool bool_setting(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "settings");
	lua_remove(L, -2);
	const int settings = lua_gettop(L);
	lua_getfield(L, settings, "get_bool");
	lua_pushvalue(L, settings);
	lua_pushstring(L, name);
	lua_pushboolean(L, true);
	lua_call(L, 3, 1);
	const bool result = lua_toboolean(L, -1);
	lua_pop(L, 2);
	return result;
}
}

int ModApiFmMob::l_native_earth_citizen_venue_open(lua_State *L)
{
	if (lua_istable(L, 1))
		lua_getfield(L, 1, "opening_hours");
	else
		lua_pushnil(L);
	if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) == 0) {
		lua_pushboolean(L, true);
		return 1;
	}
	const int schedule = lua_gettop(L);
	lua_pushcfunction(L, l_native_village_brain_venue_open);
	lua_pushvalue(L, schedule);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	bounded_setting(L, "fm_earth_mob_weekday_origin", 0, 0, 6);
	lua_call(L, 4, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_market_seller(lua_State *L)
{
	luaL_checkstack(L, 48, "market seller stack");
	if (!lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 1, "object");
	const int object = lua_gettop(L);
	if (!lua_toboolean(L, object)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, lua_upvalueindex(1), "route_actors");
	lua_pushvalue(L, object);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	const int route = lua_gettop(L);
	lua_getfield(L, object, "get_pos");
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	const int pos = lua_gettop(L);
	if (!lua_istable(L, route) || !lua_toboolean(L, pos)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, route, "workplace_kind");
	const bool market = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 7;
	lua_pop(L, 1);
	lua_getfield(L, route, "workplace_key");
	const bool key = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	lua_getfield(L, route, "workplace_goal_pos");
	const bool goal = lua_istable(L, -1);
	lua_pop(L, 1);
	if (!market || !key || !goal || !bool_setting(L, "fm_earth_mob_schedule") ||
			!bool_setting(L, "fm_earth_mob_workplaces")) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, lua_upvalueindex(1), "local_calendar");
	lua_getfield(L, route, "longitude");
	lua_call(L, 1, 2);
	const int day = lua_gettop(L) - 1, timeofday = day + 1;
	bounded_setting(L, "fm_earth_mob_weekday_origin", 0, 0, 6);
	const double weekday = std::fmod(
			std::fmod(luaL_checknumber(L, day) + luaL_checknumber(L, -1), 7) + 7, 7);
	lua_pop(L, 1);
	bounded_setting(L, "fm_earth_mob_market_day", 6, 0, 6);
	const int market_day = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "schedule_state");
	lua_pushvalue(L, pos);
	lua_getfield(L, route, "longitude");
	lua_call(L, 2, 3);
	const int schedule = lua_gettop(L) - 2, rain = schedule + 2;
	lua_getfield(L, lua_upvalueindex(1), "work_start_time");
	lua_pushvalue(L, route);
	lua_pushvalue(L, day);
	lua_call(L, 2, 1);
	const int start = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "venue_open");
	lua_createtable(L, 0, 1);
	lua_getfield(L, route, "workplace_opening_hours");
	lua_setfield(L, -2, "opening_hours");
	lua_pushvalue(L, day);
	lua_pushvalue(L, timeofday);
	lua_call(L, 3, 1);
	const int open = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_mob_market_seller);
	lua_pushvalue(L, route);
	lua_pushvalue(L, pos);
	lua_pushnumber(L, weekday);
	lua_pushvalue(L, market_day);
	lua_pushvalue(L, timeofday);
	lua_pushvalue(L, start);
	lua_pushvalue(L, schedule);
	lua_pushvalue(L, rain);
	lua_pushvalue(L, open);
	lua_getfield(L, lua_upvalueindex(1), "batches");
	lua_getfield(L, lua_upvalueindex(1), "source_counts");
	lua_getfield(L, lua_upvalueindex(1), "check_site");
	lua_call(L, 12, 2);
	return 2;
}

int ModApiFmMob::l_native_earth_citizen_nearby_market(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "nearby_anchors");
	lua_pushvalue(L, 1);
	lua_pushinteger(L, 7);
	lua_pushinteger(L, 8);
	lua_pushinteger(L, 32);
	lua_pushinteger(L, 4);
	lua_pushinteger(L, 8);
	lua_call(L, 6, 1);
	const int anchors = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_mob_nearest_market);
	lua_pushvalue(L, anchors);
	lua_pushvalue(L, 1);
	lua_getfield(L, lua_upvalueindex(1), "source_counts");
	lua_getfield(L, lua_upvalueindex(1), "check_site");
	lua_call(L, 4, LUA_MULTRET);
	return lua_gettop(L) - anchors;
}

int ModApiFmMob::l_native_earth_citizen_nearby_parks(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "nearby_parks");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	const int anchors = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_mob_open_venues);
	lua_pushvalue(L, anchors);
	lua_getfield(L, lua_upvalueindex(1), "venue_open");
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_call(L, 4, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_nearby_workplaces(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "nearby_anchors");
	lua_pushvalue(L, 1);
	lua_pushinteger(L, 7);
	lua_call(L, 2, 1);
	const int anchors = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_mob_open_workplaces);
	lua_pushvalue(L, anchors);
	lua_pushvalue(L, 2);
	lua_getfield(L, lua_upvalueindex(1), "venue_open");
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_call(L, 5, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_venues(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checkstack(L, 32, "citizen venue setup stack");
	lua_newtable(L);
	const int context = lua_gettop(L);
	for (const char *name : {"bounded_integer_setting", "route_actors", "local_calendar",
				 "schedule_state", "work_start_time", "batches", "source_counts",
				 "nearby_anchors", "nearby_parks"}) {
		lua_getfield(L, 1, name);
		lua_setfield(L, context, name);
	}
	lua_getglobal(L, "freeminer_earth_mobs");
	lua_getfield(L, -1, "check_site");
	lua_remove(L, -2);
	lua_setfield(L, context, "check_site");
	lua_newtable(L);
	const int result = lua_gettop(L);
	auto bind = [&](const char *name, lua_CFunction function,
						const char *context_name = nullptr) {
		lua_pushvalue(L, context);
		lua_pushcclosure(L, function, 1);
		if (context_name) {
			lua_pushvalue(L, -1);
			lua_setfield(L, context, context_name);
		}
		lua_setfield(L, result, name);
	};
	bind("venue_is_open", l_native_earth_citizen_venue_open, "venue_open");
	bind("market_seller_at", l_native_earth_citizen_market_seller);
	bind("nearby_market", l_native_earth_citizen_nearby_market);
	bind("nearby_open_parks", l_native_earth_citizen_nearby_parks);
	bind("nearby_workplaces", l_native_earth_citizen_nearby_workplaces);
	return 1;
}
