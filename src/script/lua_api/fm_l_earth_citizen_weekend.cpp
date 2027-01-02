// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <string>
#include <unordered_set>
#include <vector>

namespace
{
constexpr lua_Integer MAX_VENUES = 64;
constexpr lua_Integer MAX_SEATS = 16;
constexpr size_t MAX_STATE_SIZE = 131072;

int absoluteIndex(lua_State *L, int index)
{
	return index > 0 ? index : lua_gettop(L) + index + 1;
}

int invalidState(lua_State *L)
{
	lua_pushnil(L);
	return 1;
}

bool finiteInteger(lua_State *L, int index, double &value)
{
	if (lua_type(L, index) != LUA_TNUMBER)
		return false;
	value = lua_tonumber(L, index);
	return std::isfinite(value) && std::floor(value) == value;
}

bool validateHomes(lua_State *L, int homes)
{
	if (!lua_istable(L, homes))
		return false;
	homes = absoluteIndex(L, homes);
	std::unordered_set<std::string> seen;
	lua_Integer count = 0;
	lua_pushnil(L);
	while (lua_next(L, homes)) {
		double index = 0;
		const bool valid_index =
				finiteInteger(L, -2, index) && index >= 1 && index <= MAX_SEATS;
		if (lua_type(L, -1) != LUA_TSTRING || !valid_index || ++count > MAX_SEATS) {
			lua_pop(L, 2);
			return false;
		}
		size_t length = 0;
		const char *home = lua_tolstring(L, -1, &length);
		if (length > 128 || !seen.insert(std::string(home, length)).second) {
			lua_pop(L, 2);
			return false;
		}
		lua_pop(L, 1);
	}
	for (lua_Integer i = 1; i <= count; ++i) {
		lua_rawgeti(L, homes, i);
		const bool dense = lua_type(L, -1) == LUA_TSTRING;
		lua_pop(L, 1);
		if (!dense)
			return false;
	}
	return true;
}

int copyVenues(lua_State *L, int venues)
{
	lua_newtable(L);
	const int copy = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, venues)) {
		lua_pushvalue(L, -2);
		lua_createtable(L, lua_objlen(L, -2), 0);
		const int homes_copy = lua_gettop(L);
		for (int i = 1, count = lua_objlen(L, -3); i <= count; ++i) {
			lua_rawgeti(L, -3, i);
			lua_rawseti(L, homes_copy, i);
		}
		lua_rawset(L, copy);
		lua_pop(L, 1);
	}
	return copy;
}

bool writeState(lua_State *L, int state, int serialize, int write)
{
	lua_pushvalue(L, serialize);
	lua_pushvalue(L, state);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) > MAX_STATE_SIZE) {
		lua_pop(L, 1);
		return false;
	}
	size_t length = 0;
	const char *encoded = lua_tolstring(L, -1, &length);
	const std::string serialized(encoded, length);
	lua_pop(L, 1);
	lua_getfield(L, state, "day");
	const double day = lua_tonumber(L, -1);
	lua_pop(L, 1);
	const lua_Integer bucket = static_cast<lua_Integer>(day) % 2;
	const lua_Integer normalized_bucket = (bucket + 2) % 2;
	const std::string key = "weekend_seats:" + std::to_string(normalized_bucket);
	lua_pushvalue(L, write);
	lua_pushlstring(L, key.data(), key.size());
	lua_pushlstring(L, serialized.data(), serialized.size());
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool written = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return written;
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_weekend_state(lua_State *L)
{
	double day = 0;
	if (!finiteInteger(L, 1, day) || lua_type(L, 2) != LUA_TSTRING ||
			!lua_isfunction(L, 3))
		return invalidState(L);
	size_t raw_length = 0;
	lua_tolstring(L, 2, &raw_length);
	if (raw_length > MAX_STATE_SIZE)
		return invalidState(L);
	if (raw_length == 0) {
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, 1);
		lua_setfield(L, -2, "version");
		lua_pushnumber(L, day);
		lua_setfield(L, -2, "day");
		lua_newtable(L);
		lua_setfield(L, -2, "venues");
		return 1;
	}
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 2);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return invalidState(L);
	if (!lua_istable(L, -1))
		return invalidState(L);
	const int saved = lua_gettop(L);
	lua_getfield(L, saved, "version");
	const bool version_valid = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
	lua_pop(L, 1);
	lua_getfield(L, saved, "day");
	double saved_day = 0;
	const bool day_valid = finiteInteger(L, -1, saved_day);
	lua_pop(L, 1);
	lua_getfield(L, saved, "venues");
	const int venues = lua_gettop(L);
	if (!version_valid || !day_valid || !lua_istable(L, venues))
		return invalidState(L);
	if (saved_day == day) {
		lua_Integer venue_count = 0;
		lua_pushnil(L);
		while (lua_next(L, venues)) {
			if (lua_type(L, -2) != LUA_TSTRING || lua_objlen(L, -2) > 128 ||
					++venue_count > MAX_VENUES || !validateHomes(L, -1)) {
				lua_pop(L, 2);
				return invalidState(L);
			}
			lua_pop(L, 1);
		}
	}
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "version");
	lua_pushnumber(L, day);
	lua_setfield(L, -2, "day");
	if (saved_day == day)
		lua_pushvalue(L, venues);
	else
		lua_newtable(L);
	lua_setfield(L, -2, "venues");
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_change(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (lua_type(L, 2) != LUA_TSTRING || lua_objlen(L, 2) > 128 ||
			lua_type(L, 3) != LUA_TSTRING || lua_objlen(L, 3) > 128 ||
			!lua_isfunction(L, 5) || !lua_isfunction(L, 6)) {
		lua_pushboolean(L, false);
		return 1;
	}
	size_t venue_length = 0, home_length = 0;
	const char *venue_text = lua_tolstring(L, 2, &venue_length);
	const char *home_text = lua_tolstring(L, 3, &home_length);
	const std::string venue(venue_text, venue_length), home(home_text, home_length);
	lua_getfield(L, 1, "venues");
	const int venues = lua_gettop(L);
	if (!lua_istable(L, venues)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int old_venues = copyVenues(L, venues);
	lua_pushlstring(L, venue.data(), venue.size());
	lua_gettable(L, venues);
	int homes = lua_gettop(L);
	if (!lua_istable(L, homes)) {
		lua_pop(L, 1);
		lua_newtable(L);
		homes = lua_gettop(L);
	}
	const lua_Integer count = lua_objlen(L, homes);
	lua_Integer present = 0;
	for (lua_Integer i = 1; i <= count; ++i) {
		lua_rawgeti(L, homes, i);
		const bool same = lua_type(L, -1) == LUA_TSTRING &&
						  lua_objlen(L, -1) == home.size() &&
						  std::string(lua_tostring(L, -1), lua_objlen(L, -1)) == home;
		lua_pop(L, 1);
		if (same) {
			present = i;
			break;
		}
	}
	const bool reserve = lua_toboolean(L, 4);
	if (reserve && present > 0) {
		lua_pushboolean(L, true);
		return 1;
	}
	if (!reserve && present == 0) {
		lua_pushboolean(L, true);
		return 1;
	}
	if (reserve && count >= MAX_SEATS) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (reserve) {
		lua_Integer venue_count = 0;
		lua_pushnil(L);
		while (lua_next(L, venues)) {
			++venue_count;
			lua_pop(L, 1);
		}
		lua_pushlstring(L, venue.data(), venue.size());
		lua_gettable(L, venues);
		const bool new_venue = lua_isnil(L, -1);
		lua_pop(L, 1);
		if (new_venue && venue_count >= MAX_VENUES) {
			lua_pushboolean(L, false);
			return 1;
		}
		std::vector<std::string> other_venues;
		lua_pushnil(L);
		while (lua_next(L, venues)) {
			if (lua_type(L, -2) == LUA_TSTRING) {
				size_t length = 0;
				const char *key = lua_tolstring(L, -2, &length);
				if (std::string(key, length) != venue)
					other_venues.emplace_back(key, length);
			}
			lua_pop(L, 1);
		}
		for (const std::string &key : other_venues) {
			lua_pushlstring(L, key.data(), key.size());
			lua_gettable(L, venues);
			const int other_homes = lua_gettop(L);
			for (lua_Integer i = lua_objlen(L, other_homes); i >= 1; --i) {
				lua_rawgeti(L, other_homes, i);
				const bool same =
						lua_type(L, -1) == LUA_TSTRING &&
						lua_objlen(L, -1) == home.size() &&
						std::string(lua_tostring(L, -1), lua_objlen(L, -1)) == home;
				lua_pop(L, 1);
				if (same) {
					const lua_Integer size = lua_objlen(L, other_homes);
					for (lua_Integer j = i; j < size; ++j) {
						lua_rawgeti(L, other_homes, j + 1);
						lua_rawseti(L, other_homes, j);
					}
					lua_pushnil(L);
					lua_rawseti(L, other_homes, size);
				}
			}
			if (lua_objlen(L, other_homes) == 0) {
				lua_pop(L, 1);
				lua_pushlstring(L, key.data(), key.size());
				lua_pushnil(L);
				lua_settable(L, venues);
			} else {
				lua_pop(L, 1);
			}
		}
		lua_pushlstring(L, home.data(), home.size());
		lua_rawseti(L, homes, lua_objlen(L, homes) + 1);
		lua_pushlstring(L, venue.data(), venue.size());
		lua_pushvalue(L, homes);
		lua_settable(L, venues);
	} else {
		for (lua_Integer i = present; i < count; ++i) {
			lua_rawgeti(L, homes, i + 1);
			lua_rawseti(L, homes, i);
		}
		lua_pushnil(L);
		lua_rawseti(L, homes, count);
		if (count == 1) {
			lua_pushlstring(L, venue.data(), venue.size());
			lua_pushnil(L);
			lua_settable(L, venues);
		}
	}
	if (!writeState(L, 1, 5, 6)) {
		lua_pushvalue(L, old_venues);
		lua_setfield(L, 1, "venues");
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_count(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || !lua_istable(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	size_t venue_length = 0;
	const char *venue_text = lua_tolstring(L, 2, &venue_length);
	const std::string venue(venue_text, venue_length);
	const double day = lua_tonumber(L, 3);
	std::unordered_set<std::string> homes;
	lua_getfield(L, 1, "venues");
	const int venues = lua_gettop(L);
	if (lua_istable(L, venues)) {
		lua_pushlstring(L, venue.data(), venue.size());
		lua_gettable(L, venues);
		if (lua_istable(L, -1)) {
			for (int i = 1, count = lua_objlen(L, -1); i <= count; ++i) {
				lua_rawgeti(L, -1, i);
				if (lua_type(L, -1) == LUA_TSTRING) {
					size_t length = 0;
					const char *home = lua_tolstring(L, -1, &length);
					homes.emplace(home, length);
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_pushnil(L);
	while (lua_next(L, 4)) {
		if (lua_istable(L, -1)) {
			const int route = lua_gettop(L);
			lua_getfield(L, route, "weekend_venue_key");
			const bool same_venue =
					lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == venue.size() &&
					std::string(lua_tostring(L, -1), lua_objlen(L, -1)) == venue;
			lua_pop(L, 1);
			lua_getfield(L, route, "weekend_venue_day");
			const bool same_day =
					lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == day;
			lua_pop(L, 1);
			if (same_venue && same_day) {
				lua_getfield(L, route, "home_key");
				if (lua_type(L, -1) == LUA_TSTRING) {
					size_t length = 0;
					const char *home = lua_tolstring(L, -1, &length);
					homes.emplace(home, length);
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_pushinteger(L, homes.size());
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_api(lua_State *L)
{
	luaL_checkany(L, 1);
	lua_newtable(L);
	const int context = lua_gettop(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, context, "storage");
	lua_newtable(L);
	lua_setfield(L, context, "cache");
	lua_newtable(L);
	const int api = lua_gettop(L);
	auto bind = [&](const char *name, lua_CFunction function) {
		lua_pushvalue(L, context);
		lua_pushcclosure(L, function, 1);
		lua_setfield(L, api, name);
	};
	bind("count", l_native_earth_citizen_weekend_api_count);
	bind("change", l_native_earth_citizen_weekend_api_change);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_count_dispatch(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_call(L, 3, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_count_factory(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	lua_getfield(L, 1, "count");
	luaL_checktype(L, -1, LUA_TFUNCTION);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_earth_citizen_weekend_count_dispatch, 2);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_api_state(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 1)) ||
			std::floor(lua_tonumber(L, 1)) != lua_tonumber(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer day = static_cast<lua_Integer>(lua_tonumber(L, 1));
	const lua_Integer bucket = ((day % 2) + 2) % 2;
	const int context = lua_upvalueindex(1);
	lua_getfield(L, context, "cache");
	const int cache = lua_gettop(L);
	lua_rawgeti(L, cache, static_cast<int>(bucket));
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "day");
		const bool current = lua_isnumber(L, -1) && lua_tointeger(L, -1) == day;
		lua_pop(L, 1);
		if (current)
			return 1;
	}
	lua_pop(L, 1);
	lua_getfield(L, context, "storage");
	const int storage = lua_gettop(L);
	lua_getfield(L, storage, "get_string");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const std::string key = "weekend_seats:" + std::to_string(bucket);
	lua_pushvalue(L, storage);
	lua_pushlstring(L, key.data(), key.size());
	lua_call(L, 2, 1);
	const int raw = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_citizen_weekend_state);
	lua_pushnumber(L, day);
	lua_pushvalue(L, raw);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "deserialize");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_call(L, 3, 1);
	const int state = lua_gettop(L);
	if (lua_istable(L, state)) {
		lua_pushvalue(L, state);
		lua_rawseti(L, cache, static_cast<int>(bucket));
	}
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_api_write(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	lua_getfield(L, lua_upvalueindex(1), "storage");
	const int storage = lua_gettop(L);
	lua_getfield(L, storage, "set_string");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, storage);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 3, 0, 0) != 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_api_count(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushcclosure(L, l_native_earth_citizen_weekend_api_state, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1))
		return 1;
	const int state = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_earth_citizen_weekend_count");
	lua_remove(L, -2);
	lua_pushvalue(L, state);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_call(L, 4, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_weekend_api_change(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushcclosure(L, l_native_earth_citizen_weekend_api_state, 1);
	lua_pushvalue(L, 3);
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int state = lua_gettop(L);
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "native_earth_citizen_weekend_change");
	lua_pushvalue(L, state);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 4);
	lua_getfield(L, core, "serialize");
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushcclosure(L, l_native_earth_citizen_weekend_api_write, 1);
	lua_call(L, 6, 1);
	return 1;
}
