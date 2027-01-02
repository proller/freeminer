// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <initializer_list>
#include <string>

namespace
{
int failure(lua_State *L, const char *message)
{
	lua_pushboolean(L, false);
	lua_pushstring(L, message);
	return 2;
}

bool numeric_field(lua_State *L, int table, const char *name, double min, double max)
{
	lua_getfield(L, table, name);
	const double value = lua_tonumber(L, -1);
	const bool valid = lua_type(L, -1) == LUA_TNUMBER && std::isfinite(value) &&
					   std::floor(value) == value && value >= min && value <= max;
	lua_pop(L, 1);
	return valid;
}

bool string_field(lua_State *L, int table, const char *name, size_t min, size_t max)
{
	lua_getfield(L, table, name);
	const size_t length = lua_objlen(L, -1);
	const bool valid = lua_type(L, -1) == LUA_TSTRING && length >= min && length <= max;
	lua_pop(L, 1);
	return valid;
}

bool equal_field(lua_State *L, int table, const char *name, int index)
{
	lua_getfield(L, table, name);
	const bool equal = lua_equal(L, -1, index);
	lua_pop(L, 1);
	return equal;
}
}

int ModApiFmMob::l_native_earth_market_reconcile(lua_State *L)
{
	luaL_checkstack(L, 64, "market recovery stack");
	size_t market_length;
	const char *market_data = luaL_checklstring(L, 1, &market_length);
	const std::string market(market_data, market_length);
	for (int i = 3; i <= 7; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	auto read = [&](const std::string &key) {
		lua_pushvalue(L, 3);
		lua_pushlstring(L, key.data(), key.size());
		lua_call(L, 1, 1);
		return lua_gettop(L);
	};
	auto write = [&](const std::string &key, const std::string &value) {
		lua_pushvalue(L, 4);
		lua_pushlstring(L, key.data(), key.size());
		lua_pushlstring(L, value.data(), value.size());
		lua_call(L, 2, 1);
		const bool ok = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return ok;
	};
	auto decode = [&](int raw, int limit) {
		lua_pushvalue(L, 5);
		lua_pushvalue(L, raw);
		lua_pushinteger(L, limit);
		lua_call(L, 2, 1);
		return lua_gettop(L);
	};
	auto check = [&](lua_CFunction function, std::initializer_list<int> args) {
		lua_pushcfunction(L, function);
		for (int index : args)
			lua_pushvalue(L, index);
		lua_call(L, args.size(), 1);
		const bool ok = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return ok;
	};
	const int raw = read("earth_market_pending:" + market);
	if (lua_isnil(L, raw))
		return failure(L, "market transaction storage is unavailable");
	if (lua_toboolean(L, 2)) {
		lua_getfield(L, 2, "get_player_name");
		lua_pushvalue(L, 2);
		lua_call(L, 1, 1);
	} else {
		lua_pushnil(L);
	}
	const int name = lua_gettop(L);
	if (lua_type(L, raw) == LUA_TSTRING && lua_objlen(L, raw) == 0) {
		if (lua_type(L, name) == LUA_TSTRING) {
			size_t length;
			const char *text = lua_tolstring(L, name, &length);
			const std::string player_key =
					"earth_market_player_pending:" + std::string(text, length);
			const int indexed = read(player_key);
			if (lua_equal(L, indexed, 1))
				write(player_key, "");
			lua_pop(L, 1);
		}
		lua_pushboolean(L, true);
		return 1;
	}
	const int pending = decode(raw, 32768);
	if (!lua_istable(L, pending) || !numeric_field(L, pending, "version", 1, 1) ||
			!equal_field(L, pending, "market_key", 1) ||
			!string_field(L, pending, "player", 1, 32768) ||
			!string_field(L, pending, "signature", 0, 4096) ||
			!numeric_field(L, pending, "offer_id", 1, 4) ||
			!equal_field(L, pending, "player", name) ||
			!numeric_field(L, pending, "player_size", 1, 64))
		return failure(L, "a market purchase needs recovery by its original player");
	lua_getfield(L, pending, "stock_before");
	const int before = lua_gettop(L);
	lua_getfield(L, pending, "stock_after");
	const int after = lua_gettop(L);
	lua_getfield(L, pending, "offer_id");
	const int offer_id = lua_gettop(L);
	if (!check(l_native_earth_market_valid_transition, {before, after, offer_id}))
		return failure(L, "a market purchase needs recovery by its original player");
	const int stock_raw = read("earth_market_stock:" + market);
	const int stock = decode(stock_raw, 8192);
	if (!lua_istable(L, stock) || !numeric_field(L, stock, "version", 1, 1))
		return failure(L,
				"market stock conflicts with a pending purchase; contact an administrator");
	lua_getfield(L, pending, "signature");
	const int signature = lua_gettop(L);
	if (!equal_field(L, stock, "signature", signature))
		return failure(L,
				"market stock conflicts with a pending purchase; contact an administrator");
	lua_getfield(L, stock, "counts");
	const int counts = lua_gettop(L);
	if (!check(l_native_earth_market_valid_count_map, {counts}) ||
			(!check(l_native_earth_market_same_counts, {counts, before}) &&
					!check(l_native_earth_market_same_counts, {counts, after})))
		return failure(L,
				"market stock conflicts with a pending purchase; contact an administrator");
	lua_getfield(L, 2, "get_inventory");
	lua_pushvalue(L, 2);
	lua_call(L, 1, 1);
	const int inventory = lua_gettop(L);
	if (!lua_toboolean(L, inventory))
		return failure(L, "player inventory does not match the pending market purchase");
	lua_getfield(L, inventory, "get_size");
	lua_pushvalue(L, inventory);
	lua_pushliteral(L, "main");
	lua_call(L, 2, 1);
	const int size = lua_gettop(L);
	lua_getfield(L, pending, "player_size");
	const bool same_size = lua_equal(L, -1, size);
	lua_pop(L, 1);
	lua_getfield(L, pending, "player_changes");
	const int changes = lua_gettop(L);
	if (!same_size || !check(l_native_earth_market_valid_changes, {changes, size}))
		return failure(L, "player inventory does not match the pending market purchase");
	lua_pushcfunction(L, l_native_earth_market_apply_changes);
	lua_pushvalue(L, inventory);
	lua_pushvalue(L, changes);
	lua_call(L, 2, 2);
	if (!lua_toboolean(L, -2))
		return 2;
	lua_pop(L, 2);
	if (check(l_native_earth_market_same_counts, {counts, before})) {
		lua_pushvalue(L, 6);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, signature);
		lua_pushvalue(L, after);
		lua_call(L, 3, 1);
		const bool written = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!written)
			return failure(
					L, "purchase items were applied; market stock recovery will retry");
	}
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, name);
	lua_call(L, 2, 1);
	const bool cleared = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!cleared)
		return failure(L, "purchase was applied; transaction receipt cleanup will retry");
	lua_pushboolean(L, true);
	return 1;
}
