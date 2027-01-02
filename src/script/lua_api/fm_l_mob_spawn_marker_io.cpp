// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_markers_common.h"

int ModApiFmMob::l_native_mob_spawn_marker_load(lua_State *L)
{
	const int base = lua_gettop(L);
	int raw_ref = LUA_NOREF;
	auto fail = [&](const char *reason) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		if (raw_ref == LUA_NOREF)
			lua_pushnil(L);
		else
			lua_rawgeti(L, LUA_REGISTRYINDEX, raw_ref);
		lua_pushstring(L, reason);
		if (raw_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, raw_ref);
		return 6;
	};
	if (lua_isnoneornil(L, 1) || !lua_isnumber(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isnumber(L, 4))
		return fail("invalid_arguments");
	lua_getfield(L, 1, "get_string");
	if (!lua_isfunction(L, -1))
		return fail("storage_read_failed");
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "spawn_markers_v1");
	if (lua_pcall(L, 2, 1, 0) != 0)
		return fail("storage_read_failed");
	if (lua_type(L, -1) != LUA_TSTRING)
		return fail("invalid_storage");
	const std::size_t raw_size = lua_objlen(L, -1);
	lua_pushvalue(L, -1);
	raw_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	if (raw_size > 1048576)
		return fail("oversized");
	if (raw_size == 0) {
		lua_settop(L, base);
		lua_newtable(L);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		lua_rawgeti(L, LUA_REGISTRYINDEX, raw_ref);
		lua_pushnil(L);
		luaL_unref(L, LUA_REGISTRYINDEX, raw_ref);
		return 6;
	}
	lua_pushcfunction(L, l_native_mob_spawn_marker_deserialize);
	lua_rawgeti(L, LUA_REGISTRYINDEX, raw_ref);
	for (int i = 2; i <= 4; ++i)
		lua_pushvalue(L, i);
	if (lua_pcall(L, 4, 4, 0) != 0)
		return fail("deserialize_failed");
	int result_refs[4];
	for (int i = 0; i < 4; ++i) {
		lua_pushvalue(L, base + 2 + i);
		result_refs[i] = luaL_ref(L, LUA_REGISTRYINDEX);
	}
	lua_settop(L, base);
	for (int ref : result_refs) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
		luaL_unref(L, LUA_REGISTRYINDEX, ref);
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, raw_ref);
	lua_pushnil(L);
	luaL_unref(L, LUA_REGISTRYINDEX, raw_ref);
	return 6;
}

int ModApiFmMob::l_native_mob_spawn_marker_deserialize(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	size_t raw_length = 0;
	const char *raw_data = lua_tolstring(L, 1, &raw_length);
	const double now = luaL_checknumber(L, 2);
	const double position_limit = luaL_checknumber(L, 3);
	const double mapblock_limit = luaL_checknumber(L, 4);
	if (!std::isfinite(now) || !std::isfinite(position_limit) ||
			!std::isfinite(mapblock_limit) || position_limit < 0 || mapblock_limit < 0 ||
			raw_length > 1048576) {
		lua_pushnil(L);
		return 1;
	}
	const std::string_view raw(raw_data, raw_length);
	lua_newtable(L);
	const int markers = lua_gettop(L);
	std::unordered_set<std::string> seen_keys;
	std::unordered_set<std::string> seen_guids;
	std::size_t loaded = 0;
	std::size_t rejected = 0;
	std::size_t expired = 0;
	auto integer_string = [](std::int64_t value) { return std::to_string(value); };
	std::size_t row_start = 0;
	while (row_start < raw.size()) {
		const std::size_t newline = raw.find('\n', row_start);
		const std::size_t row_end =
				newline == std::string_view::npos ? raw.size() : newline;
		const std::string_view row = raw.substr(row_start, row_end - row_start);
		row_start = newline == std::string_view::npos ? raw.size() : newline + 1;
		if (row.empty())
			continue;

		std::vector<std::string_view> fields;
		bool modern = splitMarkerRow(row, 7, fields) && fields.size() == 8 &&
					  (fields[5] == "0" || fields[5] == "1") &&
					  (fields[6] == "0" || fields[6] == "1");
		bool has_landmark = modern;
		if (!modern) {
			const bool death_format = splitMarkerRow(row, 6, fields) &&
									  fields.size() == 7 &&
									  (fields[5] == "0" || fields[5] == "1");
			if (death_format) {
				has_landmark = false;
			} else if (splitMarkerRow(row, 5, fields) && fields.size() == 6) {
				fields.insert(fields.begin() + 5, "0");
				fields.insert(fields.begin() + 6, std::string_view{});
				has_landmark = false;
			} else {
				++rejected;
				continue;
			}
		}

		const std::string_view key = fields[0];
		const std::string_view state = fields[1];
		const std::string_view death = fields[5];
		const std::string_view landmark = has_landmark ? fields[6] : std::string_view{};
		const std::string_view positions = fields.back();
		const bool duplicate_key = !seen_keys.insert(std::string(key)).second;
		std::string_view species;
		std::array<std::int64_t, 3> block{};
		const bool key_valid = parseMarkerKey(key, species, block);
		double created = 0.0, cooldown = 0.0, expires_at = 0.0;
		const bool numbers_valid = parseMarkerNumber(fields[2], created) &&
								   parseMarkerNumber(fields[3], cooldown) &&
								   parseMarkerNumber(fields[4], expires_at);
		bool valid = key_valid && !duplicate_key && key.size() <= 128 &&
					 (block[0] >= -mapblock_limit && block[0] <= mapblock_limit) &&
					 (block[1] >= -mapblock_limit && block[1] <= mapblock_limit) &&
					 (block[2] >= -mapblock_limit && block[2] <= mapblock_limit) &&
					 key == std::string(species) + "@" + integer_string(block[0]) + ":" +
									 integer_string(block[1]) + ":" +
									 integer_string(block[2]) &&
					 (state == "pending" || state == "active") &&
					 (death == "0" || death == "1") &&
					 (!has_landmark || landmark == "0" || landmark == "1") &&
					 (state == "active" || death == "0") && numbers_valid &&
					 cooldown >= 0.0 && cooldown <= 604800.0;
		bool marker_landmark = has_landmark && landmark == "1";
		if (!has_landmark && key_valid && species == "freeminer:stone_guardian")
			marker_landmark = true;
		const bool death_confirmed = death == "1";
		lua_newtable(L);
		const int marker = lua_gettop(L);
		lua_pushlstring(L, state.data(), state.size());
		lua_setfield(L, marker, "state");
		lua_pushnumber(L, created);
		lua_setfield(L, marker, "created");
		lua_pushnumber(L, cooldown);
		lua_setfield(L, marker, "cooldown");
		lua_pushnumber(L, expires_at);
		lua_setfield(L, marker, "expires");
		lua_pushboolean(L, death_confirmed);
		lua_setfield(L, marker, "death_confirmed");
		lua_pushboolean(L, marker_landmark);
		lua_setfield(L, marker, "landmark");
		lua_newtable(L);
		const int position_table = lua_gettop(L);
		std::unordered_set<std::string> seen_positions;
		std::string canonical_positions;
		std::size_t position_count = 0;
		std::size_t entry_start = 0;
		while (valid && entry_start < positions.size()) {
			const std::size_t separator = positions.find(';', entry_start);
			const std::size_t entry_end =
					separator == std::string_view::npos ? positions.size() : separator;
			const std::string_view entry =
					positions.substr(entry_start, entry_end - entry_start);
			entry_start = separator == std::string_view::npos ? positions.size()
															  : separator + 1;
			if (entry.empty())
				continue;
			std::array<std::int64_t, 3> coordinates{};
			std::string_view guid;
			std::size_t guid_start = std::string_view::npos;
			std::size_t coordinate_start = 0;
			bool entry_valid = true;
			for (std::size_t i = 0; i < coordinates.size(); ++i) {
				const std::size_t comma = entry.find(',', coordinate_start);
				const std::size_t end =
						i == 2 ? (comma == std::string_view::npos ? entry.size() : comma)
							   : comma;
				if (end == std::string_view::npos || end <= coordinate_start ||
						!parseMarkerInteger(
								entry.substr(coordinate_start, end - coordinate_start),
								coordinates[i])) {
					entry_valid = false;
					break;
				}
				if (i == 2 && comma != std::string_view::npos)
					guid_start = comma + 1;
				coordinate_start = end + 1;
			}
			if (entry_valid && guid_start != std::string_view::npos) {
				guid = entry.substr(guid_start);
				if (guid.find(',') != std::string_view::npos)
					entry_valid = false;
			} else if (entry_valid && coordinate_start != entry.size() + 1) {
				entry_valid = false;
			}
			for (std::int64_t coordinate : coordinates)
				entry_valid = entry_valid &&
							  static_cast<double>(coordinate) >= -position_limit &&
							  static_cast<double>(coordinate) <= position_limit;
			if (entry_valid && !guid.empty())
				entry_valid = validMarkerGuid(guid) &&
							  seen_guids.find(std::string(guid)) == seen_guids.end();
			const std::string position_key = integer_string(coordinates[0]) + "," +
											 integer_string(coordinates[1]) + "," +
											 integer_string(coordinates[2]);
			if (entry_valid)
				entry_valid =
						seen_positions.insert(position_key).second && position_count < 16;
			if (!entry_valid) {
				valid = false;
				break;
			}
			if (!guid.empty())
				seen_guids.insert(std::string(guid));
			if (position_count++)
				canonical_positions += ";";
			canonical_positions += position_key;
			if (!guid.empty())
				canonical_positions += "," + std::string(guid);
			pushMarkerPosition(L, coordinates[0], coordinates[1], coordinates[2], guid);
			lua_rawseti(L, position_table, position_count);
		}
		valid = valid && canonical_positions == positions;
		lua_setfield(L, marker, "positions");

		if (valid) {
			if (state == "pending" && created > now + 604800.0) {
				++rejected;
			} else if (state == "pending" && position_count == 0 &&
					   created < now - 604800.0) {
				++expired;
			} else if (state == "active" &&
					   (expires_at > now + 604800.0 || expires_at < created)) {
				++rejected;
			} else if (state == "active" && expires_at <= now &&
					   (death_confirmed || !(marker_landmark && position_count > 0))) {
				++expired;
			} else if (loaded >= 4096) {
				++rejected;
			} else {
				lua_pushlstring(L, key.data(), key.size());
				lua_pushvalue(L, marker);
				lua_rawset(L, markers);
				++loaded;
			}
		} else {
			++rejected;
		}
		lua_settop(L, markers);
	}
	lua_pushinteger(L, loaded);
	lua_pushinteger(L, rejected);
	lua_pushinteger(L, expired);
	return 4;
}

int ModApiFmMob::l_native_mob_spawn_marker_has_identity(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t species_length = 0;
	const char *species_text = lua_tolstring(L, 1, &species_length);
	if (!species_text || species_length == 0 || species_length > 128) {
		lua_pushnil(L);
		return 1;
	}
	const std::string species(species_text, species_length);
	lua_getfield(L, 2, "positions");
	if (!lua_istable(L, -1) || lua_objlen(L, -1) > 16) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int positions = lua_gettop(L);
	const std::size_t count = lua_objlen(L, positions);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, positions, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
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
						mob->getName() == species) {
					lua_pop(L, 1);
					lua_pushboolean(L, true);
					return 1;
				}
			}
		}

		const v3opos_t center(home.X * BS, home.Y * BS, home.Z * BS);
		std::vector<ServerActiveObjectPtr> objects;
		env->getMobEnvironment().getObjectsInsideRadiusOpos(objects, center, 64.0f * BS,
				[](const ServerActiveObjectPtr &object) { return !object->isGone(); });
		if (objects.size() > 64) {
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "crowded");
			return 2;
		}
		for (const ServerActiveObjectPtr &object : objects) {
			auto *mob = dynamic_cast<FmMobSAO *>(object.get());
			if (!mob || mob->isGone() || mob->getName() != species)
				continue;
			const v3pos_t saved_home = mob->getHomePosition();
			if (static_cast<pos_t>(std::floor(saved_home.X + 0.5)) == home.X &&
					static_cast<pos_t>(std::floor(saved_home.Y + 0.5)) == home.Y &&
					static_cast<pos_t>(std::floor(saved_home.Z + 0.5)) == home.Z) {
				lua_pop(L, 1);
				lua_pushboolean(L, true);
				return 1;
			}
		}
	}
	lua_pop(L, 1);
	lua_pushboolean(L, false);
	return 1;
}
