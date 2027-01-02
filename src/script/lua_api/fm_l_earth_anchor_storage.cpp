// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_anchor_persistence_common.h"

int ModApiFmMob::l_native_earth_anchor_storage_writer(lua_State *L)
{
	luaL_checkany(L, 1);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_anchor_storage_write, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_storage_write(lua_State *L)
{
	size_t key_length = 0;
	size_t value_length = 0;
	const char *key_data = luaL_checklstring(L, 1, &key_length);
	const char *value_data = luaL_checklstring(L, 2, &value_length);
	const std::string key(key_data, key_length);
	const std::string value(value_data, value_length);
	const bool saved = storage_write(L, lua_upvalueindex(1), key.c_str(), value.c_str());
	lua_pushboolean(L, saved);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_storage_delete_clear(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	lua_pushcfunction(L, l_native_earth_anchor_storage_delete);
	lua_pushvalue(L, lua_upvalueindex(1)); // Storage.
	lua_pushvalue(L, lua_upvalueindex(2)); // Delete retry state.
	lua_pushliteral(L, "clear");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, lua_upvalueindex(3)); // Retry limit.
	lua_call(L, 5, 1);
	const bool cleared = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!cleared) {
		lua_getglobal(L, "core");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "log");
			lua_remove(L, -2);
			if (lua_isfunction(L, -1)) {
				lua_pushliteral(L, "warning");
				lua_pushliteral(
						L, "[freeminer_earth_mobs] storage cleanup deferred for ");
				size_t length = 0;
				const char *key = lua_tolstring(L, 1, &length);
				lua_pushlstring(L, key, length);
				lua_concat(L, 2);
				lua_pcall(L, 2, 0, 0);
			} else {
				lua_pop(L, 1);
			}
		} else {
			lua_pop(L, 1);
		}
	}
	lua_pushboolean(L, cleared);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_storage_delete_retry(lua_State *L)
{
	lua_Number requested = luaL_optnumber(L, 1, 4);
	if (!std::isfinite(requested))
		return luaL_argerror(L, 1, "expected a finite retry limit");
	requested = std::floor(requested);
	const lua_Integer maximum = lua_tointeger(L, lua_upvalueindex(3));
	const lua_Integer limit = static_cast<lua_Integer>(
			std::max<lua_Number>(0, std::min<lua_Number>(requested, maximum)));
	lua_pushcfunction(L, l_native_earth_anchor_storage_delete);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_pushliteral(L, "retry");
	lua_pushinteger(L, limit);
	lua_call(L, 4, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_storage_delete_api(lua_State *L)
{
	if (!lua_istable(L, 1) && !lua_isuserdata(L, 1))
		luaL_argerror(L, 1, "storage reference expected");
	luaL_checktype(L, 2, LUA_TSTRING);
	const lua_Integer limit = luaL_checkinteger(L, 3);
	lua_newtable(L);
	const int state = lua_gettop(L);
	lua_newtable(L);
	lua_setfield(L, state, "pending");
	lua_newtable(L);
	lua_setfield(L, state, "set");
	lua_pushboolean(L, false);
	lua_setfield(L, state, "ready");
	lua_pushboolean(L, false);
	lua_setfield(L, state, "dirty");
	lua_pushcfunction(L, l_native_earth_anchor_storage_delete);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, state);
	lua_pushliteral(L, "load");
	lua_pushinteger(L, limit);
	lua_pushvalue(L, 2);
	lua_call(L, 5, 1);
	const bool valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_newtable(L);
	const int api = lua_gettop(L);
	lua_pushboolean(L, valid);
	lua_setfield(L, api, "valid");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, state);
	lua_pushinteger(L, limit);
	lua_pushcclosure(L, l_native_earth_anchor_storage_delete_clear, 3);
	lua_setfield(L, api, "clear");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, state);
	lua_pushinteger(L, limit);
	lua_pushcclosure(L, l_native_earth_anchor_storage_delete_retry, 3);
	lua_setfield(L, api, "retry");
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_save_rebuild(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	lua_remove(L, -2);
	lua_createtable(L, 0, 7);
	lua_pushinteger(L, 2);
	lua_setfield(L, -2, "version");
	lua_pushvalue(L, 2);
	lua_setfield(L, -2, "identity");
	for (const char *name : {"queue", "next_index", "completed", "failed"}) {
		lua_getfield(L, 1, name);
		lua_setfield(L, -2, name);
	}
	lua_getfield(L, 3, "background_rebuild_retry_queue");
	lua_setfield(L, -2, "retry_queue");
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
		return answer(L, false);
	return answer(L, store_rebuild(L, 4, lua_gettop(L)));
}

int ModApiFmMob::l_native_earth_anchor_clear_rebuild(lua_State *L)
{
	lua_pushliteral(L, "");
	return answer(L, store_rebuild(L, 1, lua_gettop(L)));
}

int ModApiFmMob::l_native_earth_anchor_dense_size(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	const double maximum = luaL_checknumber(L, 2);
	int count = 0;
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		const double key = lua_tonumber(L, -2);
		if (lua_type(L, -2) != LUA_TNUMBER || !std::isfinite(key) ||
				std::floor(key) != key || key < 1 || key > maximum || ++count > maximum) {
			lua_pushnil(L);
			return 1;
		}
		lua_pop(L, 1);
	}
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		const bool present = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (!present) {
			lua_pushnil(L);
			return 1;
		}
	}
	lua_pushinteger(L, count);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_storage_delete(lua_State *L)
{
	if (!lua_istable(L, 1) && !lua_isuserdata(L, 1))
		luaL_argerror(L, 1, "storage reference expected");
	luaL_checktype(L, 2, LUA_TTABLE);
	const char *mode = luaL_checkstring(L, 3);
	const int storage = 1;
	const int state = 2;
	if (std::string(mode) == "load") {
		const lua_Integer limit = luaL_checkinteger(L, 4);
		lua_getfield(L, storage, "get_string");
		lua_pushvalue(L, storage);
		lua_pushliteral(L, "anchor_cache:delete_retry_v1");
		if (lua_pcall(L, 2, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return answer(L, false);
		}
		if (lua_objlen(L, -1) == 0) {
			lua_newtable(L);
			lua_setfield(L, state, "pending");
			lua_newtable(L);
			lua_setfield(L, state, "set");
			lua_pushboolean(L, true);
			lua_setfield(L, state, "ready");
			return answer(L, true);
		}
		if (lua_objlen(L, -1) > 131072) {
			lua_pop(L, 1);
			return answer(L, false);
		}
		const int raw = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "deserialize");
		lua_remove(L, -2);
		lua_pushvalue(L, raw);
		lua_pushboolean(L, true);
		if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
			lua_pop(L, 2);
			return answer(L, false);
		}
		const int saved = lua_gettop(L);
		lua_getfield(L, saved, "version");
		const bool version = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
		lua_pop(L, 1);
		lua_getfield(L, saved, "keys");
		const int keys = lua_gettop(L);
		const int count = lua_objlen(L, keys);
		if (!version || !lua_istable(L, keys) || count > limit) {
			lua_pop(L, 3);
			return answer(L, false);
		}
		int key_count = 0;
		lua_pushnil(L);
		while (lua_next(L, keys)) {
			const bool index_valid =
					lua_type(L, -2) == LUA_TNUMBER &&
					lua_tonumber(L, -2) == std::floor(lua_tonumber(L, -2)) &&
					lua_tonumber(L, -2) >= 1 && lua_tonumber(L, -2) <= limit;
			lua_pop(L, 1);
			if (!index_valid) {
				lua_pop(L, 1);
				lua_pop(L, 3);
				return answer(L, false);
			}
			++key_count;
		}
		if (key_count != count) {
			lua_pop(L, 3);
			return answer(L, false);
		}
		lua_newtable(L);
		const int pending = lua_gettop(L);
		lua_newtable(L);
		const int set = lua_gettop(L);
		for (int i = 1; i <= count; ++i) {
			lua_rawgeti(L, keys, i);
			const bool valid = lua_type(L, -1) == LUA_TSTRING &&
							   valid_delete_key(lua_tostring(L, -1), lua_tostring(L, 5));
			if (!valid) {
				lua_pop(L, 4);
				return answer(L, false);
			}
			lua_pushvalue(L, -1);
			lua_pushboolean(L, true);
			lua_settable(L, set);
			lua_rawseti(L, pending, i);
		}
		lua_pushvalue(L, pending);
		lua_setfield(L, state, "pending");
		lua_pushvalue(L, set);
		lua_setfield(L, state, "set");
		lua_pushboolean(L, true);
		lua_setfield(L, state, "ready");
		lua_pop(L, 4);
		return answer(L, true);
	}
	if (std::string(mode) == "clear") {
		luaL_checktype(L, 4, LUA_TSTRING);
		const std::string key(lua_tostring(L, 4));
		if (storage_write(L, storage, key.c_str(), "")) {
			lua_getfield(L, state, "set");
			lua_pushnil(L);
			lua_setfield(L, -2, key.c_str());
			lua_pop(L, 1);
			lua_getfield(L, state, "pending");
			const int pending = lua_gettop(L);
			const int count = lua_objlen(L, pending);
			lua_newtable(L);
			const int compact = lua_gettop(L);
			int output = 0;
			for (int i = 1; i <= count; ++i) {
				lua_rawgeti(L, pending, i);
				const bool same =
						lua_type(L, -1) == LUA_TSTRING && key == lua_tostring(L, -1);
				if (!same)
					lua_rawseti(L, compact, ++output);
				else
					lua_pop(L, 1);
			}
			lua_pushvalue(L, compact);
			lua_setfield(L, state, "pending");
			lua_pop(L, 2);
			lua_pushboolean(L, true);
			lua_setfield(L, state, "dirty");
			persist_delete_queue(L, storage, state);
			return answer(L, true);
		}
		lua_getfield(L, state, "set");
		lua_getfield(L, -1, key.c_str());
		const bool exists = lua_toboolean(L, -1);
		lua_pop(L, 2);
		if (exists)
			return answer(L, false);
		lua_getfield(L, state, "pending");
		const int pending = lua_gettop(L);
		const lua_Integer limit = luaL_checkinteger(L, 5);
		if (lua_objlen(L, pending) >= limit)
			return answer(L, false);
		const int next = lua_objlen(L, pending) + 1;
		lua_pushstring(L, key.c_str());
		lua_rawseti(L, pending, next);
		lua_getfield(L, state, "set");
		lua_pushstring(L, key.c_str());
		lua_pushboolean(L, true);
		lua_settable(L, -3);
		lua_pop(L, 2);
		lua_pushboolean(L, true);
		lua_setfield(L, state, "dirty");
		persist_delete_queue(L, storage, state);
		return answer(L, false);
	}
	if (std::string(mode) == "retry") {
		luaL_checktype(L, 4, LUA_TNUMBER);
		const lua_Integer limit = std::max<lua_Integer>(0, luaL_checkinteger(L, 4));
		lua_getfield(L, state, "pending");
		const int pending = lua_gettop(L);
		int attempted = 0;
		int i = 1;
		while (attempted < limit && i <= lua_objlen(L, pending)) {
			lua_rawgeti(L, pending, i);
			const std::string key(lua_tostring(L, -1));
			lua_pop(L, 1);
			++attempted;
			if (storage_write(L, storage, key.c_str(), "")) {
				lua_getfield(L, state, "set");
				lua_pushnil(L);
				lua_setfield(L, -2, key.c_str());
				lua_pop(L, 1);
				const int count = lua_objlen(L, pending);
				for (int j = i; j < count; ++j) {
					lua_rawgeti(L, pending, j + 1);
					lua_rawseti(L, pending, j);
				}
				lua_pushnil(L);
				lua_rawseti(L, pending, count);
				lua_pushboolean(L, true);
				lua_setfield(L, state, "dirty");
			} else {
				++i;
			}
		}
		persist_delete_queue(L, storage, state);
		return answer(L, true);
	}
	return answer(L, false);
}
