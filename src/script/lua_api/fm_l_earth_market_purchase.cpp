// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_converter.h"
#include "porting.h"

#include <string>

namespace
{
int failure(lua_State *L, const char *message)
{
	lua_pushboolean(L, false);
	lua_pushstring(L, message);
	return 2;
}
}

int ModApiFmMob::l_native_earth_market_purchase(lua_State *L)
{
	luaL_checkstack(L, 80, "market purchase stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	lua_getfield(L, 2, "get_player_name");
	lua_pushvalue(L, 2);
	lua_call(L, 1, 1);
	const int name = lua_gettop(L);
	lua_getfield(L, 1, "object");
	const int seller = lua_gettop(L);
	lua_getfield(L, 1, "market_key");
	const int market = lua_gettop(L);
	auto seller_is_current = [&]() {
		lua_getfield(L, 4, "resolve_seller");
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, seller);
		lua_setfield(L, -2, "object");
		lua_call(L, 1, 1);
		const bool same = lua_equal(L, -1, market);
		lua_pop(L, 1);
		return same;
	};
	lua_getfield(L, 1, "expires");
	const double expires = luaL_checknumber(L, -1);
	lua_pop(L, 1);
	if (!seller_is_current() ||
			static_cast<double>(porting::getTimeUs()) / 1000000.0 > expires ||
			!lua_toboolean(L, seller))
		return failure(L, "This market offer is no longer available");
	lua_getfield(L, seller, "get_pos");
	lua_pushvalue(L, seller);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1))
		return failure(L, "This market offer is no longer available");
	lua_pop(L, 1);
	lua_getfield(L, 2, "get_pos");
	lua_pushvalue(L, 2);
	lua_call(L, 1, 1);
	const int player_pos = lua_gettop(L);
	lua_getfield(L, seller, "get_pos");
	lua_pushvalue(L, seller);
	lua_call(L, 1, 1);
	const int seller_pos = lua_gettop(L);
	if (!lua_toboolean(L, player_pos) || !lua_toboolean(L, seller_pos))
		return failure(L, "Market approach is unavailable");
	const v3opos_t a = check_v3o(L, player_pos), b = check_v3o(L, seller_pos);
	const double dx = a.X - b.X, dy = a.Y - b.Y, dz = a.Z - b.Z;
	if (dx * dx + dy * dy + dz * dz > 16)
		return failure(L, "Move closer to the market seller");
	lua_getfield(L, seller, "get_guid");
	if (!lua_isfunction(L, -1))
		return failure(L, "The market seller changed");
	lua_pushvalue(L, seller);
	lua_call(L, 1, 1);
	lua_getfield(L, 1, "guid");
	const bool same_guid = lua_equal(L, -1, -2);
	lua_pop(L, 2);
	if (!same_guid)
		return failure(L, "The market seller changed");
	lua_getfield(L, 4, "get_offers");
	lua_call(L, 0, 3);
	const int offers = lua_gettop(L) - 2, signature = offers + 1,
			  offer_error = offers + 2;
	if (!lua_toboolean(L, offers)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, offer_error);
		return 2;
	}
	lua_getfield(L, 1, "signature");
	const bool same_signature = lua_equal(L, -1, signature);
	lua_pop(L, 1);
	if (!same_signature)
		return failure(L, "Market offers changed; open them again");
	lua_pushnil(L);
	const int selected = lua_gettop(L);
	for (int i = 1, count = lua_objlen(L, offers); i <= count; ++i) {
		lua_rawgeti(L, offers, i);
		lua_getfield(L, -1, "id");
		const bool matches = lua_equal(L, -1, 3);
		lua_pop(L, 1);
		if (matches) {
			lua_replace(L, selected);
			break;
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, 1, "offer_ids");
	lua_pushvalue(L, 3);
	lua_gettable(L, -2);
	const bool offered = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!lua_toboolean(L, selected) || !offered)
		return failure(L, "That market offer is no longer available");
	lua_getfield(L, 4, "load_stock");
	lua_pushvalue(L, market);
	lua_pushvalue(L, offers);
	lua_pushvalue(L, signature);
	lua_call(L, 3, 2);
	const int counts = lua_gettop(L) - 1;
	if (!lua_toboolean(L, counts)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, counts + 1);
		return 2;
	}
	lua_pushvalue(L, 3);
	lua_gettable(L, counts);
	const bool in_stock = luaL_checknumber(L, -1) >= 1;
	lua_pop(L, 1);
	if (!in_stock)
		return failure(L, "That market offer is sold out");
	lua_pushcfunction(L, l_native_earth_market_plan_purchase);
	lua_pushvalue(L, 2);
	lua_getfield(L, selected, "sale");
	lua_getfield(L, selected, "price");
	lua_call(L, 3, 4);
	const int changes = lua_gettop(L) - 3, plan_error = changes + 1;
	const int inventory_size = changes + 2, inventory = changes + 3;
	if (!lua_toboolean(L, changes)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, plan_error);
		return 2;
	}
	if (!seller_is_current())
		return failure(L, "The market is now closed");
	lua_newtable(L);
	const int after = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, counts)) {
		lua_pushvalue(L, -2);
		lua_pushvalue(L, -2);
		lua_settable(L, after);
		lua_pop(L, 1);
	}
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 3);
	lua_gettable(L, after);
	lua_pushnumber(L, luaL_checknumber(L, -1) - 1);
	lua_remove(L, -2);
	lua_settable(L, after);
	lua_createtable(L, 0, 8);
	const int pending = lua_gettop(L);
	lua_pushinteger(L, 1);
	lua_setfield(L, pending, "version");
	lua_pushvalue(L, name);
	lua_setfield(L, pending, "player");
	lua_pushvalue(L, market);
	lua_setfield(L, pending, "market_key");
	lua_pushvalue(L, signature);
	lua_setfield(L, pending, "signature");
	lua_pushvalue(L, 3);
	lua_setfield(L, pending, "offer_id");
	lua_pushvalue(L, counts);
	lua_setfield(L, pending, "stock_before");
	lua_pushvalue(L, after);
	lua_setfield(L, pending, "stock_after");
	lua_pushvalue(L, inventory_size);
	lua_setfield(L, pending, "player_size");
	lua_pushvalue(L, changes);
	lua_setfield(L, pending, "player_changes");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	lua_remove(L, -2);
	lua_pushvalue(L, pending);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING ||
			lua_objlen(L, -1) > 32768)
		return failure(L, "Could not save market purchase intent");
	const int raw = lua_gettop(L);
	size_t market_length, name_length;
	const char *market_text = luaL_checklstring(L, market, &market_length);
	const char *name_text = luaL_checklstring(L, name, &name_length);
	const std::string pending_key =
			"earth_market_pending:" + std::string(market_text, market_length);
	const std::string player_key =
			"earth_market_player_pending:" + std::string(name_text, name_length);
	auto read = [&](const std::string &key) {
		lua_getfield(L, 4, "read");
		lua_pushlstring(L, key.data(), key.size());
		lua_call(L, 1, 1);
		return lua_gettop(L);
	};
	auto write = [&](const std::string &key, int value) {
		lua_getfield(L, 4, "write");
		lua_pushlstring(L, key.data(), key.size());
		lua_pushvalue(L, value);
		lua_call(L, 2, 1);
		const bool ok = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return ok;
	};
	const int saved_pending = read(pending_key);
	const int saved_player = read(player_key);
	const bool empty = lua_type(L, saved_pending) == LUA_TSTRING &&
					   lua_objlen(L, saved_pending) == 0 &&
					   lua_type(L, saved_player) == LUA_TSTRING &&
					   lua_objlen(L, saved_player) == 0;
	lua_pop(L, 2);
	if (!empty)
		return failure(L, "Another market purchase needs recovery first");
	if (!write(player_key, market))
		return failure(L, "Could not save player purchase receipt");
	if (!write(pending_key, raw)) {
		const int saved = read(pending_key);
		if (lua_type(L, saved) == LUA_TSTRING && lua_objlen(L, saved) == 0) {
			lua_pushliteral(L, "");
			write(player_key, lua_gettop(L));
			return failure(
					L, "Could not save market purchase intent; inventory is unchanged");
		}
		return failure(L,
				"Market purchase intent is uncertain; inventory is unchanged until recovery");
	}
	lua_pushcfunction(L, l_native_earth_market_apply_changes);
	lua_pushvalue(L, inventory);
	lua_pushvalue(L, changes);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1))
		return failure(L, "Purchase is pending recovery; reconnect before trading again");
	lua_pop(L, 1);
	lua_getfield(L, 4, "write_stock");
	lua_pushvalue(L, market);
	lua_pushvalue(L, signature);
	lua_pushvalue(L, after);
	lua_call(L, 3, 1);
	if (!lua_toboolean(L, -1))
		return failure(L, "Items were applied; market stock receipt is pending recovery");
	lua_pop(L, 1);
	lua_getfield(L, 4, "clear_pending");
	lua_pushvalue(L, market);
	lua_pushvalue(L, name);
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1))
		return failure(L, "Purchase completed; receipt cleanup is pending recovery");
	lua_pushboolean(L, true);
	lua_pushliteral(L, "Purchase complete");
	return 2;
}
