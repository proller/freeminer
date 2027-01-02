// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <string>
#include <utility>

namespace
{
bool readRecord(lua_State *L, int callback, const std::string &key, std::string &value)
{
	lua_pushvalue(L, callback);
	lua_pushlstring(L, key.data(), key.size());
	lua_call(L, 1, 1);
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		return false;
	}
	size_t length = 0;
	const char *text = lua_tolstring(L, -1, &length);
	value.assign(text, length);
	lua_pop(L, 1);
	return true;
}

bool writeRecord(
		lua_State *L, int callback, const std::string &key, const std::string &value)
{
	lua_pushvalue(L, callback);
	lua_pushlstring(L, key.data(), key.size());
	lua_pushlstring(L, value.data(), value.size());
	lua_call(L, 2, 1);
	const bool written = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return written;
}

bool readResidentKey(
		lua_State *L, int callback, const std::string &home, std::string &friend_key)
{
	std::string stored;
	if (!readRecord(L, callback, "friend:" + home, stored) || stored.empty() ||
			stored.size() > 128 || stored == home)
		return false;
	std::string reciprocal;
	if (!readRecord(L, callback, "friend:" + stored, reciprocal) || reciprocal != home)
		return false;
	friend_key = std::move(stored);
	return true;
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_resident_friend(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isfunction(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	size_t length = 0;
	const char *text = lua_tolstring(L, 1, &length);
	const std::string home(text, length);
	std::string friend_key;
	if (!readResidentKey(L, 2, home, friend_key)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, friend_key.data(), friend_key.size());
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_make_friends(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_isfunction(L, 3) || !lua_isfunction(L, 4)) {
		lua_pushboolean(L, false);
		return 1;
	}
	size_t first_length = 0, second_length = 0;
	const char *first_text = lua_tolstring(L, 1, &first_length);
	const char *second_text = lua_tolstring(L, 2, &second_length);
	const std::string first(first_text, first_length), second(second_text, second_length);
	if (first.empty() || second.empty() || first.size() > 128 || second.size() > 128 ||
			first == second) {
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string first_key = "friend:" + first;
	const std::string second_key = "friend:" + second;
	std::string old_first, old_second;
	if (!readRecord(L, 3, first_key, old_first) ||
			!readRecord(L, 3, second_key, old_second)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (old_first == second && old_second == first) {
		lua_pushboolean(L, true);
		return 1;
	}
	if ((!old_first.empty() && old_first != second) ||
			(!old_second.empty() && old_second != first)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!writeRecord(L, 4, first_key, second)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!writeRecord(L, 4, second_key, first)) {
		writeRecord(L, 4, first_key, old_first);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_friend_api_resident(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "home_key");
	lua_pushcfunction(L, l_native_earth_citizen_resident_friend);
	lua_insert(L, -2);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 2, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_friend_api_weekend(lua_State *L)
{
	lua_pushcfunction(L, l_native_earth_citizen_weekend_visit_open);
	for (int i = 1; i <= 3; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 4, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_friend_api_make(lua_State *L)
{
	lua_pushcfunction(L, l_native_earth_citizen_make_friends);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_call(L, 4, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_friend_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	lua_newtable(L);
	const int result = lua_gettop(L);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_citizen_friend_api_resident, 1);
	lua_setfield(L, result, "resident_friend");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_citizen_friend_api_weekend, 1);
	lua_setfield(L, result, "weekend_visit_open");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_earth_citizen_friend_api_make, 2);
	lua_setfield(L, result, "make_friends");
	return 1;
}
