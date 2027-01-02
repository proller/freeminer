// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_storage_common.h"

int ModApiFmMob::l_native_mob_spawn_storage_context(lua_State *L)
{
	if (lua_isnoneornil(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	const double position_limit = luaL_checknumber(L, 2);
	const double mapblock_limit = luaL_checknumber(L, 3);
	if (!std::isfinite(position_limit) || !std::isfinite(mapblock_limit) ||
			position_limit <= 0.0 || mapblock_limit <= 0.0) {
		lua_pushnil(L);
		return 1;
	}
	void *storage = lua_newuserdata(L, sizeof(FmMobSpawnStorageContext));
	auto *context = new (storage) FmMobSpawnStorageContext();
	context->L = L;
	context->position_limit = position_limit;
	context->mapblock_limit = mapblock_limit;
	lua_pushvalue(L, 1);
	context->storage_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	context->markers_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	if (luaL_newmetatable(L, FM_MOB_SPAWN_STORAGE_METATABLE)) {
		lua_pushcfunction(L, [](lua_State *state) -> int {
			auto *gc = static_cast<FmMobSpawnStorageContext *>(lua_touserdata(state, 1));
			if (gc) {
				unref(state, gc->storage_ref);
				unref(state, gc->markers_ref);
				unref(state, gc->index_ref);
				unref(state, gc->cooldown_ref);
				gc->~FmMobSpawnStorageContext();
			}
			return 0;
		});
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_valid_gametime(lua_State *L)
{
	const double now = luaL_checknumber(L, 1);
	lua_pushboolean(L, validGametime(now));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_key(lua_State *L)
{
	std::string key;
	if (!spawnKey(L, 1, 2, 0, key)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, key.data(), key.size());
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_ensure_cooldowns(lua_State *L)
{
	auto *context = testContext(L, 1);
	const double now = luaL_checknumber(L, 2);
	lua_pushboolean(L, context && ensureCooldowns(L, *context, now));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_ensure_markers(lua_State *L)
{
	auto *context = testContext(L, 1);
	const double now = luaL_checknumber(L, 2);
	lua_pushboolean(L, context && ensureMarkers(L, *context, now));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_markers_loaded(lua_State *L)
{
	auto *context = testContext(L, 1);
	lua_pushboolean(L, context && context->markers_loaded);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_get_markers(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (!context) {
		lua_pushnil(L);
		return 1;
	}
	pushRef(L, context->markers_ref);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_get_cooldown_context(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (!context) {
		lua_pushnil(L);
		return 1;
	}
	pushRef(L, context->cooldown_ref);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_marker_scan_state(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (!context) {
		lua_pushnil(L);
		lua_pushnumber(L, FM_MOB_SPAWN_MARKER_RETRY_SECONDS);
		lua_pushnil(L);
		lua_pushnil(L);
		return 4;
	}
	pushRef(L, context->markers_ref);
	lua_pushnumber(L, FM_MOB_SPAWN_MARKER_RETRY_SECONDS);
	pushRef(L, context->index_ref);
	pushSaveClosure(L, 1);
	return 4;
}

int ModApiFmMob::l_native_mob_spawn_storage_prune_markers(lua_State *L)
{
	auto *context = testContext(L, 1);
	const double now = luaL_checknumber(L, 2);
	if (context)
		pruneMarkers(L, *context, now);
	return 0;
}

int ModApiFmMob::l_native_mob_spawn_storage_prune_cooldowns(lua_State *L)
{
	auto *context = testContext(L, 1);
	const double now = luaL_checknumber(L, 2);
	bool removed = false;
	if (context)
		pruneCooldowns(L, *context, now, removed);
	lua_pushboolean(L, removed);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_resolve_marker(lua_State *L)
{
	auto *context = testContext(L, 1);
	std::string key;
	if (!context || !spawnKey(L, 2, 3, 0, key) || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushboolean(L, true);
		return 1;
	}
	std::size_t species_length = 0;
	const char *species = lua_tolstring(L, 2, &species_length);
	const double now = luaL_checknumber(L, 4);
	lua_pushboolean(L,
			resolveMarker(L, *context, key, std::string(species, species_length), now));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_retire_guid(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (!context || lua_type(L, 2) != LUA_TSTRING || lua_type(L, 3) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t species_length = 0, guid_length = 0;
	const char *species = lua_tolstring(L, 2, &species_length);
	const char *guid = lua_tolstring(L, 3, &guid_length);
	const double now = luaL_checknumber(L, 4);
	if (!ensureMarkers(L, *context, now)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, retireGuid(L, *context, std::string(species, species_length),
							   std::string(guid, guid_length), now));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_begin_marker(lua_State *L)
{
	auto *context = testContext(L, 1);
	const bool with_transaction = lua_toboolean(L, 8);
	const double cooldown = lua_isnoneornil(L, 4) ? 0.0 : luaL_checknumber(L, 4);
	const double now = luaL_checknumber(L, 5);
	const double landmark = lua_isnoneornil(L, 6) ? 0.0 : luaL_checknumber(L, 6);
	std::string key;
	if (!context || lua_type(L, 2) != LUA_TSTRING || !spawnKey(L, 2, 3, 7, key)) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t species_length = 0;
	const char *species = lua_tolstring(L, 2, &species_length);
	const bool begun = beginMarker(L, *context, key, now, cooldown, landmark,
			std::string(species, species_length));
	lua_pushboolean(L, begun);
	if (begun && with_transaction) {
		pushTransaction(L, *context, key, 1);
		return 2;
	}
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_record_position(lua_State *L)
{
	auto *context = testContext(L, 1);
	std::string key;
	if (!context || !spawnKey(L, 2, 3, 5, key) || !lua_istable(L, 4)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, tryMarkerMutation(L, *context, key, "position", 4));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_record_guid(lua_State *L)
{
	auto *context = testContext(L, 1);
	std::string key;
	if (!context || !spawnKey(L, 2, 3, 6, key) || !lua_istable(L, 4) ||
			lua_type(L, 5) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_createtable(L, 0, 4);
	const int arguments = lua_gettop(L);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, 4, axis);
		lua_setfield(L, arguments, axis);
	}
	lua_pushvalue(L, 5);
	lua_setfield(L, arguments, "guid");
	const bool committed = tryMarkerMutation(L, *context, key, "guid", arguments);
	lua_settop(L, base);
	lua_pushboolean(L, committed);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_forget_position(lua_State *L)
{
	auto *context = testContext(L, 1);
	std::string key;
	if (!context || !spawnKey(L, 2, 3, 5, key) || !lua_istable(L, 4)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, tryMarkerMutation(L, *context, key, "forget", 4));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_finish_marker(lua_State *L)
{
	auto *context = testContext(L, 1);
	const double cooldown = lua_isnoneornil(L, 4) ? 0.0 : luaL_checknumber(L, 4);
	const double now = luaL_checknumber(L, 5);
	std::string key;
	if (!context || !spawnKey(L, 2, 3, 6, key)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_createtable(L, 0, 3);
	const int arguments = lua_gettop(L);
	lua_pushnumber(L, now);
	lua_setfield(L, arguments, "now");
	lua_pushnumber(L, cooldown);
	lua_setfield(L, arguments, "cooldown");
	lua_pushnumber(L, FM_MOB_SPAWN_MARKER_RETRY_SECONDS);
	lua_setfield(L, arguments, "retry");
	const bool committed = tryMarkerMutation(L, *context, key, "finish", arguments);
	lua_settop(L, base);
	lua_pushboolean(L, committed);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_remove_marker(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (!context || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	std::size_t length = 0;
	const char *text = lua_tolstring(L, 2, &length);
	const std::string key(text, length);
	lua_newtable(L);
	const bool committed = tryMarkerMutation(L, *context, key, "remove", lua_gettop(L));
	lua_settop(L, base);
	lua_pushboolean(L, committed);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_store_cooldown(lua_State *L)
{
	auto *context = testContext(L, 1);
	const double seconds = luaL_checknumber(L, 4);
	const double now = luaL_checknumber(L, 5);
	if (!context || seconds <= 0.0 || !validGametime(now) ||
			context->cooldown_ref == LUA_NOREF)
		return 0;
	std::string key;
	if (!spawnKey(L, 2, 3, 6, key))
		return 0;
	const int base = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_spawn_cooldown_store);
	{
		pushRef(L, context->cooldown_ref);
		lua_pushlstring(L, key.data(), key.size());
		lua_pushnumber(L, now + seconds);
		lua_pushnumber(L, now);
		lua_pushinteger(L, FM_MOB_SPAWN_COOLDOWN_CAPACITY);
		if (lua_pcall(L, 5, 2, 0) != 0 || !lua_isnumber(L, -2))
			lua_settop(L, base);
	}
	lua_settop(L, base);
	return 0;
}

int ModApiFmMob::l_native_mob_spawn_storage_remove_cooldown(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (!context || context->cooldown_ref == LUA_NOREF || lua_type(L, 2) != LUA_TSTRING)
		return 0;
	const int base = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_spawn_cooldown_remove);
	{
		pushRef(L, context->cooldown_ref);
		lua_pushvalue(L, 2);
		if (lua_pcall(L, 2, 2, 0) != 0)
			lua_settop(L, base);
	}
	lua_settop(L, base);
	return 0;
}
