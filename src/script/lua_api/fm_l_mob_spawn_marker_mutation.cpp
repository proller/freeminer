// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_markers_common.h"

int ModApiFmMob::l_native_mob_spawn_marker_mutate(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	size_t key_length = 0, operation_length = 0;
	const char *key_text = luaL_checklstring(L, 2, &key_length);
	const char *operation_text = luaL_checklstring(L, 3, &operation_length);
	luaL_checktype(L, 4, LUA_TTABLE);
	const std::string_view operation(operation_text, operation_length);
	const int base = lua_gettop(L);
	(void)key_text;
	(void)key_length;
	auto result = [&](bool success, bool changed, bool existed, int marker) {
		lua_settop(L, base);
		lua_pushboolean(L, success);
		if (changed)
			pushMarkerJournal(L, existed, marker);
		else
			lua_pushnil(L);
		return 2;
	};

	lua_pushvalue(L, 2);
	lua_rawget(L, 1);
	const bool existed = !lua_isnil(L, -1);
	if (operation == "begin") {
		if (existed)
			return result(false, false, false, 0);
		lua_getfield(L, 4, "created");
		const double created = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : NAN;
		lua_pop(L, 1);
		lua_getfield(L, 4, "cooldown");
		const double cooldown =
				lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : NAN;
		lua_pop(L, 1);
		if (!std::isfinite(created) || !std::isfinite(cooldown) || cooldown < 0)
			return result(false, false, false, 0);
		pushMarkerJournal(L, false, 0);
		const int journal = lua_gettop(L);
		lua_createtable(L, 0, 5);
		const int marker = lua_gettop(L);
		lua_pushliteral(L, "pending");
		lua_setfield(L, marker, "state");
		lua_pushnumber(L, created);
		lua_setfield(L, marker, "created");
		lua_pushnumber(L, cooldown);
		lua_setfield(L, marker, "cooldown");
		lua_getfield(L, 4, "landmark");
		lua_setfield(L, marker, "landmark");
		lua_newtable(L);
		lua_setfield(L, marker, "positions");
		lua_pushvalue(L, 2);
		lua_pushvalue(L, marker);
		lua_rawset(L, 1);
		lua_pushvalue(L, journal);
		lua_replace(L, base + 1);
		lua_settop(L, base + 1);
		lua_pushboolean(L, true);
		lua_insert(L, base + 1);
		return 2;
	}
	if (!lua_istable(L, -1))
		return result(false, false, false, 0);
	const int marker = lua_gettop(L);
	if (operation == "remove") {
		pushMarkerJournal(L, true, marker);
		const int journal = lua_gettop(L);
		lua_pushvalue(L, 2);
		lua_pushnil(L);
		lua_rawset(L, 1);
		lua_pushvalue(L, journal);
		lua_replace(L, base + 1);
		lua_settop(L, base + 1);
		lua_pushboolean(L, true);
		lua_insert(L, base + 1);
		return 2;
	}
	lua_getfield(L, marker, "state");
	const bool pending = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "pending";
	lua_pop(L, 1);
	if (operation != "finish" && !pending)
		return result(false, false, true, marker);
	if (operation == "finish") {
		lua_getfield(L, 4, "now");
		const double now = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : NAN;
		lua_pop(L, 1);
		lua_getfield(L, 4, "cooldown");
		const double cooldown =
				lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_getfield(L, 4, "retry");
		const double retry = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : NAN;
		lua_pop(L, 1);
		if (!std::isfinite(now) || !std::isfinite(cooldown) || !std::isfinite(retry) ||
				retry < 0)
			return result(false, false, true, marker);
		pushMarkerJournal(L, true, marker);
		const int journal = lua_gettop(L);
		lua_pushliteral(L, "active");
		lua_setfield(L, marker, "state");
		lua_pushnumber(L, now + std::max(cooldown, retry));
		lua_setfield(L, marker, "expires");
		lua_pushvalue(L, journal);
		lua_replace(L, base + 1);
		lua_settop(L, base + 1);
		lua_pushboolean(L, true);
		lua_insert(L, base + 1);
		return 2;
	}
	if (operation != "position" && operation != "guid" && operation != "forget")
		return result(false, false, true, marker);
	lua_getfield(L, marker, "positions");
	if (!lua_istable(L, -1))
		return result(false, false, true, marker);
	const int positions = lua_gettop(L);
	std::int64_t x = 0, y = 0, z = 0;
	if (!markerCoordinate(L, 4, "x", x) || !markerCoordinate(L, 4, "y", y) ||
			!markerCoordinate(L, 4, "z", z))
		return result(false, false, true, marker);
	const std::size_t count = lua_objlen(L, positions);
	std::size_t found = 0;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, positions, static_cast<int>(i));
		const bool match = lua_istable(L, -1) && markerPositionMatches(L, -1, x, y, z);
		lua_pop(L, 1);
		if (match) {
			found = i;
			break;
		}
	}
	if (operation == "position" && found)
		return result(true, false, true, marker);
	if (operation == "guid" && !found)
		return result(false, false, true, marker);
	if (operation == "forget" && !found)
		return result(true, false, true, marker);
	if (operation == "position" && count >= 16)
		return result(false, false, true, marker);
	std::string guid;
	if (operation == "guid") {
		lua_getfield(L, 4, "guid");
		size_t guid_length = 0;
		const char *guid_text = luaL_checklstring(L, -1, &guid_length);
		guid.assign(guid_text, guid_length);
		lua_pop(L, 1);
		if (!validMarkerGuid(guid))
			return result(false, false, true, marker);
	}
	pushMarkerJournal(L, true, marker);
	const int journal = lua_gettop(L);
	if (operation == "position") {
		pushMarkerPosition(L, x, y, z, {});
		lua_rawseti(L, positions, static_cast<int>(count + 1));
	} else if (operation == "guid") {
		lua_rawgeti(L, positions, static_cast<int>(found));
		lua_pushlstring(L, guid.data(), guid.size());
		lua_setfield(L, -2, "guid");
		lua_pop(L, 1);
	} else {
		for (std::size_t i = found; i < count; ++i) {
			lua_rawgeti(L, positions, static_cast<int>(i + 1));
			lua_rawseti(L, positions, static_cast<int>(i));
		}
		lua_pushnil(L);
		lua_rawseti(L, positions, static_cast<int>(count));
	}
	lua_pushvalue(L, journal);
	lua_replace(L, base + 1);
	lua_settop(L, base + 1);
	lua_pushboolean(L, true);
	lua_insert(L, base + 1);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_marker_rollback(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int index_arg = lua_gettop(L) >= 4 && !lua_isnil(L, 4) ? 4 : 0;
	if (index_arg && !testFmMobSpawnMarkerIndex(L, index_arg)) {
		lua_pushboolean(L, false);
		return 1;
	}
	size_t key_length = 0;
	const char *key = luaL_checklstring(L, 2, &key_length);
	luaL_checktype(L, 3, LUA_TTABLE);
	lua_getfield(L, 3, "exists");
	const bool existed = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (existed) {
		lua_getfield(L, 3, "marker");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushlstring(L, key, key_length);
		lua_pushvalue(L, -2);
		lua_rawset(L, 1);
		lua_pop(L, 1);
	} else {
		lua_pushlstring(L, key, key_length);
		lua_pushnil(L);
		lua_rawset(L, 1);
	}
	syncMarkerIndexFromTable(L, index_arg, 1, 2);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_marker_resolve(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	std::size_t key_length = 0, species_length = 0;
	const char *key_text = luaL_checklstring(L, 2, &key_length);
	const char *species_text = luaL_checklstring(L, 3, &species_length);
	const double now = luaL_checknumber(L, 4);
	const double retry = luaL_checknumber(L, 5);
	const int base = lua_gettop(L);
	const int index_arg = base >= 6 && !lua_isnil(L, 6) ? 6 : 0;
	if (index_arg && !testFmMobSpawnMarkerIndex(L, index_arg)) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushliteral(L, "invalid marker index");
		return 4;
	}
	auto unavailable = [&](const char *reason) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushstring(L, reason);
		return 4;
	};
	if (!std::isfinite(now) || !std::isfinite(retry) || retry < 0 ||
			species_length == 0 || species_length > 128 || key_length <= species_length ||
			std::string_view(key_text, species_length) !=
					std::string_view(species_text, species_length) ||
			key_text[species_length] != '@')
		return unavailable("invalid marker query");

	lua_pushvalue(L, 2);
	lua_rawget(L, 1);
	if (!lua_istable(L, -1)) {
		syncMarkerIndexFromTable(L, index_arg, 1, 2);
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushboolean(L, false);
		return 3;
	}
	const int marker = lua_gettop(L);
	lua_getfield(L, marker, "state");
	const std::string state = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	lua_getfield(L, marker, "expires");
	const double expires = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, marker, "created");
	const double created = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, marker, "cooldown");
	const double cooldown = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, marker, "landmark");
	const bool landmark = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, marker, "death_confirmed");
	const bool death_confirmed = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, marker, "positions");
	const bool has_positions_table = lua_istable(L, -1);
	const int positions = lua_gettop(L);
	const std::size_t position_count = has_positions_table ? lua_objlen(L, positions) : 0;
	if ((!lua_isnil(L, positions) && !has_positions_table) || position_count > 16)
		return unavailable("invalid marker positions");

	auto pushUnchanged = [&](bool blocked, bool present, const char *reason = nullptr) {
		syncMarkerIndexFromTable(L, index_arg, 1, 2);
		lua_settop(L, base);
		if (reason)
			lua_pushnil(L);
		else
			lua_pushboolean(L, blocked);
		lua_pushnil(L);
		if (reason)
			lua_pushnil(L);
		else
			lua_pushboolean(L, present);
		if (reason)
			lua_pushstring(L, reason);
		return reason ? 4 : 3;
	};
	if (state == "active" && expires > now)
		return pushUnchanged(true, true);

	bool query_identity = false;
	bool preserve_absent_landmark = false;
	if (state == "active" && !death_confirmed) {
		query_identity = true;
		preserve_absent_landmark = landmark && position_count > 0;
	} else if (state == "pending") {
		query_identity = true;
	}
	int identity = 0; // 0 missing, 1 found, -1 unavailable or crowded.
	if (query_identity) {
		auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
		if (!env)
			return pushUnchanged(true, true, "spawn marker identity query unavailable");
		for (std::size_t i = 1; i <= position_count; ++i) {
			lua_rawgeti(L, positions, static_cast<int>(i));
			if (!lua_istable(L, -1))
				return unavailable("invalid marker home position");
			const v3pos_t home = check_v3pos(L, -1);
			std::string guid;
			lua_getfield(L, -1, "guid");
			if (lua_type(L, -1) == LUA_TSTRING) {
				std::size_t guid_length = 0;
				const char *guid_text = lua_tolstring(L, -1, &guid_length);
				if (guid_text && guid_length <= 128)
					guid.assign(guid_text, guid_length);
			}
			lua_pop(L, 1);
			lua_pop(L, 1);
			if (!guid.empty()) {
				const auto [match_count, match_id] =
						env->getMobEnvironment().getMobPopulationIndex().activeGuidMatch(
								guid);
				if (match_count == 1) {
					auto *mob = dynamic_cast<FmMobSAO *>(env->getActiveObject(match_id));
					if (mob && !mob->isGone() && mob->getGUID() == guid &&
							mob->getName() == species_text) {
						identity = 1;
						break;
					}
				}
			}
			const v3opos_t center(home.X * BS, home.Y * BS, home.Z * BS);
			std::vector<ServerActiveObjectPtr> objects;
			env->getMobEnvironment().getObjectsInsideRadiusOpos(
					objects, center, 64.0f * BS, [](const ServerActiveObjectPtr &object) {
						return !object->isGone();
					});
			if (objects.size() > 64)
				return pushUnchanged(true, true, "object query exceeded scan limit");
			for (const ServerActiveObjectPtr &object : objects) {
				auto *mob = dynamic_cast<FmMobSAO *>(object.get());
				if (!mob || mob->isGone() || mob->getName() != species_text)
					continue;
				const v3pos_t saved_home = mob->getHomePosition();
				if (static_cast<pos_t>(std::floor(saved_home.X + 0.5)) == home.X &&
						static_cast<pos_t>(std::floor(saved_home.Y + 0.5)) == home.Y &&
						static_cast<pos_t>(std::floor(saved_home.Z + 0.5)) == home.Z) {
					identity = 1;
					break;
				}
			}
			if (identity == 1)
				break;
		}
	}
	if (identity < 0)
		return pushUnchanged(true, true, "spawn marker identity query unavailable");

	bool blocked = true;
	bool present = true;
	bool changed = false;
	if (state == "active") {
		if (!death_confirmed && preserve_absent_landmark && identity == 1) {
			const double next_expiry = now + std::max(cooldown, retry);
			pushMarkerJournal(L, true, marker);
			lua_pushnumber(L, next_expiry);
			lua_setfield(L, marker, "expires");
			changed = true;
		} else if (preserve_absent_landmark) {
			blocked = true;
		} else if (!death_confirmed && identity == 1) {
			blocked = true;
		} else {
			blocked = false;
			present = false;
			pushMarkerJournal(L, true, marker);
			lua_pushvalue(L, 2);
			lua_pushnil(L);
			lua_rawset(L, 1);
			changed = true;
		}
	} else if (state == "pending") {
		if (identity == 1) {
			pushMarkerJournal(L, true, marker);
			lua_pushliteral(L, "active");
			lua_setfield(L, marker, "state");
			lua_pushnumber(L, now + std::max(cooldown, retry));
			lua_setfield(L, marker, "expires");
			changed = true;
		} else if (identity < 0 || position_count > 0 || now - created < retry) {
			blocked = true;
		} else {
			blocked = false;
			present = false;
			pushMarkerJournal(L, true, marker);
			lua_pushvalue(L, 2);
			lua_pushnil(L);
			lua_rawset(L, 1);
			changed = true;
		}
	} else {
		blocked = false;
		present = false;
		pushMarkerJournal(L, true, marker);
		lua_pushvalue(L, 2);
		lua_pushnil(L);
		lua_rawset(L, 1);
		changed = true;
	}

	if (!changed)
		return pushUnchanged(blocked, present);
	const int journal = lua_gettop(L);
	syncMarkerIndexFromTable(L, index_arg, 1, 2);
	lua_pushvalue(L, journal);
	lua_replace(L, base + 1);
	lua_settop(L, base + 1);
	lua_pushboolean(L, present);
	lua_pushboolean(L, blocked);
	lua_insert(L, base + 1);
	return 3;
}

int ModApiFmMob::l_native_mob_spawn_marker_resolve_and_save(lua_State *L)
{
	const int base = lua_gettop(L);
	if (!lua_istable(L, 1) || !lua_isstring(L, 2) || !lua_isstring(L, 3) ||
			!lua_isnumber(L, 4) || !lua_isnumber(L, 5) ||
			(!lua_isnoneornil(L, 6) && !testFmMobSpawnMarkerIndex(L, 6)) ||
			!lua_isfunction(L, 7)) {
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_pushcfunction(L, l_native_mob_spawn_marker_resolve);
	for (int i = 1; i <= 6; ++i)
		lua_pushvalue(L, i);
	if (lua_pcall(L, 6, 4, 0) != 0 || !lua_isboolean(L, base + 1)) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		return 2;
	}
	const int resolved = base + 1;
	if (lua_isnil(L, resolved + 1)) {
		const bool blocked = lua_toboolean(L, resolved);
		lua_settop(L, base);
		lua_pushboolean(L, blocked);
		lua_pushboolean(L, true);
		return 2;
	}
	if (!lua_istable(L, resolved + 1)) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		return 2;
	}
	const int journal = resolved + 1;
	lua_pushvalue(L, 7);
	const bool save_call_ok = lua_pcall(L, 0, 1, 0) == 0;
	const bool saved = save_call_ok && lua_toboolean(L, -1);
	if (saved) {
		const bool blocked = lua_toboolean(L, resolved);
		lua_settop(L, base);
		lua_pushboolean(L, blocked);
		lua_pushboolean(L, true);
		return 2;
	}
	lua_pushcfunction(L, l_native_mob_spawn_marker_rollback);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, journal);
	lua_pushvalue(L, 6);
	const bool rollback_call_ok = lua_pcall(L, 4, 1, 0) == 0;
	const bool rolled_back = rollback_call_ok && lua_toboolean(L, -1);
	lua_settop(L, base);
	lua_pushboolean(L, true);
	lua_pushboolean(L, rolled_back);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_marker_retire_guid(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	std::size_t species_length = 0;
	const char *species_text = luaL_checklstring(L, 2, &species_length);
	std::size_t guid_length = 0;
	const char *guid_text = luaL_checklstring(L, 3, &guid_length);
	const double now = luaL_checknumber(L, 4);
	const double retry_seconds = luaL_checknumber(L, 5);
	const std::string_view species(species_text, species_length);
	const std::string_view guid(guid_text, guid_length);
	if (species.empty() || species.size() > 128 || !validMarkerGuid(guid) ||
			!std::isfinite(now) || !std::isfinite(retry_seconds) || retry_seconds < 0) {
		lua_pushnil(L);
		return 1;
	}
	const std::string prefix = std::string(species) + "@";
	lua_newtable(L);
	const int journal = lua_gettop(L);
	std::size_t changed = 0;
	lua_pushnil(L);
	while (lua_next(L, 1) != 0) {
		const int marker = lua_gettop(L);
		bool key_matches = false;
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, marker)) {
			std::size_t key_length = 0;
			const char *key_text = lua_tolstring(L, -2, &key_length);
			key_matches =
					key_text && key_length > prefix.size() &&
					std::string_view(key_text, key_length).substr(0, prefix.size()) ==
							prefix;
		}
		if (key_matches) {
			lua_getfield(L, marker, "state");
			const bool state_matches =
					lua_type(L, -1) == LUA_TSTRING &&
					(lua_tostring(L, -1) == std::string("active") ||
							lua_tostring(L, -1) == std::string("pending"));
			std::string old_state;
			if (state_matches)
				old_state = lua_tostring(L, -1);
			lua_pop(L, 1);
			bool guid_matches = false;
			if (state_matches) {
				lua_getfield(L, marker, "positions");
				if (lua_istable(L, -1)) {
					const std::size_t count = lua_objlen(L, -1);
					for (std::size_t i = 1; i <= count && !guid_matches; ++i) {
						lua_rawgeti(L, -1, static_cast<int>(i));
						if (lua_istable(L, -1)) {
							lua_getfield(L, -1, "guid");
							if (lua_type(L, -1) == LUA_TSTRING) {
								std::size_t saved_length = 0;
								const char *saved = lua_tolstring(L, -1, &saved_length);
								guid_matches =
										saved && saved_length == guid.size() &&
										std::string_view(saved, saved_length) == guid;
							}
							lua_pop(L, 1);
						}
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
			}
			if (guid_matches) {
				lua_createtable(L, 0, 4);
				const int entry = lua_gettop(L);
				lua_pushvalue(L, -3);
				lua_setfield(L, entry, "key");
				lua_pushlstring(L, old_state.data(), old_state.size());
				lua_setfield(L, entry, "state");
				lua_getfield(L, marker, "death_confirmed");
				lua_setfield(L, entry, "death_confirmed");
				lua_getfield(L, marker, "expires");
				lua_setfield(L, entry, "expires");
				lua_pushvalue(L, marker);
				lua_setfield(L, entry, "marker");

				lua_pushliteral(L, "active");
				lua_setfield(L, marker, "state");
				lua_pushboolean(L, true);
				lua_setfield(L, marker, "death_confirmed");
				lua_getfield(L, marker, "cooldown");
				double cooldown =
						lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0.0;
				lua_pop(L, 1);
				if (!std::isfinite(cooldown))
					cooldown = 0.0;
				lua_pushnumber(L, now + std::max(cooldown, retry_seconds));
				lua_setfield(L, marker, "expires");
				lua_rawseti(L, journal, static_cast<int>(++changed));
			}
		}
		lua_pop(L, 1);
	}
	lua_pushinteger(L, static_cast<lua_Integer>(changed));
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_marker_retire_rollback(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 2);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 2, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "key");
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 2);
			lua_pushboolean(L, false);
			return 1;
		}
		const int key = lua_gettop(L);
		lua_getfield(L, entry, "marker");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 3);
			lua_pushboolean(L, false);
			return 1;
		}
		const int marker = lua_gettop(L);
		lua_pushvalue(L, key);
		lua_pushvalue(L, marker);
		lua_rawset(L, 1);
		lua_pop(L, 3);
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_marker_prune_candidates(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const double now = luaL_checknumber(L, 2);
	if (!std::isfinite(now)) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_newtable(L);
	const int result = lua_gettop(L);
	int result_index = 1;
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
		lua_getfield(L, marker, "state");
		const bool active = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "active";
		const bool pending = lua_type(L, -1) == LUA_TSTRING &&
							 std::string_view(lua_tostring(L, -1)) == "pending";
		lua_pop(L, 1);
		if (!active && !pending)
			return fail();
		bool candidate = false;
		if (active) {
			lua_getfield(L, marker, "expires");
			if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
				return fail();
			candidate = lua_tonumber(L, -1) <= now;
			lua_pop(L, 1);
			lua_getfield(L, marker, "death_confirmed");
			const bool death_confirmed = lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, marker, "landmark");
			const bool landmark = lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, marker, "positions");
			const bool positions_valid = lua_isnil(L, -1) || lua_istable(L, -1);
			const std::size_t position_count = lua_istable(L, -1) ? lua_objlen(L, -1) : 0;
			lua_pop(L, 1);
			if (!positions_valid)
				return fail();
			candidate =
					candidate && (death_confirmed || !(landmark && position_count > 0));
		} else {
			lua_getfield(L, marker, "positions");
			const bool positions_valid = lua_isnil(L, -1) || lua_istable(L, -1);
			const std::size_t position_count = lua_istable(L, -1) ? lua_objlen(L, -1) : 0;
			lua_pop(L, 1);
			if (!positions_valid)
				return fail();
			lua_getfield(L, marker, "created");
			if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
				return fail();
			candidate = position_count == 0 && lua_tonumber(L, -1) < now - 604800.0;
			lua_pop(L, 1);
		}
		if (candidate) {
			lua_pushvalue(L, -2);
			lua_rawseti(L, result, result_index++);
		}
		lua_pop(L, 1);
	}
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_marker_counts(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	std::size_t pending = 0;
	std::size_t active = 0;
	lua_pushnil(L);
	while (lua_next(L, 1) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1)) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		lua_getfield(L, -1, "state");
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 3);
			lua_pushnil(L);
			return 1;
		}
		const std::string_view state(lua_tostring(L, -1));
		lua_pop(L, 1);
		if (state == "pending")
			++pending;
		else if (state == "active")
			++active;
		else {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		lua_pop(L, 1);
	}
	lua_pushinteger(L, static_cast<lua_Integer>(pending));
	lua_pushinteger(L, static_cast<lua_Integer>(active));
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_marker_prune(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 2);
	lua_newtable(L);
	const int journal = lua_gettop(L);
	int journal_count = 0;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 2, static_cast<int>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_settop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const int key = lua_gettop(L);
		lua_pushvalue(L, key);
		lua_rawget(L, 1);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		const int marker = lua_gettop(L);
		lua_createtable(L, 0, 2);
		const int entry = lua_gettop(L);
		lua_pushvalue(L, key);
		lua_setfield(L, entry, "key");
		lua_pushvalue(L, marker);
		lua_setfield(L, entry, "marker");
		lua_rawseti(L, journal, ++journal_count);
		lua_pushvalue(L, key);
		lua_pushnil(L);
		lua_rawset(L, 1);
		lua_pop(L, 2);
	}
	lua_pushinteger(L, static_cast<lua_Integer>(journal_count));
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_marker_rollback_many(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 2);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 2, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "key");
		lua_getfield(L, entry, "marker");
		if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1)) {
			lua_pop(L, 3);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushvalue(L, -2);
		lua_pushvalue(L, -2);
		lua_rawset(L, 1);
		lua_pop(L, 3);
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_commit_group_impl(lua_State *L, int base_index)
{
	if (!lua_isuserdata(L, base_index + 1) || !lua_isuserdata(L, base_index + 2) ||
			!lua_isstring(L, base_index + 3) || !lua_isnumber(L, base_index + 4) ||
			!lua_isstring(L, base_index + 5) || !lua_istable(L, base_index + 6) ||
			!lua_isnumber(L, base_index + 7) || !lua_isnumber(L, base_index + 8)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base_top = lua_gettop(L);

	// Keep the established order: cooldown, successful block holdoff, then the
	// verified marker commit. A failed marker save therefore keeps the cooldown.
	lua_pushcfunction(L, l_native_mob_spawn_storage_store_cooldown);
	lua_pushvalue(L, base_index + 1);
	for (int index : {base_index + 5, base_index + 6, base_index + 7, base_index + 8,
				 base_index + 3})
		lua_pushvalue(L, index);
	if (lua_pcall(L, 6, 0, 0) != 0)
		return lua_error(L);

	lua_pushcfunction(L, l_native_mob_recent_spawn_mark);
	lua_pushvalue(L, base_index + 2);
	lua_pushvalue(L, base_index + 3);
	lua_pushvalue(L, base_index + 4);
	lua_pushliteral(L, "success");
	if (lua_pcall(L, 4, 1, 0) != 0)
		return lua_error(L);
	if (!lua_isnumber(L, -1))
		return luaL_error(L, "native mob recent-spawn commit failed");
	lua_settop(L, base_top);

	lua_pushcfunction(L, l_native_mob_spawn_storage_finish_marker);
	lua_pushvalue(L, base_index + 1);
	for (int index : {base_index + 5, base_index + 6, base_index + 7, base_index + 8,
				 base_index + 3})
		lua_pushvalue(L, index);
	if (lua_pcall(L, 6, 1, 0) != 0)
		return lua_error(L);
	const bool committed = lua_isboolean(L, -1) && lua_toboolean(L, -1);
	lua_pushboolean(L, committed);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_commit_group(lua_State *L)
{
	return l_native_mob_spawn_commit_group_impl(L, 0);
}

int ModApiFmMob::l_native_mob_spawn_abort_group_impl(lua_State *L, int base_index)
{
	if (!lua_isuserdata(L, base_index + 1) || !lua_isuserdata(L, base_index + 2) ||
			!lua_isstring(L, base_index + 3) || !lua_isnumber(L, base_index + 4) ||
			!lua_isboolean(L, base_index + 5) || !lua_isboolean(L, base_index + 6)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool has_block = lua_toboolean(L, base_index + 5);
	const bool marker_started = lua_toboolean(L, base_index + 6);

	// Preserve failure cleanup order: remember the block, then remove its marker.
	if (has_block) {
		lua_pushcfunction(L, l_native_mob_recent_spawn_mark);
		lua_pushvalue(L, base_index + 2);
		lua_pushvalue(L, base_index + 3);
		lua_pushvalue(L, base_index + 4);
		lua_pushliteral(L, "failure");
		if (lua_pcall(L, 4, 1, 0) != 0)
			return lua_error(L);
		if (!lua_isnumber(L, -1))
			return luaL_error(L, "native mob recent-spawn failure mark failed");
		lua_pop(L, 1);
	}
	if (marker_started) {
		lua_pushcfunction(L, l_native_mob_spawn_storage_remove_marker);
		lua_pushvalue(L, base_index + 1);
		lua_pushvalue(L, base_index + 3);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		const bool removed = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!removed) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_abort_group(lua_State *L)
{
	return l_native_mob_spawn_abort_group_impl(L, 0);
}

int ModApiFmMob::l_native_mob_spawn_begin_group(lua_State *L)
{
	if (!lua_isuserdata(L, 1) || (!lua_isnil(L, 2) && !lua_isuserdata(L, 2)) ||
			!lua_isstring(L, 3) || !lua_istable(L, 4) || !lua_isnumber(L, 5) ||
			!lua_isnumber(L, 6) || !lua_isnumber(L, 7) || !lua_isstring(L, 8) ||
			!lua_isboolean(L, 9) || !lua_isnumber(L, 10) || !lua_isnumber(L, 11)) {
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		lua_pushnil(L);
		return 3;
	}
	const bool select_group_size = lua_toboolean(L, 9);
	const lua_Integer group_min = lua_tointeger(L, 10);
	const lua_Integer group_max = lua_tointeger(L, 11);
	if (select_group_size &&
			(group_min < 1 || group_max < group_min || group_max > 16 ||
					lua_tonumber(L, 10) != static_cast<lua_Number>(group_min) ||
					lua_tonumber(L, 11) != static_cast<lua_Number>(group_max)))
		return luaL_error(L, "invalid native mob spawn group size bounds");

	const int base_top = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_spawn_storage_begin_marker);
	lua_pushvalue(L, 1);
	for (int index : {3, 4, 5, 6, 7, 8})
		lua_pushvalue(L, index);
	lua_pushboolean(L, !select_group_size);
	if (lua_pcall(L, 8, 2, 0) != 0)
		return lua_error(L);
	const bool started = lua_toboolean(L, base_top + 1);
	if (!started) {
		lua_settop(L, base_top);
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		lua_pushnil(L);
		return 3;
	}
	if (!select_group_size) {
		lua_pushboolean(L, true);
		// The native group attempt selects the size after marker reservation.
		// Passing zero delegates the draw and avoids consuming RNG twice.
		lua_pushinteger(L, 0);
		if (lua_istable(L, base_top + 2))
			lua_pushvalue(L, base_top + 2);
		else
			lua_pushnil(L);
		return 3;
	}
	lua_settop(L, base_top);

	lua_pushcfunction(L, l_native_mob_spawn_group_size);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		lua_settop(L, base_top);
		lua_pushnil(L);
	}
	lua_Integer selected = 0;
	if (lua_isnumber(L, -1)) {
		const lua_Number value = lua_tonumber(L, -1);
		if (std::isfinite(value) && std::floor(value) == value && value >= group_min &&
				value <= group_max)
			selected = static_cast<lua_Integer>(value);
	}
	if (selected == 0) {
		lua_settop(L, base_top);
		lua_getglobal(L, "math");
		lua_getfield(L, -1, "random");
		lua_remove(L, -2);
		lua_pushinteger(L, group_min);
		lua_pushinteger(L, group_max);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		selected = lua_tointeger(L, -1);
	}
	lua_settop(L, base_top);
	lua_pushboolean(L, true);
	lua_pushinteger(L, selected);
	lua_pushnil(L);
	return 3;
}
