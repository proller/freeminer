// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cerrno>
#include <cstdlib>
#include <string>

namespace
{
bool validLongitude(const lua_Number value)
{
	return std::isfinite(value) && value >= -180.0 && value <= 180.0;
}

bool settingBool(lua_State *L, const char *name, bool fallback)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "settings");
	lua_remove(L, -2);
	if (lua_isnil(L, -1)) {
		lua_settop(L, base);
		return fallback;
	}
	const int settings = lua_gettop(L);
	lua_getfield(L, settings, "get_bool");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return fallback;
	}
	lua_pushvalue(L, settings);
	lua_pushstring(L, name);
	lua_pushboolean(L, fallback);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_settop(L, base);
		return fallback;
	}
	const bool result = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return result;
}

lua_Number settingNumber(lua_State *L, const char *name, lua_Number fallback)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "settings");
	lua_remove(L, -2);
	if (lua_isnil(L, -1)) {
		lua_settop(L, base);
		return fallback;
	}
	const int settings = lua_gettop(L);
	lua_getfield(L, settings, "get");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return fallback;
	}
	lua_pushvalue(L, settings);
	lua_pushstring(L, name);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_settop(L, base);
		return fallback;
	}
	lua_Number result = fallback;
	if (lua_type(L, -1) == LUA_TNUMBER)
		result = lua_tonumber(L, -1);
	else if (lua_type(L, -1) == LUA_TSTRING) {
		errno = 0;
		char *end = nullptr;
		result = std::strtod(lua_tostring(L, -1), &end);
		if (errno == ERANGE || end == lua_tostring(L, -1) || *end != '\0')
			result = fallback;
	}
	lua_settop(L, base);
	return std::isfinite(result) ? result : fallback;
}

lua_Number coreNumber(lua_State *L, const char *name, lua_Number fallback)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1) || lua_pcall(L, 0, 1, 0) != 0) {
		lua_settop(L, base);
		return fallback;
	}
	const lua_Number value =
			lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : fallback;
	lua_settop(L, base);
	return std::isfinite(value) ? value : fallback;
}

lua_Integer boundedSetting(lua_State *L, const char *name, lua_Integer fallback,
		lua_Integer minimum, lua_Integer maximum)
{
	const lua_Number value = settingNumber(L, name, fallback);
	return static_cast<lua_Integer>(std::max<lua_Number>(
			minimum, std::min<lua_Number>(maximum, std::floor(value))));
}
} // namespace

int ModApiFmMob::l_native_earth_mob_local_calendar(lua_State *L)
{
	const lua_Number longitude = luaL_checknumber(L, 1);
	const lua_Number day = luaL_checknumber(L, 2);
	const lua_Number timeofday = luaL_checknumber(L, 3);
	const bool enabled = lua_toboolean(L, 4);
	lua_Number reference = luaL_optnumber(L, 5, 0.0);
	if (!std::isfinite(day) || !std::isfinite(timeofday) || !validLongitude(longitude) ||
			!enabled) {
		lua_pushnumber(L, day);
		lua_pushnumber(L, timeofday);
		return 2;
	}
	if (!validLongitude(reference))
		reference = 0.0;
	lua_Number delta = std::fmod(longitude - reference + 180.0, 360.0);
	if (delta < 0.0)
		delta += 360.0;
	delta -= 180.0;
	const lua_Number shifted = timeofday + delta / 360.0;
	const lua_Number day_offset = std::floor(shifted);
	lua_pushnumber(L, day + day_offset);
	lua_pushnumber(L, shifted - day_offset);
	return 2;
}

int ModApiFmMob::l_native_earth_mob_local_calendar_now(lua_State *L)
{
	const lua_Number longitude = luaL_checknumber(L, 1);
	const lua_Number day = coreNumber(L, "get_day_count", 0.0);
	const lua_Number timeofday = coreNumber(L, "get_timeofday", 0.5);
	const bool enabled = settingBool(L, "fm_earth_mob_local_solar_time", true);
	const lua_Number reference = settingNumber(L, "fm_earth_mob_clock_longitude", 0.0);
	lua_pushcfunction(L, l_native_earth_mob_local_calendar);
	lua_pushnumber(L, longitude);
	lua_pushnumber(L, day);
	lua_pushnumber(L, timeofday);
	lua_pushboolean(L, enabled);
	lua_pushnumber(L, reference);
	lua_call(L, 5, 2);
	return 2;
}

int ModApiFmMob::l_native_earth_mob_schedule_state(lua_State *L)
{
	luaL_checkany(L, 1); // position, or nil
	const lua_Number longitude = luaL_checknumber(L, 2);
	const bool schedule_enabled = settingBool(L, "fm_earth_mob_schedule", true);
	bool rain_shelter = false;
	if (schedule_enabled && lua_istable(L, 1) &&
			settingBool(L, "fm_earth_mob_rain_shelter", true)) {
		const lua_Number threshold = std::max<lua_Number>(
				0.0, std::min<lua_Number>(
							 1.0, settingNumber(L, "fm_earth_mob_rain_threshold", 0.6)));
		lua_getglobal(L, "get_rain");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, 1);
			lua_pushboolean(L, false);
			if (lua_pcall(L, 2, 1, 0) == 0) {
				const lua_Number intensity = lua_tonumber(L, -1);
				rain_shelter = lua_type(L, -1) == LUA_TNUMBER &&
							   std::isfinite(intensity) && intensity >= threshold;
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		} else {
			lua_pop(L, 1);
		}
	}
	lua_pushcfunction(L, l_native_earth_mob_local_calendar_now);
	lua_pushnumber(L, longitude);
	lua_call(L, 1, 2);
	const int calendar = lua_gettop(L) - 1;
	const lua_Integer weekday_origin =
			boundedSetting(L, "fm_earth_mob_weekday_origin", 0, 0, 6);
	const lua_Integer weekend_mask =
			boundedSetting(L, "fm_earth_mob_weekend_mask", 65, 0, 127);
	lua_pushcfunction(L, l_native_village_brain_earth_mob_schedule);
	lua_pushvalue(L, calendar);
	lua_pushvalue(L, calendar + 1);
	lua_pushinteger(L, weekday_origin);
	lua_pushinteger(L, weekend_mask);
	lua_pushboolean(L, schedule_enabled);
	lua_pushboolean(L, rain_shelter);
	lua_call(L, 6, 3);
	return 3;
}

int ModApiFmMob::l_native_earth_citizen_work_start_time(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const lua_Integer day = luaL_checkinteger(L, 2);
	lua_getfield(L, 1, "work_start_day");
	const bool cached = lua_isnumber(L, -1) && lua_tointeger(L, -1) == day;
	lua_pop(L, 1);
	if (cached) {
		lua_getfield(L, 1, "work_start_time");
		return 1;
	}
	lua_getfield(L, 1, "home_key");
	if (lua_type(L, -1) != LUA_TSTRING)
		return luaL_error(L, "citizen route is missing its home key");
	const lua_Integer stagger =
			boundedSetting(L, "fm_earth_mob_commute_stagger_minutes", 20, 0, 120);
	lua_pushcfunction(L, l_native_village_brain_work_start);
	lua_pushinteger(L, day);
	lua_pushvalue(L, -3);
	lua_pushinteger(L, stagger);
	lua_call(L, 3, 1);
	lua_remove(L, -2); // home key
	lua_pushvalue(L, -1);
	lua_setfield(L, 1, "work_start_time");
	lua_pushinteger(L, day);
	lua_setfield(L, 1, "work_start_day");
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_visit_open(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const lua_Integer day = luaL_checkinteger(L, 2);
	const lua_Number timeofday = luaL_checknumber(L, 3);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	lua_getfield(L, 1, "weekend_visit_day");
	const bool cached = lua_isnumber(L, -1) && lua_tointeger(L, -1) == day;
	lua_pop(L, 1);
	if (!cached) {
		lua_getfield(L, 1, "home_key");
		if (lua_type(L, -1) != LUA_TSTRING)
			return luaL_error(L, "citizen route is missing its home key");
		const int home = lua_gettop(L);
		lua_pushcfunction(L, l_native_earth_citizen_resident_friend);
		lua_pushvalue(L, home);
		lua_pushvalue(L, 4);
		lua_call(L, 2, 1);
		std::string friend_key;
		if (lua_type(L, -1) == LUA_TSTRING)
			friend_key = lua_tostring(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, 1, "home_route_id");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushvalue(L, home);
		}
		const int group = lua_gettop(L);
		lua_pushcfunction(L, l_native_village_brain_visit_window);
		lua_pushliteral(L, "weekend");
		lua_pushinteger(L, day);
		lua_pushvalue(L, home);
		lua_pushvalue(L, group);
		lua_pushlstring(L, friend_key.data(), friend_key.size());
		lua_call(L, 5, 2);
		lua_pushvalue(L, -2);
		lua_setfield(L, 1, "weekend_visit_start");
		lua_pushvalue(L, -1);
		lua_setfield(L, 1, "weekend_visit_end");
		lua_pushinteger(L, day);
		lua_setfield(L, 1, "weekend_visit_day");
		lua_settop(L, 3);
	}
	lua_getfield(L, 1, "weekend_visit_start");
	const lua_Number start = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "weekend_visit_end");
	const lua_Number end = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_pushboolean(L, timeofday >= start && timeofday < end);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_market_visit_open(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const lua_Integer day = luaL_checkinteger(L, 2);
	const lua_Number timeofday = luaL_checknumber(L, 3);
	lua_getfield(L, 1, "market_visit_day");
	const bool cached = lua_isnumber(L, -1) && lua_tointeger(L, -1) == day;
	lua_pop(L, 1);
	if (!cached) {
		lua_getfield(L, 1, "home_key");
		if (lua_type(L, -1) != LUA_TSTRING)
			return luaL_error(L, "citizen route is missing its home key");
		const int home = lua_gettop(L);
		lua_getfield(L, 1, "home_route_id");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushvalue(L, home);
		}
		const int group = lua_gettop(L);
		lua_pushcfunction(L, l_native_village_brain_visit_window);
		lua_pushliteral(L, "market");
		lua_pushinteger(L, day);
		lua_pushvalue(L, home);
		lua_pushvalue(L, group);
		lua_call(L, 4, 2);
		lua_pushvalue(L, -2);
		lua_setfield(L, 1, "market_visit_start");
		lua_pushvalue(L, -1);
		lua_setfield(L, 1, "market_visit_end");
		lua_pushinteger(L, day);
		lua_setfield(L, 1, "market_visit_day");
		lua_settop(L, 3);
	}
	lua_getfield(L, 1, "market_visit_start");
	const lua_Number start = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "market_visit_end");
	const lua_Number end = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_pushboolean(L, timeofday >= start && timeofday < end);
	return 1;
}
