#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_content.h"
#include "gamedef.h"
#include "inventory.h"
#include "log.h"
#include "serverenvironment.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
constexpr const char *rollback_context_metatable = "FreeminerEarthCitizenRollback";
struct RollbackRetry
{
	std::string record, marker;
	std::optional<std::string> guid;
};
struct DeathRetry
{
	std::string record, marker;
};
struct RollbackContext
{
	std::unordered_map<std::string, RollbackRetry> retries;
	std::unordered_map<std::string, DeathRetry> deaths;
};
std::optional<std::string> read_record(lua_State *L, int callback, const std::string &key)
{
	lua_pushvalue(L, callback);
	lua_pushlstring(L, key.data(), key.size());
	lua_call(L, 1, 1);
	std::optional<std::string> result;
	if (lua_type(L, -1) == LUA_TSTRING) {
		size_t length;
		const char *value = lua_tolstring(L, -1, &length);
		result.emplace(value, length);
	}
	lua_pop(L, 1);
	return result;
}

bool write_record(
		lua_State *L, int callback, const std::string &key, const std::string &value)
{
	lua_pushvalue(L, callback);
	lua_pushlstring(L, key.data(), key.size());
	lua_pushlstring(L, value.data(), value.size());
	lua_call(L, 2, 1);
	const bool result = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return result;
}

bool validSingleItemStack(lua_State *L, const std::string &item)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushlstring(L, item.data(), item.size());
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_isuserdata(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	const int stack = lua_gettop(L);
	lua_getfield(L, stack, "is_empty");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, stack);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	const bool empty = lua_toboolean(L, -1) != 0;
	lua_settop(L, stack);
	lua_getfield(L, stack, "get_count");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, stack);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	const bool one = lua_type(L, -1) == LUA_TNUMBER && lua_tointeger(L, -1) == 1;
	lua_settop(L, base);
	return !empty && one;
}

int boolean_result(lua_State *L, bool value)
{
	lua_pushboolean(L, value);
	return 1;
}
}
