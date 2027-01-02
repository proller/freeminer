// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_markers_common.h"

int ModApiFmMob::l_native_mob_spawn_marker_index(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	FmMobSpawnMarkerIndex index;
	index.keys.reserve(4096);
	lua_pushnil(L);
	while (lua_next(L, 1) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1) ||
				index.keys.size() >= 4096) {
			lua_settop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		size_t length = 0;
		const char *key = lua_tolstring(L, -2, &length);
		index.keys.emplace(key, length);
		lua_pop(L, 1);
	}
	void *storage = lua_newuserdata(L, sizeof(FmMobSpawnMarkerIndex));
	new (storage) FmMobSpawnMarkerIndex(std::move(index));
	if (luaL_newmetatable(L, FM_MOB_SPAWN_MARKER_INDEX_METATABLE)) {
		lua_pushcfunction(L, gcFmMobSpawnMarkerIndex);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_marker_index_reserve(lua_State *L)
{
	auto *index = testFmMobSpawnMarkerIndex(L, 1);
	if (!index) {
		lua_pushboolean(L, false);
		return 1;
	}
	size_t length = 0;
	const char *key = luaL_checklstring(L, 2, &length);
	const lua_Integer limit = luaL_optinteger(L, 3, 4096);
	const std::string key_string(key, length);
	const bool reserved = limit > 0 &&
						  index->keys.size() < static_cast<std::size_t>(limit) &&
						  index->keys.emplace(key_string).second;
	lua_pushboolean(L, reserved);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_marker_index_sync(lua_State *L)
{
	auto *index = testFmMobSpawnMarkerIndex(L, 1);
	if (!index) {
		lua_pushnil(L);
		return 1;
	}
	size_t length = 0;
	const char *key = luaL_checklstring(L, 2, &length);
	if (lua_toboolean(L, 3))
		index->keys.emplace(key, length);
	else
		index->keys.erase(std::string(key, length));
	lua_pushinteger(L, static_cast<lua_Integer>(index->keys.size()));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_marker_serialize(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int base = lua_gettop(L);
	std::vector<std::string> rows;
	std::string raw;
	auto fail = [&]() {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	};
	lua_pushnil(L);
	while (lua_next(L, 1) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1))
			return fail();
		const int marker = lua_gettop(L);
		std::string row;
		if (!appendLuaStringValue(L, -2, row))
			return fail();
		row += "\t";
		lua_getfield(L, marker, "state");
		const bool state_valid =
				lua_type(L, -1) == LUA_TSTRING && appendLuaStringValue(L, -1, row);
		lua_pop(L, 1);
		if (!state_valid)
			return fail();
		row += "\t";
		if (!appendOptionalMarkerNumber(L, marker, "created", row))
			return fail();
		row += "\t";
		if (!appendOptionalMarkerNumber(L, marker, "cooldown", row))
			return fail();
		row += "\t";
		if (!appendOptionalMarkerNumber(L, marker, "expires", row))
			return fail();
		lua_getfield(L, marker, "death_confirmed");
		row += lua_toboolean(L, -1) ? "\t1\t" : "\t0\t";
		lua_pop(L, 1);
		lua_getfield(L, marker, "landmark");
		row += lua_toboolean(L, -1) ? "1\t" : "0\t";
		lua_pop(L, 1);
		lua_getfield(L, marker, "positions");
		if (!lua_isnil(L, -1) && !lua_istable(L, -1))
			return fail();
		const int positions = lua_gettop(L);
		const size_t count = lua_istable(L, positions) ? lua_objlen(L, positions) : 0;
		for (size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, positions, i);
			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				break;
			}
			if (i > 1)
				row += ";";
			if (!lua_istable(L, -1) || !appendMarkerPosition(L, lua_gettop(L), row))
				return fail();
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		rows.push_back(std::move(row));
		lua_pop(L, 1);
	}
	std::sort(rows.begin(), rows.end());
	for (const std::string &row : rows) {
		if (!raw.empty())
			raw += "\n";
		raw += row;
		if (raw.size() > 1048576) {
			lua_settop(L, base);
			lua_pushnil(L);
			lua_pushliteral(L, "oversized");
			return 2;
		}
	}
	lua_pushlstring(L, raw.data(), raw.size());
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_marker_save_verified(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_isnoneornil(L, 1) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "storage_or_markers_unavailable");
		return 2;
	}
	lua_pushcfunction(L, l_native_mob_spawn_marker_serialize);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 2, 0) != 0) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "serialization_exception");
		return 2;
	}
	if (lua_type(L, -2) != LUA_TSTRING) {
		const bool oversized = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "oversized";
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushstring(L, oversized ? "oversized" : "serialization_failed");
		return 2;
	}
	const int raw_index = base + 1;
	std::size_t raw_size = 0;
	lua_tolstring(L, raw_index, &raw_size);
	if (raw_size > 1048576) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "oversized");
		return 2;
	}
	lua_getfield(L, 1, "set_string");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "storage_unverified");
		return 2;
	}
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "spawn_markers_v1");
	lua_pushvalue(L, raw_index);
	const bool write_call_ok = lua_pcall(L, 3, 1, 0) == 0;
	const bool write_accepted =
			write_call_ok && !(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
	lua_settop(L, raw_index);
	lua_getfield(L, 1, "get_string");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "storage_unverified");
		return 2;
	}
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "spawn_markers_v1");
	const bool read_call_ok = lua_pcall(L, 2, 1, 0) == 0;
	const bool stored_matches = read_call_ok && lua_type(L, -1) == LUA_TSTRING &&
								lua_rawequal(L, raw_index, -1);
	lua_settop(L, base);
	if (!write_accepted || !stored_matches) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "storage_unverified");
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_marker_prune_and_save(lua_State *L)
{
	const int base = lua_gettop(L);
	const int index_arg = base >= 4 && !lua_isnil(L, 4) ? 4 : 0;
	if (lua_isnoneornil(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			(index_arg && !testFmMobSpawnMarkerIndex(L, index_arg))) {
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid_arguments");
		return 5;
	}
	const double now = lua_tonumber(L, 3);
	if (!std::isfinite(now)) {
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid_time");
		return 5;
	}
	// Compute and apply the prune using the same native validation and journal
	// routines exposed to Lua, then persist as one rollback-safe transaction.
	lua_pushcfunction(L, l_native_mob_spawn_marker_prune_candidates);
	lua_pushvalue(L, 2);
	lua_pushnumber(L, now);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "candidate_scan_failed");
		return 5;
	}
	const int candidates = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_spawn_marker_prune);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, candidates);
	if (lua_pcall(L, 2, 2, 0) != 0 || !lua_istable(L, -2) || !lua_isnumber(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "candidate_prune_failed");
		return 5;
	}
	const int journal = base + 2;
	const int count_index = base + 3;
	const lua_Integer count = lua_tointeger(L, count_index);
	if (count < 0 || static_cast<std::size_t>(count) != lua_objlen(L, journal)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		return 4;
	}
	if (count == 0) {
		lua_pushvalue(L, candidates);
		lua_replace(L, base + 1);
		lua_settop(L, base + 1);
		lua_pushboolean(L, true);
		lua_insert(L, base + 1);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, true);
		lua_pushnil(L);
		return 5;
	}
	lua_pushcfunction(L, l_native_mob_spawn_marker_save_verified);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	const bool save_call_ok = lua_pcall(L, 2, 2, 0) == 0;
	const bool saved = save_call_ok && lua_toboolean(L, -2);
	if (!saved) {
		if (save_call_ok && lua_type(L, base + 5) == LUA_TSTRING)
			lua_pushvalue(L, base + 5);
		else
			lua_pushliteral(L, "storage_unverified");
		const int failure_reason_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_pushcfunction(L, l_native_mob_spawn_marker_rollback_many);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, journal);
		const bool rollback_call_ok = lua_pcall(L, 2, 1, 0) == 0;
		const bool rolled_back = rollback_call_ok && lua_toboolean(L, -1);
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushinteger(L, count);
		lua_pushboolean(L, rolled_back);
		lua_rawgeti(L, LUA_REGISTRYINDEX, failure_reason_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, failure_reason_ref);
		return 5;
	}
	removeMarkerIndexJournal(L, index_arg, journal);
	lua_pushvalue(L, candidates);
	lua_replace(L, base + 1);
	lua_settop(L, base + 1);
	lua_pushboolean(L, true);
	lua_insert(L, base + 1);
	lua_pushinteger(L, count);
	lua_pushboolean(L, true);
	lua_pushnil(L);
	return 5;
}

int ModApiFmMob::l_native_mob_spawn_marker_retire_and_save(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_isnoneornil(L, 1) || !lua_istable(L, 2) || !lua_isstring(L, 3) ||
			!lua_isstring(L, 4) || !lua_isnumber(L, 5) || !lua_isnumber(L, 6)) {
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid_arguments");
		return 4;
	}
	lua_pushcfunction(L, l_native_mob_spawn_marker_retire_guid);
	for (int i = 2; i <= 6; ++i)
		lua_pushvalue(L, i);
	if (lua_pcall(L, 5, 2, 0) != 0 || !lua_istable(L, -2) || !lua_isnumber(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "retirement_failed");
		return 4;
	}
	const int journal = base + 1;
	const lua_Integer count = lua_tointeger(L, base + 2);
	if (count <= 0) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, true);
		lua_pushnil(L);
		return 4;
	}
	if (static_cast<std::size_t>(count) != lua_objlen(L, journal)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid_retirement_journal");
		return 4;
	}
	lua_pushcfunction(L, l_native_mob_spawn_marker_save_verified);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	const bool save_call_ok = lua_pcall(L, 2, 2, 0) == 0;
	if (!save_call_ok || !lua_toboolean(L, base + 3)) {
		if (save_call_ok && lua_type(L, base + 4) == LUA_TSTRING)
			lua_pushvalue(L, base + 4);
		else
			lua_pushliteral(L, "storage_unverified");
		const int failure_reason_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_pushcfunction(L, l_native_mob_spawn_marker_retire_rollback);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, journal);
		const bool rollback_call_ok = lua_pcall(L, 2, 1, 0) == 0;
		const bool rolled_back = rollback_call_ok && lua_toboolean(L, -1);
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushinteger(L, count);
		lua_pushboolean(L, rolled_back);
		lua_rawgeti(L, LUA_REGISTRYINDEX, failure_reason_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, failure_reason_ref);
		return 4;
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	lua_pushinteger(L, count);
	lua_pushboolean(L, true);
	lua_pushnil(L);
	return 4;
}

int ModApiFmMob::l_native_mob_spawn_marker_begin_and_save(lua_State *L)
{
	auto *index = testFmMobSpawnMarkerIndex(L, 4);
	if (!index || !lua_isstring(L, 3) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid_arguments");
		return 3;
	}
	if (!lua_istable(L, 5)) {
		luaL_checknumber(L, 5);
		luaL_optnumber(L, 6, 0);
		luaL_optnumber(L, 7, 0);
		luaL_checkstring(L, 8);
	}
	size_t length = 0;
	const char *key = lua_tolstring(L, 3, &length);
	if (index->keys.size() >= 4096 || !index->keys.emplace(key, length).second) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, true);
		lua_pushnil(L);
		return 3;
	}
	lua_pushcfunction(L, l_native_mob_spawn_marker_mutate_and_save);
	for (int i = 1; i <= 3; ++i)
		lua_pushvalue(L, i);
	lua_pushliteral(L, "begin");
	if (lua_istable(L, 5)) {
		lua_pushvalue(L, 5);
	} else {
		const double created = luaL_checknumber(L, 5);
		const double cooldown = luaL_optnumber(L, 6, 0);
		const double landmark_size = luaL_optnumber(L, 7, 0);
		const char *species = luaL_checkstring(L, 8);
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, created);
		lua_setfield(L, -2, "created");
		lua_pushnumber(L, std::max(0.0, cooldown));
		lua_setfield(L, -2, "cooldown");
		lua_pushboolean(L, landmark_size > 0 || std::string_view(species) ==
														"freeminer:stone_guardian");
		lua_setfield(L, -2, "landmark");
	}
	lua_pushvalue(L, 4);
	if (lua_pcall(L, 6, 3, 0) != 0) {
		syncMarkerIndexFromTable(L, 4, 2, 3);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "mutation_failed");
	}
	return 3;
}

int ModApiFmMob::l_native_mob_spawn_marker_mutate_and_save(lua_State *L)
{
	const int base = lua_gettop(L);
	const int index_arg = base >= 6 && !lua_isnil(L, 6) ? 6 : 0;
	const int save_callback_arg = base >= 7 && !lua_isnil(L, 7) ? 7 : 0;
	if (lua_isnoneornil(L, 1) || !lua_istable(L, 2) || !lua_isstring(L, 3) ||
			!lua_isstring(L, 4) || !lua_istable(L, 5) ||
			(index_arg && !testFmMobSpawnMarkerIndex(L, index_arg)) ||
			(save_callback_arg && !lua_isfunction(L, save_callback_arg))) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid_arguments");
		return 3;
	}
	lua_pushcfunction(L, l_native_mob_spawn_marker_mutate);
	for (int i = 2; i <= 5; ++i)
		lua_pushvalue(L, i);
	if (lua_pcall(L, 4, 2, 0) != 0) {
		syncMarkerIndexFromTable(L, index_arg, 2, 3);
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "mutation_failed");
		return 3;
	}
	if (!lua_toboolean(L, base + 1)) {
		syncMarkerIndexFromTable(L, index_arg, 2, 3);
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushboolean(L, true);
		lua_pushnil(L);
		return 3;
	}
	if (lua_isnil(L, base + 2)) {
		syncMarkerIndexFromTable(L, index_arg, 2, 3);
		lua_settop(L, base);
		lua_pushboolean(L, true);
		lua_pushboolean(L, true);
		lua_pushnil(L);
		return 3;
	}
	if (!lua_istable(L, base + 2)) {
		syncMarkerIndexFromTable(L, index_arg, 2, 3);
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid_journal");
		return 3;
	}
	const int journal = base + 2;
	lua_getfield(L, journal, "exists");
	const bool exists_valid = lua_isboolean(L, -1);
	const bool existed = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, journal, "marker");
	const bool marker_valid = lua_istable(L, -1);
	lua_pop(L, 1);
	if (!exists_valid || (existed && !marker_valid)) {
		syncMarkerIndexFromTable(L, index_arg, 2, 3);
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid_journal");
		return 3;
	}
	bool save_call_ok = false;
	bool saved = false;
	if (save_callback_arg) {
		lua_pushvalue(L, save_callback_arg);
		save_call_ok = lua_pcall(L, 0, 2, 0) == 0;
		saved = save_call_ok && lua_toboolean(L, base + 3);
	} else {
		lua_pushcfunction(L, l_native_mob_spawn_marker_save_verified);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		save_call_ok = lua_pcall(L, 2, 2, 0) == 0;
		saved = save_call_ok && lua_toboolean(L, base + 3);
	}
	if (!save_call_ok || !saved) {
		if (save_callback_arg && save_call_ok && lua_type(L, base + 4) == LUA_TSTRING)
			lua_pushvalue(L, base + 4);
		else if (!save_callback_arg && save_call_ok &&
				 lua_type(L, base + 4) == LUA_TSTRING)
			lua_pushvalue(L, base + 4);
		else
			lua_pushliteral(L, "storage_unverified");
		const int failure_reason_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_pushcfunction(L, l_native_mob_spawn_marker_rollback);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, journal);
		if (!index_arg)
			lua_pushnil(L);
		else
			lua_pushvalue(L, index_arg);
		const bool rollback_call_ok = lua_pcall(L, 4, 1, 0) == 0;
		const bool rolled_back = rollback_call_ok && lua_toboolean(L, -1);
		syncMarkerIndexFromTable(L, index_arg, 2, 3);
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushboolean(L, rolled_back);
		lua_rawgeti(L, LUA_REGISTRYINDEX, failure_reason_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, failure_reason_ref);
		return 3;
	}
	syncMarkerIndexFromTable(L, index_arg, 2, 3);
	lua_settop(L, base);
	lua_pushboolean(L, true);
	lua_pushboolean(L, true);
	lua_pushnil(L);
	return 3;
}
