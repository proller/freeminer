// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "log.h"

#include <initializer_list>
#include <string_view>

int ModApiFmMob::l_native_earth_market_context_read(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "storage");
	const int storage = lua_gettop(L);
	lua_getfield(L, storage, "get_string");
	lua_pushvalue(L, storage);
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_earth_market_context_write(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "storage");
	const int storage = lua_gettop(L);
	lua_getfield(L, storage, "set_string");
	lua_pushvalue(L, storage);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 3, 0, 0) != 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, storage, "get_string");
	lua_pushvalue(L, storage);
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, lua_equal(L, -1, 2));
	return 1;
}

int ModApiFmMob::l_native_earth_market_context_count(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "storage");
	const int storage = lua_gettop(L);
	lua_getfield(L, storage, "to_table");
	lua_pushvalue(L, storage);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pushinteger(L, 256);
		return 1;
	}
	lua_getfield(L, -1, "fields");
	if (!lua_istable(L, -1)) {
		lua_pushinteger(L, 256);
		return 1;
	}
	const int fields = lua_gettop(L);
	int count = 0;
	lua_pushnil(L);
	while (lua_next(L, fields)) {
		if (lua_type(L, -2) == LUA_TSTRING) {
			size_t length;
			const char *key = lua_tolstring(L, -2, &length);
			if (std::string_view(key, length).substr(0, 19) == "earth_market_stock:")
				++count;
		}
		lua_pop(L, 1);
	}
	lua_pushinteger(L, count);
	return 1;
}

int ModApiFmMob::l_native_earth_market_context_decode(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_objlen(L, 1) == 0 ||
			lua_objlen(L, 1) > static_cast<size_t>(luaL_checkinteger(L, 2))) {
		lua_pushnil(L);
		return 1;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "deserialize");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_earth_market_context_clear(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "write");
	lua_pushliteral(L, "earth_market_pending:");
	lua_pushvalue(L, 1);
	lua_concat(L, 2);
	lua_pushliteral(L, "");
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	lua_pushliteral(L, "earth_market_player_pending:");
	lua_pushvalue(L, 2);
	lua_concat(L, 2);
	const int key = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "read");
	lua_pushvalue(L, key);
	lua_call(L, 1, 1);
	const bool same = lua_equal(L, -1, 1);
	lua_pop(L, 1);
	if (same) {
		lua_getfield(L, lua_upvalueindex(1), "write");
		lua_pushvalue(L, key);
		lua_pushliteral(L, "");
		lua_call(L, 2, 1);
		if (!lua_toboolean(L, -1)) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_market_context_leave(lua_State *L)
{
	lua_getfield(L, 1, "get_player_name");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	const int name = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "sessions");
	lua_pushvalue(L, name);
	lua_pushnil(L);
	lua_settable(L, -3);
	return 0;
}

int ModApiFmMob::l_native_earth_market_context_join(lua_State *L)
{
	lua_getfield(L, 1, "get_player_name");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	const int name = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "after");
	lua_remove(L, -2);
	lua_pushinteger(L, 1);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, name);
	lua_pushcclosure(L, l_native_earth_market_context_join_delayed, 2);
	lua_call(L, 2, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_market_context_join_delayed(lua_State *L)
{
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "get_player_by_name");
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1))
		return 0;
	const int player = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "recover");
	lua_pushvalue(L, player);
	lua_call(L, 1, 2);
	if (!lua_toboolean(L, -2)) {
		const int error = lua_gettop(L);
		const char *text = lua_tostring(L, error);
		warningstream << "[freeminer_earth_mobs] market receipt recovery failed: "
					  << (text ? text : "unknown error") << std::endl;
		lua_getfield(L, core, "chat_send_player");
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_pushvalue(L, error);
		lua_call(L, 2, 0);
	}
	return 0;
}

int ModApiFmMob::l_native_earth_market_initialize(lua_State *L)
{
	luaL_checkstack(L, 80, "market initialization stack");
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	lua_newtable(L);
	const int context = lua_gettop(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, context, "storage");
	lua_pushvalue(L, 2);
	lua_setfield(L, context, "resolve_seller");
	lua_pushcfunction(L, l_native_earth_market_offers);
	lua_setfield(L, context, "get_offers");
	lua_pushinteger(L, 0);
	lua_setfield(L, context, "sequence");
	lua_newtable(L);
	const int sessions = lua_gettop(L);
	lua_pushvalue(L, sessions);
	lua_setfield(L, context, "sessions");
	auto capture = [&](lua_CFunction function) {
		lua_pushvalue(L, context);
		lua_pushcclosure(L, function, 1);
		return lua_gettop(L);
	};
	auto store = [&](const char *name, int index) {
		lua_pushvalue(L, index);
		lua_setfield(L, context, name);
	};
	auto bind = [&](lua_CFunction function, int expected,
						std::initializer_list<int> values) {
		lua_pushcfunction(L, function);
		lua_createtable(L, values.size(), 0);
		int index = 0;
		for (int value : values) {
			lua_pushvalue(L, value);
			lua_rawseti(L, -2, ++index);
		}
		lua_pushinteger(L, expected);
		lua_pushinteger(L, values.size());
		lua_pushcclosure(L, l_native_earth_citizen_bound_call, 4);
		return lua_gettop(L);
	};
	const int read = capture(l_native_earth_market_context_read);
	store("read", read);
	const int write = capture(l_native_earth_market_context_write);
	store("write", write);
	const int count = capture(l_native_earth_market_context_count);
	const int decode = capture(l_native_earth_market_context_decode);
	const int clear = capture(l_native_earth_market_context_clear);
	store("clear_pending", clear);
	const int load =
			bind(l_native_earth_market_load_stock, 3, {read, write, count, decode});
	store("load_stock", load);
	const int write_stock = bind(l_native_earth_market_write_stock, 3, {write});
	store("write_stock", write_stock);
	const int reconcile = bind(l_native_earth_market_reconcile, 2,
			{read, write, decode, write_stock, clear});
	const int recover = bind(l_native_earth_market_recover_player, 1, {read, reconcile});
	store("recover", recover);
	const int purchase = bind(l_native_earth_market_purchase, 3, {context});
	const int open = bind(l_native_earth_market_open, 2, {context});
	const int fields =
			bind(l_native_earth_market_receive_fields, 3, {sessions, purchase});
	const int restock = bind(l_native_earth_market_restock, 1, {3, read, write_stock});
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "register_on_player_receive_fields");
	lua_pushvalue(L, fields);
	lua_call(L, 1, 0);
	lua_getfield(L, core, "register_on_leaveplayer");
	if (lua_toboolean(L, -1)) {
		capture(l_native_earth_market_context_leave);
		lua_call(L, 1, 0);
	} else
		lua_pop(L, 1);
	lua_getfield(L, core, "register_on_joinplayer");
	if (lua_toboolean(L, -1)) {
		capture(l_native_earth_market_context_join);
		lua_call(L, 1, 0);
	} else
		lua_pop(L, 1);
	lua_getfield(L, core, "register_chatcommand");
	lua_pushliteral(L, "earth_market_restock");
	lua_createtable(L, 0, 3);
	lua_pushliteral(L, "Restock a nearby mapped Earth marketplace");
	lua_setfield(L, -2, "description");
	lua_createtable(L, 0, 1);
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "server");
	lua_setfield(L, -2, "privs");
	lua_pushvalue(L, restock);
	lua_setfield(L, -2, "func");
	lua_call(L, 2, 0);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, open);
	lua_setfield(L, -2, "open");
	return 1;
}
