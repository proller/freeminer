// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "porting.h"

namespace
{
int message(lua_State *L, bool success, const char *text)
{
	lua_pushboolean(L, success);
	lua_pushstring(L, text);
	return 2;
}
}

int ModApiFmMob::l_native_earth_market_recover_player(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	if (!lua_toboolean(L, 1))
		return message(L, false, "invalid player identity");
	lua_getfield(L, 1, "get_player_name");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) == 0 ||
			lua_objlen(L, -1) > 64)
		return message(L, false, "invalid player identity");
	const int name = lua_gettop(L);
	lua_pushvalue(L, 2);
	lua_pushliteral(L, "earth_market_player_pending:");
	lua_pushvalue(L, name);
	lua_concat(L, 2);
	lua_call(L, 1, 1);
	const int key = lua_gettop(L);
	if (lua_isnil(L, key))
		return message(L, false, "market transaction storage is unavailable");
	if (lua_type(L, key) == LUA_TSTRING && lua_objlen(L, key) == 0) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushcfunction(L, l_native_earth_market_valid_key);
	lua_pushvalue(L, key);
	lua_call(L, 1, 1);
	const bool valid = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!valid)
		return message(
				L, false, "player market receipt is corrupt; contact an administrator");
	lua_pushvalue(L, 3);
	lua_pushvalue(L, key);
	lua_pushvalue(L, 1);
	lua_call(L, 2, LUA_MULTRET);
	return lua_gettop(L) - key;
}

int ModApiFmMob::l_native_earth_market_receive_fields(lua_State *L)
{
	luaL_checkstack(L, 32, "market fields stack");
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	if (!lua_toboolean(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 1, "get_player_name");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	const int name = lua_gettop(L);
	if (!lua_toboolean(L, name)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, name);
	lua_gettable(L, 4);
	const int session = lua_gettop(L);
	if (!lua_istable(L, session)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, session, "formname");
	const bool same_form = lua_equal(L, -1, 2);
	lua_pop(L, 1);
	if (!same_form) {
		lua_pushboolean(L, false);
		return 1;
	}
	auto clear = [&]() {
		lua_pushvalue(L, name);
		lua_pushnil(L);
		lua_settable(L, 4);
	};
	lua_getfield(L, 3, "quit");
	const bool quit = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, session, "expires");
	const bool expired = static_cast<double>(porting::getTimeUs()) / 1000000.0 >
						 luaL_checknumber(L, -1);
	lua_pop(L, 1);
	if (quit || expired) {
		clear();
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, session, "offer_ids");
	const int ids = lua_gettop(L);
	lua_pushnil(L);
	int chosen = 0;
	while (lua_next(L, ids)) {
		lua_pushliteral(L, "buy_");
		lua_pushvalue(L, -3);
		lua_concat(L, 2);
		lua_gettable(L, 3);
		const bool pressed = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (pressed) {
			lua_pushvalue(L, -2);
			chosen = lua_gettop(L);
			break;
		}
		lua_pop(L, 1);
	}
	if (!chosen) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushvalue(L, 5);
	lua_pushvalue(L, session);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, chosen);
	lua_call(L, 3, 2);
	const int response = lua_gettop(L);
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "chat_send_player");
	lua_pushvalue(L, name);
	lua_pushvalue(L, response);
	lua_call(L, 2, 0);
	clear();
	lua_getfield(L, core, "close_formspec");
	if (lua_toboolean(L, -1)) {
		lua_pushvalue(L, name);
		lua_pushvalue(L, 2);
		lua_call(L, 2, 0);
	} else {
		lua_pop(L, 1);
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_market_restock(lua_State *L)
{
	luaL_checkstack(L, 32, "market restock stack");
	for (int i = 2; i <= 4; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_player_by_name");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1))
		return message(L, false, "Stand within 8 nodes of a mapped marketplace");
	lua_getfield(L, -1, "get_pos");
	lua_pushvalue(L, -2);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1))
		return message(L, false, "Stand within 8 nodes of a mapped marketplace");
	lua_pushvalue(L, 2);
	lua_pushvalue(L, -2);
	lua_call(L, 1, 1);
	const int market = lua_gettop(L);
	if (!lua_toboolean(L, market))
		return message(L, false, "Stand within 8 nodes of a mapped marketplace");
	lua_pushvalue(L, 3);
	lua_pushliteral(L, "earth_market_pending:");
	lua_pushvalue(L, market);
	lua_concat(L, 2);
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1))
		return message(L, false, "Market transaction storage is unavailable");
	if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) != 0)
		return message(
				L, false, "A pending purchase must be recovered before restocking");
	lua_pushcfunction(L, l_native_earth_market_offers);
	lua_call(L, 0, 3);
	const int offers = lua_gettop(L) - 2, signature = offers + 1;
	if (!lua_toboolean(L, offers)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, offers + 2);
		return 2;
	}
	if (lua_objlen(L, offers) == 0)
		return message(L, false, "No valid market offers are configured");
	lua_pushvalue(L, 4);
	lua_pushvalue(L, market);
	lua_pushvalue(L, signature);
	lua_pushcfunction(L, l_native_earth_market_initial_counts);
	lua_pushvalue(L, offers);
	lua_call(L, 1, 1);
	lua_call(L, 3, 1);
	if (!lua_toboolean(L, -1))
		return message(L, false, "Could not save marketplace stock");
	return message(L, true, "Nearby marketplace restocked");
}
