// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_citizen_lifecycle_common.h"

int ModApiFmMob::l_native_earth_citizen_reconcile_identity(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	size_t guid_length = 0;
	const char *guid_data = luaL_checklstring(L, 2, &guid_length);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	const std::string guid(guid_data, guid_length);
	const std::size_t candidate_count = lua_objlen(L, 1);
	if (guid.empty() || guid.size() > 128 || candidate_count == 0) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 3;
	}

	auto readCandidate = [&](std::size_t index, std::string &key, std::string &record) {
		lua_rawgeti(L, 1, static_cast<int>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		const int candidate = lua_gettop(L);
		lua_getfield(L, candidate, "entry");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			return false;
		}
		lua_getfield(L, -1, "key");
		if (lua_type(L, -1) == LUA_TSTRING)
			key = lua_tostring(L, -1);
		lua_pop(L, 1);
		lua_pop(L, 1); // entry
		lua_getfield(L, candidate, "record");
		if (lua_type(L, -1) == LUA_TSTRING)
			record = lua_tostring(L, -1);
		else
			key.clear();
		lua_pop(L, 2); // record and candidate
		return !key.empty();
	};

	std::string mapping_key = "citizen_guid:" + guid;
	std::optional<std::string> mapping;
	lua_pushvalue(L, 3);
	lua_pushlstring(L, mapping_key.data(), mapping_key.size());
	lua_call(L, 1, 1);
	if (lua_type(L, -1) == LUA_TSTRING)
		mapping = lua_tostring(L, -1);
	lua_pop(L, 1);

	std::size_t guid_matches = 0;
	std::size_t rollback_guid_matches = 0;
	int recovery_index = 0;
	int rollback_index = 0;
	std::string mismatch;
	const std::string citizen_prefix = "citizen:v1:";
	const std::string rollback_prefix = "rollback:v1:";
	const std::string pending_prefix = "pending:";
	auto parseRecordGuid = [&](const std::string &record) -> std::string {
		return record.compare(0, citizen_prefix.size(), citizen_prefix) == 0 &&
							   record.size() > citizen_prefix.size()
					   ? record.substr(citizen_prefix.size())
					   : std::string();
	};
	auto parseRollbackGuid = [&](const std::string &record) -> std::string {
		if (record.compare(0, rollback_prefix.size(), rollback_prefix) != 0 ||
				record.size() <= rollback_prefix.size())
			return {};
		const std::string value = record.substr(rollback_prefix.size());
		return value.find(':') == std::string::npos ? value : std::string();
	};
	auto pendingMarker = [&](const std::string &record) {
		if (record.compare(0, pending_prefix.size(), pending_prefix) != 0 ||
				record.size() <= pending_prefix.size())
			return false;
		for (std::size_t i = pending_prefix.size(); i < record.size(); ++i) {
			if (!std::isdigit(static_cast<unsigned char>(record[i])))
				return false;
		}
		return true;
	};

	for (std::size_t i = 1; i <= candidate_count; ++i) {
		std::string key, record;
		if (!readCandidate(i, key, record))
			continue;
		const std::string record_guid = parseRecordGuid(record);
		if (!record_guid.empty()) {
			if (record_guid == guid)
				++guid_matches;
			else
				mismatch = key;
		} else if (record == "1" || pendingMarker(record)) {
			recovery_index = static_cast<int>(i);
		}
		const std::string rollback_guid = parseRollbackGuid(record);
		if (rollback_guid == guid) {
			rollback_index = static_cast<int>(i);
			++rollback_guid_matches;
		} else if (!rollback_guid.empty() && rollback_guid != "-") {
			mismatch = key;
		} else if (rollback_guid == "-") {
			if (candidate_count == 1)
				rollback_index = static_cast<int>(i);
			else
				mismatch = "ambiguous_rollback_home";
		}
	}

	auto keyAt = [&](int index) {
		std::string key, record;
		readCandidate(static_cast<std::size_t>(index), key, record);
		return key;
	};
	auto recordKeyAt = [&](int index) { return "citizen:" + keyAt(index); };
	if (rollback_index != 0 && mapping && !mapping->empty() &&
			*mapping != recordKeyAt(rollback_index))
		mismatch = "rollback_guid_index_conflict";
	if (guid_matches == 1 && mapping && !mapping->empty()) {
		for (std::size_t i = 1; i <= candidate_count; ++i) {
			std::string key, record;
			if (readCandidate(i, key, record) && record == citizen_prefix + guid &&
					*mapping != "citizen:" + key) {
				mismatch = "guid_index_conflict";
				break;
			}
		}
	}

	int selected_index = 0;
	auto persistCandidate = [&](int index) {
		const std::string record_key = recordKeyAt(index);
		lua_pushvalue(L, 4);
		lua_pushlstring(L, record_key.data(), record_key.size());
		lua_pushlstring(L, guid.data(), guid.size());
		lua_call(L, 2, 1);
		const bool persisted = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (persisted)
			selected_index = index;
	};
	if (guid_matches + rollback_guid_matches > 1) {
		mismatch = "ambiguous_home_identity";
	} else if (mismatch.empty() && rollback_guid_matches == 1) {
		const std::string record_key = recordKeyAt(rollback_index);
		if (mapping && (*mapping == "" || *mapping == record_key))
			persistCandidate(rollback_index);
	} else if (mismatch.empty() && guid_matches == 1) {
		for (std::size_t i = 1; i <= candidate_count; ++i) {
			std::string key, record;
			if (readCandidate(i, key, record) && record == citizen_prefix + guid) {
				const std::string record_key = "citizen:" + key;
				if (mapping && (*mapping == "" || *mapping == record_key))
					persistCandidate(static_cast<int>(i));
				break;
			}
		}
	} else if (mismatch.empty() && rollback_index != 0 && mapping &&
			   (*mapping == "" || *mapping == recordKeyAt(rollback_index))) {
		persistCandidate(rollback_index);
	}
	if (selected_index == 0 && mismatch.empty() && mapping && mapping->empty() &&
			recovery_index != 0 && candidate_count == 1)
		persistCandidate(recovery_index);

	if (selected_index != 0) {
		lua_rawgeti(L, 1, selected_index);
		lua_getfield(L, -1, "entry");
		lua_remove(L, -2);
	} else {
		lua_pushnil(L);
	}
	if (mismatch.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, mismatch.data(), mismatch.size());
	if (mapping)
		lua_pushlstring(L, mapping->data(), mapping->size());
	else
		lua_pushnil(L);
	return 3;
}

int ModApiFmMob::l_native_earth_citizen_route_identity_stale(lua_State *L)
{
	luaL_checkany(L, 1); // active route
	bool stale = false;
	if (lua_istable(L, 1) && lua_istable(L, 2)) {
		lua_getfield(L, 2, "key");
		lua_getfield(L, 1, "home_key");
		if (lua_type(L, -1) == LUA_TSTRING && lua_type(L, -2) == LUA_TSTRING)
			stale = !lua_equal(L, -1, -2);
		lua_pop(L, 2);
	}
	if (lua_istable(L, 1) && lua_istable(L, 3) && lua_type(L, 4) == LUA_TSTRING &&
			!lua_isnil(L, 5)) {
		size_t guid_length = 0;
		const char *guid_data = lua_tolstring(L, 4, &guid_length);
		const std::string guid(guid_data, guid_length);
		lua_getfield(L, 1, "home_key");
		std::string home_key;
		if (lua_type(L, -1) == LUA_TSTRING)
			home_key = lua_tostring(L, -1);
		lua_pop(L, 1);
		const std::size_t count = lua_objlen(L, 3);
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, 3, static_cast<int>(i));
			const int candidate = lua_gettop(L);
			if (!lua_istable(L, candidate)) {
				lua_pop(L, 1);
				continue;
			}
			lua_getfield(L, candidate, "entry");
			const int entry = lua_gettop(L);
			lua_getfield(L, entry, "key");
			const bool same_home = lua_type(L, -1) == LUA_TSTRING &&
								   std::string(lua_tostring(L, -1)) == home_key;
			lua_pop(L, 1);
			if (!same_home) {
				lua_pop(L, 2);
				continue;
			}
			lua_getfield(L, candidate, "record");
			const std::string record = lua_type(L, -1) == LUA_TSTRING
											   ? std::string(lua_tostring(L, -1))
											   : std::string();
			lua_pop(L, 3);
			const std::string citizen_prefix = "citizen:v1:";
			const bool has_record_guid =
					record.compare(0, citizen_prefix.size(), citizen_prefix) == 0 &&
					record.size() > citizen_prefix.size();
			const std::string record_guid = has_record_guid
													? record.substr(citizen_prefix.size())
													: std::string();
			bool legacy_record = record == "1";
			if (!legacy_record && record.compare(0, 8, "pending:") == 0 &&
					record.size() > 8) {
				legacy_record = true;
				for (std::size_t j = 8; j < record.size(); ++j) {
					if (!std::isdigit(static_cast<unsigned char>(record[j]))) {
						legacy_record = false;
						break;
					}
				}
			}
			std::string rollback_guid;
			const std::string rollback_prefix = "rollback:v1:";
			if (record.compare(0, rollback_prefix.size(), rollback_prefix) == 0 &&
					record.size() > rollback_prefix.size()) {
				const std::string suffix = record.substr(rollback_prefix.size());
				if (suffix.find(':') == std::string::npos)
					rollback_guid = suffix;
			}
			legacy_record = legacy_record || rollback_guid == guid ||
							(rollback_guid == "-" && count == 1);
			lua_getfield(L, 1, "home_key");
			const std::string record_key = "citizen:" + std::string(lua_tostring(L, -1));
			lua_pop(L, 1);
			const bool missing =
					record.compare(0, 8, "missing:") == 0 && record.size() > 8 &&
					std::all_of(record.begin() + 8, record.end(),
							[](unsigned char ch) { return std::isdigit(ch); });
			std::string mapping;
			if (lua_type(L, 5) == LUA_TSTRING)
				mapping = lua_tostring(L, 5);
			if ((has_record_guid && record_guid != guid) || missing ||
					(!has_record_guid && !legacy_record) ||
					(!mapping.empty() && mapping != record_key))
				stale = true;
			break;
		}
	}
	lua_pushboolean(L, stale);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_rollback_spawn(lua_State *L)
{
	size_t key_length, pending_length;
	const char *key_data = luaL_checklstring(L, 1, &key_length);
	const char *pending_data = luaL_checklstring(L, 2, &pending_length);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	luaL_checktype(L, 7, LUA_TFUNCTION);
	const std::string key(key_data, key_length), pending(pending_data, pending_length);
	std::optional<std::string> guid;
	if (lua_type(L, 3) == LUA_TSTRING) {
		size_t length;
		const char *value = lua_tolstring(L, 3, &length);
		guid.emplace(value, length);
	}
	const auto current = read_record(L, 5, key);
	const std::string committed = guid ? "citizen:v1:" + *guid : "";
	if (!current || (*current != pending && (!guid || *current != committed))) {
		errorstream << "[freeminer_earth_mobs] cannot establish rollback ownership for "
					<< key << "; retaining citizen and current marker" << std::endl;
		return boolean_result(L, false);
	}
	const std::string marker = "rollback:v1:" + (guid ? *guid : "-");
	if (!write_record(L, 6, key, marker)) {
		errorstream << "[freeminer_earth_mobs] could not persist rollback intent for "
					<< key << "; retaining citizen" << std::endl;
		return boolean_result(L, false);
	}
	lua_getfield(L, 4, "remove");
	lua_pushvalue(L, 4);
	if (lua_pcall(L, 1, 0, 0) != 0) {
		const char *message = lua_tostring(L, -1);
		errorstream << "[freeminer_earth_mobs] could not remove uncommitted citizen "
					<< key << "; retaining rollback intent: "
					<< (message ? message : "unknown error") << std::endl;
		return boolean_result(L, false);
	}
	lua_getfield(L, 4, "get_pos");
	lua_pushvalue(L, 4);
	const bool position_ok = lua_pcall(L, 1, 1, 0) == 0;
	const bool absent = position_ok && lua_isnil(L, -1);
	lua_pop(L, 1);
	if (!absent) {
		errorstream << "[freeminer_earth_mobs] removal of uncommitted citizen " << key
					<< " was not confirmed; retaining rollback intent and GUID index"
					<< std::endl;
		return boolean_result(L, false);
	}
	bool clean = true;
	if (guid) {
		const std::string mapping_key = "citizen_guid:" + *guid;
		const auto mapping = read_record(L, 5, mapping_key);
		if (!mapping || (*mapping == key && !write_record(L, 6, mapping_key, ""))) {
			clean = false;
			errorstream << "[freeminer_earth_mobs] removed uncommitted citizen " << key
						<< " but could not read or clear GUID index " << *guid
						<< std::endl;
		}
	}
	if (clean && !write_record(L, 6, key, "")) {
		clean = false;
		errorstream << "[freeminer_earth_mobs] removed uncommitted citizen " << key
					<< " but could not clear its rollback intent" << std::endl;
	}
	if (!clean) {
		lua_pushvalue(L, 7);
		lua_pushvalue(L, 1);
		lua_pushlstring(L, marker.data(), marker.size());
		lua_pushvalue(L, 3);
		lua_call(L, 3, 1);
		if (!lua_toboolean(L, -1))
			errorstream
					<< "[freeminer_earth_mobs] citizen rollback retry queue is full for "
					<< key << std::endl;
		lua_pop(L, 1);
	}
	return boolean_result(L, clean);
}

int ModApiFmMob::l_native_earth_citizen_rollback_context(lua_State *L)
{
	void *storage = lua_newuserdata(L, sizeof(RollbackContext));
	new (storage) RollbackContext();
	if (luaL_newmetatable(L, rollback_context_metatable)) {
		lua_pushcfunction(L, l_native_earth_citizen_rollback_context_gc);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_rollback_context_gc(lua_State *L)
{
	auto *context = static_cast<RollbackContext *>(
			luaL_checkudata(L, 1, rollback_context_metatable));
	context->~RollbackContext();
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_queue_rollback(lua_State *L)
{
	auto *context = static_cast<RollbackContext *>(
			luaL_checkudata(L, 1, rollback_context_metatable));
	size_t record_length, marker_length;
	const char *record = luaL_checklstring(L, 2, &record_length);
	const char *marker = luaL_checklstring(L, 3, &marker_length);
	RollbackRetry retry{
			std::string(record, record_length), std::string(marker, marker_length), {}};
	if (lua_type(L, 4) == LUA_TSTRING) {
		size_t length;
		const char *guid = lua_tolstring(L, 4, &length);
		retry.guid.emplace(guid, length);
	}
	std::string key = retry.record;
	key.push_back('\0');
	if (retry.guid)
		key += *retry.guid;
	if (context->retries.find(key) != context->retries.end())
		return boolean_result(L, true);
	if (context->retries.size() >= 512)
		return boolean_result(L, false);
	context->retries.emplace(std::move(key), std::move(retry));
	return boolean_result(L, true);
}

int ModApiFmMob::l_native_earth_citizen_retry_rollbacks(lua_State *L)
{
	auto *context = static_cast<RollbackContext *>(
			luaL_checkudata(L, 1, rollback_context_metatable));
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	std::vector<std::string> keys;
	keys.reserve(std::min<size_t>(64, context->retries.size()));
	for (const auto &entry : context->retries) {
		if (keys.size() >= 64)
			break;
		keys.push_back(entry.first);
	}
	for (const auto &key : keys) {
		const auto entry = context->retries.find(key);
		if (entry == context->retries.end())
			continue;
		const RollbackRetry retry = entry->second;
		const auto current = read_record(L, 2, retry.record);
		if (!current)
			continue;
		const bool intent = *current == retry.marker;
		bool cleanup_ready = intent || current->empty();
		if (!cleanup_ready) {
			context->retries.erase(key);
			continue;
		}
		bool mapping_ready = !retry.guid;
		if (retry.guid) {
			const std::string mapping_key = "citizen_guid:" + *retry.guid;
			const auto mapping = read_record(L, 2, mapping_key);
			if (mapping && *mapping != retry.record)
				mapping_ready = true;
			else if (mapping)
				mapping_ready = write_record(L, 3, mapping_key, "");
		}
		if (intent && mapping_ready)
			cleanup_ready = write_record(L, 3, retry.record, "");
		if (cleanup_ready && mapping_ready)
			context->retries.erase(key);
	}
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_queue_death(lua_State *L)
{
	auto *context = static_cast<RollbackContext *>(
			luaL_checkudata(L, 1, rollback_context_metatable));
	size_t guid_length, record_length, marker_length;
	const char *guid_data = luaL_checklstring(L, 2, &guid_length);
	const char *record_data = luaL_checklstring(L, 3, &record_length);
	const char *marker_data = luaL_checklstring(L, 4, &marker_length);
	const std::string guid(guid_data, guid_length);
	if (context->deaths.find(guid) != context->deaths.end())
		return boolean_result(L, true);
	if (context->deaths.size() >= 512)
		return boolean_result(L, false);
	context->deaths.emplace(guid, DeathRetry{std::string(record_data, record_length),
										  std::string(marker_data, marker_length)});
	return boolean_result(L, true);
}

int ModApiFmMob::l_native_earth_citizen_retry_deaths(lua_State *L)
{
	auto *context = static_cast<RollbackContext *>(
			luaL_checkudata(L, 1, rollback_context_metatable));
	for (int i = 2; i <= 4; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	std::vector<std::string> keys;
	keys.reserve(std::min<size_t>(64, context->deaths.size()));
	for (const auto &entry : context->deaths) {
		if (keys.size() >= 64)
			break;
		keys.push_back(entry.first);
	}
	for (const auto &guid : keys) {
		const auto entry = context->deaths.find(guid);
		if (entry == context->deaths.end())
			continue;
		const DeathRetry retry = entry->second;
		const auto current = read_record(L, 2, retry.record);
		if (!current)
			continue;
		bool record_ready = false;
		if (*current == "citizen:v1:" + guid)
			record_ready = write_record(L, 3, retry.record, retry.marker);
		else if (*current == retry.marker)
			record_ready = true;
		else {
			context->deaths.erase(guid);
			continue;
		}
		if (!record_ready)
			continue;
		const bool index_cleared = write_record(L, 3, "citizen_guid:" + guid, "");
		lua_pushvalue(L, 4);
		const std::string home_key =
				retry.record.size() >= 8 ? retry.record.substr(8) : "";
		lua_pushlstring(L, home_key.data(), home_key.size());
		lua_pushlstring(L, guid.data(), guid.size());
		lua_call(L, 2, 1);
		const bool meal_cleared = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (index_cleared && meal_cleared)
			context->deaths.erase(guid);
	}
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_on_death(lua_State *L)
{
	if (lua_isnil(L, 1))
		return 0;
	luaL_checkudata(L, 2, rollback_context_metatable);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	lua_pushcfunction(L, l_get_native_mob_identity);
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1))
		return 0;
	const int info = lua_gettop(L);
	lua_getfield(L, info, "name");
	const char *name = lua_tostring(L, -1);
	const bool is_citizen = name && std::string_view(name) == "freeminer:npc";
	lua_pop(L, 1);
	if (!is_citizen)
		return 0;
	lua_getfield(L, info, "guid");
	size_t guid_length = 0;
	const char *guid_data =
			lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &guid_length) : nullptr;
	if (!guid_data || guid_length == 0 || guid_length > 128)
		return 0;
	const std::string guid(guid_data, guid_length);
	lua_pop(L, 1);
	const std::string mapping_key = "citizen_guid:" + guid;
	auto record = read_record(L, 3, mapping_key);
	if ((!record || record->empty()) && lua_isfunction(L, 5)) {
		lua_getfield(L, info, "home");
		if (lua_istable(L, -1)) {
			lua_pushvalue(L, 5);
			lua_pushvalue(L, -2);
			lua_pushlstring(L, guid.data(), guid.size());
			lua_call(L, 2, 1);
			if (lua_type(L, -1) == LUA_TSTRING) {
				size_t length;
				const char *value = lua_tolstring(L, -1, &length);
				record.emplace(value, length);
				lua_pushcfunction(L, l_native_earth_citizen_persist_identity);
				lua_pushvalue(L, -2);
				lua_pushlstring(L, guid.data(), guid.size());
				lua_pushvalue(L, 3);
				lua_pushvalue(L, 4);
				lua_call(L, 4, 0);
			} else {
				record.reset();
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (!record || record->size() <= 8 || record->size() > 256 ||
			record->compare(0, 8, "citizen:") != 0)
		return 0;
	for (size_t i = 8; i < record->size(); ++i) {
		const unsigned char ch = (*record)[i];
		if (!std::isalnum(ch) && ch != ':' && ch != '_' && ch != '-')
			return 0;
	}
	const auto current = read_record(L, 3, *record);
	if (!current || *current != "citizen:v1:" + guid)
		return 0;
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env)
		return 0;
	const std::string missing = "missing:" + std::to_string(env->getGameTime());
	auto queue = [&]() {
		lua_pushcfunction(L, l_native_earth_citizen_queue_death);
		lua_pushvalue(L, 2);
		lua_pushlstring(L, guid.data(), guid.size());
		lua_pushlstring(L, record->data(), record->size());
		lua_pushlstring(L, missing.data(), missing.size());
		lua_call(L, 4, 1);
		const bool queued = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return queued;
	};
	if (!write_record(L, 4, *record, missing)) {
		if (!queue())
			errorstream << "[freeminer_earth_mobs] death record retry queue is full"
						<< std::endl;
		return 0;
	}
	bool clean = write_record(L, 4, mapping_key, "");
	const std::string home_key = record->substr(8);
	if (clean) {
		lua_pushvalue(L, 6);
		lua_pushlstring(L, home_key.data(), home_key.size());
		lua_pushlstring(L, guid.data(), guid.size());
		lua_call(L, 2, 1);
		clean = lua_toboolean(L, -1);
		lua_pop(L, 1);
	}
	if (!clean && !queue())
		errorstream << "[freeminer_earth_mobs] death cleanup retry queue is full"
					<< std::endl;
	actionstream << "[freeminer_earth_mobs] retired citizen " << guid
				 << " after death; source=" << home_key << std::endl;
	return 0;
}
