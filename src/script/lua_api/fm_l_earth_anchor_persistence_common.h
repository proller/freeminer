#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "util/hashing.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace
{
int answer(lua_State *L, bool value)
{
	lua_pushboolean(L, value);
	return 1;
}

std::string fingerprint(std::string_view value)
{
	const std::string digest = hashing::sha256(value);
	static constexpr char hex[] = "0123456789abcdef";
	std::string encoded;
	encoded.reserve(digest.size() * 2);
	for (unsigned char byte : digest) {
		encoded.push_back(hex[byte >> 4]);
		encoded.push_back(hex[byte & 0x0f]);
	}
	return std::to_string(value.size()) + ":" + encoded;
}
} // namespace

namespace
{
bool store_rebuild(lua_State *L, int storage, int payload)
{
	lua_getfield(L, storage, "set_string");
	lua_pushvalue(L, storage);
	lua_pushliteral(L, "anchor_background_rebuild:state");
	lua_pushvalue(L, payload);
	if (lua_pcall(L, 3, 0, 0) != 0)
		lua_pop(L, 1);
	lua_getfield(L, storage, "get_string");
	lua_pushvalue(L, storage);
	lua_pushliteral(L, "anchor_background_rebuild:state");
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool match = lua_equal(L, -1, payload);
	lua_pop(L, 1);
	return match;
}

bool storage_write(lua_State *L, int storage, const char *key, const char *value)
{
	lua_getfield(L, storage, "set_string");
	lua_pushvalue(L, storage);
	lua_pushstring(L, key);
	lua_pushstring(L, value);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool accepted = !lua_isboolean(L, -1) || lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!accepted)
		return false;
	lua_getfield(L, storage, "get_string");
	lua_pushvalue(L, storage);
	lua_pushstring(L, key);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool matches =
			lua_type(L, -1) == LUA_TSTRING && std::string(lua_tostring(L, -1)) == value;
	lua_pop(L, 1);
	return matches;
}

bool valid_delete_key(const std::string &key, const std::string &index_key)
{
	if (key == index_key || key == "anchor_route:index")
		return true;
	static const std::regex batch("^anchor_cache:batch:-?[0-9]+:-?[0-9]+:-?[0-9]+$");
	static const std::regex route("^anchor_route:[0-9]+@-?[0-9]+:-?[0-9]+:-?[0-9]+$");
	return (key.size() > 19 && std::regex_match(key, batch)) ||
		   (key.size() <= 141 && std::regex_match(key, route));
}

bool persist_delete_queue(lua_State *L, int storage, int state)
{
	lua_getfield(L, state, "ready");
	const bool ready = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, state, "dirty");
	const bool dirty = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!ready || !dirty)
		return false;
	lua_getfield(L, state, "pending");
	const int pending = lua_gettop(L);
	std::string serialized;
	if (lua_objlen(L, pending) != 0) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "serialize");
		lua_remove(L, -2);
		lua_createtable(L, 0, 2);
		lua_pushinteger(L, 1);
		lua_setfield(L, -2, "version");
		lua_pushvalue(L, pending);
		lua_setfield(L, -2, "keys");
		if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING ||
				lua_objlen(L, -1) > 131072) {
			lua_pop(L, 2);
			return false;
		}
		serialized = lua_tostring(L, -1);
		lua_pop(L, 1);
	}
	const bool saved =
			storage_write(L, storage, "anchor_cache:delete_retry_v1", serialized.c_str());
	lua_pop(L, 1);
	if (saved) {
		lua_pushboolean(L, false);
		lua_setfield(L, state, "dirty");
	}
	return saved;
}
}
