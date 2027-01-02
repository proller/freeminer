// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cctype>
#include <string>

namespace
{
int fail(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}

bool valid_key(lua_State *L, int index)
{
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	size_t length;
	const char *key = lua_tolstring(L, index, &length);
	if (length == 0 || length > 192)
		return false;
	for (size_t i = 0; i < length; ++i) {
		const unsigned char ch = key[i];
		if (!std::isalnum(ch) && ch != ':' && ch != '_' && ch != '-')
			return false;
	}
	return true;
}

bool serialize_stock(lua_State *L, int signature, int counts)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	lua_remove(L, -2);
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "version");
	lua_pushvalue(L, signature);
	lua_setfield(L, -2, "signature");
	lua_pushvalue(L, counts);
	lua_setfield(L, -2, "counts");
	return lua_pcall(L, 1, 1, 0) == 0 && lua_type(L, -1) == LUA_TSTRING &&
		   lua_objlen(L, -1) <= 8192;
}
}

int ModApiFmMob::l_native_earth_market_valid_key(lua_State *L)
{
	lua_pushboolean(L, valid_key(L, 1));
	return 1;
}

int ModApiFmMob::l_native_earth_market_load_stock(lua_State *L)
{
	luaL_checkstack(L, 24, "market stock stack");
	if (!valid_key(L, 1))
		return fail(L, "invalid market identity");
	for (int i = 4; i <= 7; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	size_t length;
	const char *market = lua_tolstring(L, 1, &length);
	const std::string key = "earth_market_stock:" + std::string(market, length);
	lua_pushvalue(L, 4);
	lua_pushlstring(L, key.data(), key.size());
	lua_call(L, 1, 1);
	const int raw = lua_gettop(L);
	if (lua_isnil(L, raw))
		return fail(L, "market stock storage is unavailable");
	if (lua_type(L, raw) != LUA_TSTRING)
		return fail(L, "market stock storage is unavailable");
	if (lua_objlen(L, raw) != 0) {
		lua_pushvalue(L, 7);
		lua_pushvalue(L, raw);
		lua_pushinteger(L, 8192);
		lua_call(L, 2, 1);
		if (!lua_istable(L, -1))
			return fail(L, "market stock record is corrupt");
		const int record = lua_gettop(L);
		lua_getfield(L, record, "version");
		const bool version = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
		lua_pop(L, 1);
		lua_getfield(L, record, "signature");
		const bool signature_valid = lua_type(L, -1) == LUA_TSTRING;
		const bool signature_matches = lua_equal(L, -1, 3);
		lua_pop(L, 1);
		lua_getfield(L, record, "counts");
		if (!version || !signature_valid || !lua_istable(L, -1))
			return fail(L, "market stock record is corrupt");
		const int counts = lua_gettop(L);
		if (signature_matches) {
			lua_pushcfunction(L, l_native_earth_market_valid_counts);
			lua_pushvalue(L, counts);
			lua_pushvalue(L, 2);
			lua_call(L, 2, 1);
			if (!lua_toboolean(L, -1))
				return fail(L, "market stock record is corrupt");
			lua_pushvalue(L, counts);
			return 1;
		}
	} else {
		lua_pushvalue(L, 6);
		lua_call(L, 0, 1);
		const double count = luaL_checknumber(L, -1);
		lua_pop(L, 1);
		if (count >= 256)
			return fail(L, "Earth marketplace stock record limit reached");
	}
	lua_pushcfunction(L, l_native_earth_market_initial_counts);
	lua_pushvalue(L, 2);
	lua_call(L, 1, 1);
	const int counts = lua_gettop(L);
	if (!serialize_stock(L, 3, counts))
		return fail(L, "could not initialize market stock");
	const int serialized = lua_gettop(L);
	lua_pushvalue(L, 5);
	lua_pushlstring(L, key.data(), key.size());
	lua_pushvalue(L, serialized);
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1))
		return fail(L, "could not initialize market stock");
	lua_pushvalue(L, counts);
	return 1;
}

int ModApiFmMob::l_native_earth_market_write_stock(lua_State *L)
{
	size_t length;
	const char *market = luaL_checklstring(L, 1, &length);
	const std::string key = "earth_market_stock:" + std::string(market, length);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	if (!serialize_stock(L, 2, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int serialized = lua_gettop(L);
	lua_pushvalue(L, 4);
	lua_pushlstring(L, key.data(), key.size());
	lua_pushvalue(L, serialized);
	lua_call(L, 2, 1);
	lua_pushboolean(L, lua_toboolean(L, -1));
	return 1;
}
