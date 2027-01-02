// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_citizen_lifecycle_common.h"

int ModApiFmMob::l_native_earth_citizen_persist_identity(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING)
		return boolean_result(L, false);
	size_t key_length, guid_length;
	const char *key_data = lua_tolstring(L, 1, &key_length);
	const char *guid_data = lua_tolstring(L, 2, &guid_length);
	if (guid_length == 0 || guid_length > 128)
		return boolean_result(L, false);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	const std::string key(key_data, key_length), guid(guid_data, guid_length);
	const std::string mapping_key = "citizen_guid:" + guid;
	const auto previous = read_record(L, 3, mapping_key);
	if (!previous || (!previous->empty() && *previous != key))
		return boolean_result(L, false);
	if (!write_record(L, 4, key, "citizen:v1:" + guid))
		return boolean_result(L, false);
	return boolean_result(L, *previous == key || write_record(L, 4, mapping_key, key));
}

int ModApiFmMob::l_native_earth_citizen_spawn_marker_ready(lua_State *L)
{
	size_t key_length = 0, record_length = 0;
	const char *key_data = luaL_checklstring(L, 1, &key_length);
	const char *record_data = luaL_checklstring(L, 2, &record_length);
	luaL_checknumber(L, 4);
	luaL_checknumber(L, 5);
	luaL_checknumber(L, 6);
	for (int index = 7; index <= 9; ++index)
		luaL_checktype(L, index, LUA_TFUNCTION);
	const std::string key(key_data, key_length);
	std::string saved(record_data, record_length);
	const auto now = static_cast<long long>(lua_tonumber(L, 4));
	const auto respawn_delay = static_cast<long long>(lua_tonumber(L, 5));
	const auto retry_delay = static_cast<long long>(lua_tonumber(L, 6));
	std::optional<std::string> recovered_guid;
	if (lua_istable(L, 3)) {
		lua_getfield(L, 3, "guid");
		if (lua_type(L, -1) == LUA_TSTRING) {
			size_t length = 0;
			const char *data = lua_tolstring(L, -1, &length);
			recovered_guid.emplace(data, length);
		}
		lua_pop(L, 1);
	}
	auto persist = [&](const std::string &guid) {
		lua_pushvalue(L, 9);
		lua_pushlstring(L, key.data(), key.size());
		lua_pushlstring(L, guid.data(), guid.size());
		lua_call(L, 2, 1);
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	auto parse_timestamp =
			[](const std::string &record,
					const std::string &prefix) -> std::optional<long long> {
		if (record.compare(0, prefix.size(), prefix) != 0 ||
				record.size() <= prefix.size())
			return std::nullopt;
		long long value = 0;
		for (std::size_t i = prefix.size(); i < record.size(); ++i) {
			const unsigned char ch = static_cast<unsigned char>(record[i]);
			if (!std::isdigit(ch) ||
					value > (std::numeric_limits<long long>::max() - (ch - '0')) / 10)
				return std::nullopt;
			value = value * 10 + (ch - '0');
		}
		return value;
	};
	auto clear_record = [&]() { return write_record(L, 8, key, ""); };

	const std::string rollback_prefix = "rollback:v1:";
	std::optional<std::string> rollback_guid;
	if (saved.compare(0, rollback_prefix.size(), rollback_prefix) == 0 &&
			saved.size() > rollback_prefix.size()) {
		const std::string suffix = saved.substr(rollback_prefix.size());
		if (suffix.find(':') == std::string::npos)
			rollback_guid = suffix;
	}
	if (rollback_guid) {
		if (lua_istable(L, 3)) {
			if (*rollback_guid != "-" && *rollback_guid != recovered_guid.value_or(""))
				return boolean_result(L, false);
			if (!recovered_guid || recovered_guid->empty() ||
					recovered_guid->size() > 128)
				return boolean_result(L, false);
			persist(*recovered_guid);
			return boolean_result(L, false);
		}
		if (*rollback_guid != "-") {
			const std::string mapping_key = "citizen_guid:" + *rollback_guid;
			const auto mapping = read_record(L, 7, mapping_key);
			if (!mapping || (!mapping->empty() && *mapping != key))
				return boolean_result(L, false);
			if (*mapping == key && !write_record(L, 8, mapping_key, ""))
				return boolean_result(L, false);
		}
		if (!clear_record())
			return boolean_result(L, false);
		saved.clear();
	}

	if (lua_istable(L, 3)) {
		if (recovered_guid && !recovered_guid->empty() && recovered_guid->size() <= 128)
			persist(*recovered_guid);
		else if (saved.empty() || saved.compare(0, 8, "pending:") == 0)
			write_record(L, 8, key, "1");
		return boolean_result(L, false);
	}

	if (const auto missing_since = parse_timestamp(saved, "missing:")) {
		if (now < *missing_since || now - *missing_since < respawn_delay)
			return boolean_result(L, false);
		if (!clear_record())
			return boolean_result(L, false);
	} else if (const auto pending_since = parse_timestamp(saved, "pending:")) {
		if (now < *pending_since || now - *pending_since < retry_delay)
			return boolean_result(L, false);
		if (!clear_record())
			return boolean_result(L, false);
	} else if (!saved.empty()) {
		return boolean_result(L, false);
	}
	return boolean_result(L, true);
}

int ModApiFmMob::l_native_earth_citizen_spawn_pedestrian(lua_State *L)
{
	luaL_checkstack(L, 48, "Earth citizen spawn stack");
	luaL_checktype(L, 1, LUA_TTABLE); // Anchor entry.
	luaL_checktype(L, 2, LUA_TTABLE); // Nearby anchors.
	luaL_checktype(L, 3, LUA_TTABLE); // Route actors.
	luaL_checknumber(L, 4);			  // Current route actor count.
	luaL_checknumber(L, 5);			  // Route actor limit.
	luaL_checknumber(L, 6);			  // Marker retry delay.
	luaL_checktype(L, 7, LUA_TTABLE); // Runtime dependencies.

	const int deps = 7;
	auto push_dep = [&](const char *name) { lua_getfield(L, deps, name); };
	lua_getfield(L, 1, "anchor");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, 4);
		return 2;
	}
	const int anchor = lua_gettop(L);
	lua_getfield(L, 1, "key");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, 4);
		return 2;
	}
	const int anchor_key = lua_gettop(L);
	lua_pushliteral(L, "citizen:");
	lua_pushvalue(L, anchor_key);
	lua_concat(L, 2);
	const int record_key = lua_gettop(L);

	push_dep("read_spawn_record");
	lua_pushvalue(L, record_key);
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, 4);
		return 2;
	}
	const int saved_record = lua_gettop(L);

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_gametime");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_call(L, 0, 1);
		lua_pushnumber(L, std::floor(lua_tonumber(L, -1)));
		lua_replace(L, -2);
	} else {
		lua_pop(L, 1);
		lua_getglobal(L, "os");
		lua_getfield(L, -1, "time");
		lua_remove(L, -2);
		lua_call(L, 0, 1);
	}
	const int now = lua_gettop(L);
	push_dep("bounded_integer_setting");
	lua_pushliteral(L, "fm_earth_mob_wildlife_respawn_seconds");
	lua_pushinteger(L, 1800);
	lua_pushinteger(L, 60);
	lua_pushinteger(L, 604800);
	lua_call(L, 4, 1);
	const int respawn_delay = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_citizen_spawn_marker_ready);
	lua_pushvalue(L, record_key);
	lua_pushvalue(L, saved_record);
	push_dep("find_native_mob_at_home");
	lua_getfield(L, anchor, "pos");
	lua_pushliteral(L, "freeminer:npc");
	lua_getfield(L, anchor, "pos");
	lua_call(L, 3, 1);
	const int recovered = lua_gettop(L);
	if (lua_isnil(L, recovered)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, 4);
		return 2;
	}
	lua_pushvalue(L, now);
	lua_pushvalue(L, respawn_delay);
	lua_pushvalue(L, 6);
	push_dep("read_spawn_record");
	push_dep("write_spawn_record");
	push_dep("persist_citizen_identity");
	lua_call(L, 9, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, 4);
		return 2;
	}
	lua_pop(L, 1);

	lua_createtable(L, 0, 3);
	const int position = lua_gettop(L);
	lua_getfield(L, anchor, "pos");
	const int anchor_position = lua_gettop(L);
	for (const char *axis : {"x", "z"}) {
		lua_getfield(L, anchor_position, axis);
		lua_setfield(L, position, axis);
	}
	lua_getfield(L, anchor_position, "y");
	lua_pushnumber(L, lua_tonumber(L, -1) + 0.4);
	lua_remove(L, -2);
	lua_setfield(L, position, "y");
	lua_pop(L, 1);

	push_dep("check_site");
	lua_pushvalue(L, anchor);
	lua_pushliteral(L, "");
	lua_pushliteral(L, "freeminer:npc");
	lua_pushvalue(L, position);
	lua_call(L, 4, 1);
	const bool valid_site = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!valid_site) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, 4);
		return 2;
	}

	push_dep("schedule_state");
	lua_pushvalue(L, position);
	lua_getfield(L, anchor, "longitude");
	lua_call(L, 2, 3);
	const int schedule = lua_gettop(L) - 2;
	const int roam_radius = schedule + 1;
	lua_pushvalue(L, schedule);
	lua_pushliteral(L, "home");
	const bool is_home = lua_rawequal(L, -1, -2) != 0;
	lua_pop(L, 2);

	int target = 0;
	int target_key = 0;
	int target_route_id = 0;
	if (is_home) {
		lua_getfield(L, anchor, "pos");
		target = lua_gettop(L);
		lua_pushvalue(L, anchor_key);
		target_key = lua_gettop(L);
	} else {
		push_dep("route_target");
		lua_getfield(L, anchor, "pos");
		lua_pushvalue(L, 2);
		lua_pushvalue(L, anchor_key);
		lua_getfield(L, anchor, "pos");
		lua_pushvalue(L, roam_radius);
		lua_getfield(L, anchor, "route_id");
		push_dep("route_component_for");
		lua_getfield(L, anchor, "pos");
		lua_getfield(L, anchor, "route_id");
		lua_call(L, 2, 1);
		lua_call(L, 7, 4);
		target = lua_gettop(L) - 3;
		target_key = target + 1;
		target_route_id = target + 3;
		if (lua_isnil(L, target)) {
			lua_pushboolean(L, false);
			lua_pushvalue(L, 4);
			return 2;
		}
	}

	lua_pushcfunction(L, l_native_earth_citizen_insert);
	lua_pushvalue(L, record_key);
	lua_pushliteral(L, "pending:");
	lua_pushvalue(L, now);
	lua_concat(L, 2);
	lua_pushvalue(L, position);
	lua_pushliteral(L, "freeminer:npc");
	lua_createtable(L, 0, 2);
	lua_pushliteral(L, "Citizen ");
	lua_pushvalue(L, anchor_key);
	lua_concat(L, 2);
	lua_setfield(L, -2, "npc_display_name");
	lua_pushvalue(L, anchor_key);
	lua_setfield(L, -2, "earth_home_key");
	lua_getfield(L, anchor, "pos");
	lua_setfield(L, -2, "home");
	if (target)
		lua_pushvalue(L, target);
	else
		lua_pushnil(L);
	push_dep("same_pos");
	if (target)
		lua_pushvalue(L, target);
	else
		lua_pushnil(L);
	lua_getfield(L, anchor, "pos");
	lua_call(L, 2, 1);
	for (const char *name : {"read_spawn_record", "write_spawn_record", "add_native_mob",
				 "set_native_mob_task_target", "get_native_mob_identity",
				 "rollback_citizen_spawn"})
		push_dep(name);
	lua_call(L, 13, 1);
	if (!lua_isuserdata(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, 4);
		return 2;
	}
	const int object = lua_gettop(L);

	lua_pushcfunction(L, l_native_earth_citizen_attach_route_actor);
	lua_pushvalue(L, object);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 1);
	if (target)
		lua_pushvalue(L, target);
	else
		lua_pushnil(L);
	if (target_key)
		lua_pushvalue(L, target_key);
	else
		lua_pushnil(L);
	if (target_route_id)
		lua_pushvalue(L, target_route_id);
	else
		lua_pushnil(L);
	lua_pushvalue(L, schedule);
	if (target) {
		push_dep("same_pos");
		lua_pushvalue(L, target);
		lua_getfield(L, anchor, "pos");
		lua_call(L, 2, 1);
	} else {
		lua_pushboolean(L, false);
	}
	for (const char *name :
			{"citizen_workplace_kind", "route_component_for", "work_shift_for"})
		push_dep(name);
	lua_call(L, 13, 1);
	lua_pushboolean(L, true);
	lua_insert(L, -2);
	return 2;
}

int ModApiFmMob::l_native_earth_citizen_insert(lua_State *L)
{
	size_t key_length = 0, pending_length = 0;
	const char *key_data = luaL_checklstring(L, 1, &key_length);
	const char *pending_data = luaL_checklstring(L, 2, &pending_length);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TSTRING);
	luaL_checktype(L, 5, LUA_TTABLE);
	luaL_checktype(L, 6, LUA_TTABLE);
	for (int index = 8; index <= 13; ++index)
		luaL_checktype(L, index, LUA_TFUNCTION);
	const std::string key(key_data, key_length), pending(pending_data, pending_length);
	if (!write_record(L, 9, key, pending)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 10);
	for (int index = 3; index <= 5; ++index)
		lua_pushvalue(L, index);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		errorstream << "[freeminer_earth_mobs] uncertain citizen spawn at " << key
					<< "; retaining pending marker" << std::endl;
		lua_pushnil(L);
		return 1;
	}
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		const auto current = read_record(L, 8, key);
		if (current && *current == pending && !write_record(L, 9, key, ""))
			errorstream
					<< "[freeminer_earth_mobs] could not clear rejected citizen spawn marker at "
					<< key << std::endl;
		lua_pushnil(L);
		return 1;
	}
	const int object = lua_gettop(L);
	if (!lua_toboolean(L, 7)) {
		lua_pushvalue(L, 11);
		lua_pushvalue(L, object);
		lua_pushvalue(L, 6);
		lua_pushnumber(L, 1.5);
		lua_call(L, 3, 1);
		const bool target_set = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!target_set) {
			lua_pushvalue(L, 13);
			lua_pushvalue(L, 1);
			lua_pushvalue(L, 2);
			lua_pushnil(L);
			lua_pushvalue(L, object);
			lua_call(L, 4, 0);
			lua_pushnil(L);
			return 1;
		}
	}
	lua_pushvalue(L, 12);
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	std::optional<std::string> guid;
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "guid");
		if (lua_type(L, -1) == LUA_TSTRING) {
			size_t guid_length = 0;
			const char *guid_data = lua_tolstring(L, -1, &guid_length);
			guid.emplace(guid_data, guid_length);
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	auto rollback = [&]() {
		lua_pushvalue(L, 13);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		if (guid)
			lua_pushlstring(L, guid->data(), guid->size());
		else
			lua_pushnil(L);
		lua_pushvalue(L, object);
		lua_call(L, 4, 0);
	};
	if (!guid || guid->empty() || guid->size() > 128) {
		rollback();
		lua_pushnil(L);
		return 1;
	}
	if (!write_record(L, 9, key, "citizen:v1:" + *guid) ||
			!write_record(L, 9, "citizen_guid:" + *guid, key)) {
		rollback();
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, object);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_reconcile_route_actor(lua_State *L)
{
	luaL_checkstack(L, 32, "Earth citizen route actor stack");
	luaL_checktype(L, 1, LUA_TUSERDATA);
	luaL_checktype(L, 2, LUA_TTABLE);
	for (int index = 10; index <= 15; ++index)
		luaL_checktype(L, index, LUA_TFUNCTION);
	int route_actor_count = static_cast<int>(lua_tointeger(L, 3));
	const int route_actor_limit = static_cast<int>(lua_tointeger(L, 4));
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 1);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	int active_route = lua_gettop(L);
	bool stale_route = false;
	if (lua_istable(L, active_route)) {
		lua_pushcfunction(L, l_native_earth_citizen_route_identity_stale);
		lua_pushvalue(L, active_route);
		for (int index = 5; index <= 8; ++index)
			lua_pushvalue(L, index);
		lua_call(L, 5, 1);
		stale_route = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	if (stale_route) {
		lua_pushvalue(L, 15);
		lua_pushvalue(L, 1);
		lua_pushnil(L);
		lua_call(L, 2, 1);
		lua_pop(L, 1);
		lua_getfield(L, active_route, "sleep_hidden");
		const bool sleep_hidden = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (sleep_hidden) {
			lua_getfield(L, 1, "set_properties");
			lua_pushvalue(L, 1);
			lua_newtable(L);
			lua_pushboolean(L, true);
			lua_setfield(L, -2, "is_visible");
			if (lua_pcall(L, 2, 0, 0) != 0)
				lua_pop(L, 1);
		}
		lua_pushvalue(L, 14);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, active_route);
		lua_call(L, 2, 1);
		if (lua_toboolean(L, -1))
			route_actor_count = std::max(0, route_actor_count - 1);
		lua_pop(L, 1);
		lua_pushnil(L);
		active_route = lua_gettop(L);
	}

	if (lua_istable(L, 5) && !lua_toboolean(L, active_route) &&
			route_actor_count < route_actor_limit) {
		lua_getfield(L, 5, "anchor");
		const int anchor = lua_gettop(L);
		if (lua_istable(L, anchor)) {
			lua_pushvalue(L, 10);
			lua_pushvalue(L, 9);
			lua_getfield(L, anchor, "longitude");
			lua_call(L, 2, 1);
			const int schedule = lua_gettop(L);

			lua_pushvalue(L, 11);
			lua_getfield(L, 5, "key");
			lua_getfield(L, anchor, "pos");
			lua_getfield(L, anchor, "route_id");
			lua_pushvalue(L, 12);
			lua_getfield(L, anchor, "pos");
			lua_getfield(L, anchor, "route_id");
			lua_call(L, 2, 1);
			lua_call(L, 4, 2);
			const int workplace_kind = lua_gettop(L) - 1;
			const int workplace_available = lua_gettop(L);

			lua_pushvalue(L, 13);
			lua_getfield(L, 5, "key");
			lua_pushvalue(L, workplace_kind);
			lua_pushvalue(L, workplace_available);
			lua_call(L, 3, 1);
			const int work_shift = lua_gettop(L);

			lua_newtable(L);
			const int route = lua_gettop(L);
			lua_getfield(L, anchor, "pos");
			lua_setfield(L, route, "home");
			lua_getfield(L, 5, "key");
			lua_setfield(L, route, "home_key");
			lua_getfield(L, anchor, "pos");
			lua_setfield(L, route, "anchor");
			lua_getfield(L, 5, "key");
			lua_setfield(L, route, "key");
			lua_getfield(L, anchor, "route_id");
			lua_pushvalue(L, -1);
			lua_setfield(L, route, "home_route_id");
			lua_setfield(L, route, "route_id");
			lua_getfield(L, anchor, "longitude");
			lua_setfield(L, route, "longitude");
			lua_pushvalue(L, schedule);
			lua_setfield(L, route, "schedule");
			lua_pushinteger(L, 0);
			lua_setfield(L, route, "retry");
			lua_pushvalue(L, workplace_kind);
			lua_setfield(L, route, "workplace_kind");
			lua_pushvalue(L, work_shift);
			lua_setfield(L, route, "work_shift");
			lua_pushvalue(L, 2);
			lua_pushvalue(L, 1);
			lua_pushvalue(L, route);
			lua_settable(L, -3);
			route_actor_count++;
		}
	}
	lua_pushinteger(L, route_actor_count);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_attach_route_actor(lua_State *L)
{
	luaL_checkstack(L, 24, "Earth citizen route actor attach stack");
	luaL_checktype(L, 1, LUA_TUSERDATA);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	luaL_checktype(L, 6, LUA_TTABLE);
	for (int index = 11; index <= 13; ++index)
		luaL_checktype(L, index, LUA_TFUNCTION);
	int route_actor_count = static_cast<int>(lua_tointeger(L, 3));
	if (route_actor_count >= static_cast<int>(lua_tointeger(L, 4))) {
		lua_pushinteger(L, route_actor_count);
		return 1;
	}
	lua_getfield(L, 5, "anchor");
	const int anchor = lua_gettop(L);
	if (!lua_istable(L, anchor)) {
		lua_pushinteger(L, route_actor_count);
		return 1;
	}
	lua_pushvalue(L, 11);
	lua_getfield(L, 5, "key");
	lua_getfield(L, anchor, "pos");
	lua_getfield(L, anchor, "route_id");
	lua_pushvalue(L, 12);
	lua_getfield(L, anchor, "pos");
	lua_getfield(L, anchor, "route_id");
	lua_call(L, 2, 1);
	lua_call(L, 4, 2);
	const int workplace_kind = lua_gettop(L) - 1;
	const int workplace_available = lua_gettop(L);
	lua_pushvalue(L, 13);
	lua_getfield(L, 5, "key");
	lua_pushvalue(L, workplace_kind);
	lua_pushvalue(L, workplace_available);
	lua_call(L, 3, 1);
	const int work_shift = lua_gettop(L);
	lua_createtable(L, 0, 12);
	const int route = lua_gettop(L);
	lua_getfield(L, anchor, "pos");
	lua_setfield(L, route, "home");
	lua_getfield(L, 5, "key");
	lua_setfield(L, route, "home_key");
	lua_getfield(L, anchor, "route_id");
	lua_pushvalue(L, -1);
	lua_setfield(L, route, "home_route_id");
	lua_setfield(L, route, "route_id");
	if (lua_toboolean(L, 8))
		lua_pushvalue(L, 8);
	else
		lua_getfield(L, anchor, "route_id");
	lua_setfield(L, route, "route_id");
	lua_getfield(L, anchor, "longitude");
	lua_setfield(L, route, "longitude");
	lua_pushvalue(L, 6);
	lua_setfield(L, route, "anchor");
	lua_pushvalue(L, 7);
	lua_setfield(L, route, "key");
	if (!lua_toboolean(L, 10))
		lua_pushvalue(L, 6);
	else
		lua_pushnil(L);
	lua_setfield(L, route, "destination");
	lua_pushvalue(L, 9);
	lua_setfield(L, route, "schedule");
	lua_pushinteger(L, 0);
	lua_setfield(L, route, "retry");
	lua_pushvalue(L, workplace_kind);
	lua_setfield(L, route, "workplace_kind");
	lua_pushvalue(L, work_shift);
	lua_setfield(L, route, "work_shift");
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, route);
	lua_settable(L, -3);
	++route_actor_count;
	lua_pushinteger(L, route_actor_count);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_population_count(lua_State *L)
{
	luaL_checkstack(L, 40, "Earth citizen population count stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	for (int index : {7, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19})
		luaL_checktype(L, index, LUA_TFUNCTION);
	int route_actor_count = static_cast<int>(lua_tointeger(L, 5));
	int count = 0;
	int objects = 0;
	bool indexed_query = false;
	lua_createtable(L, 0, 0);
	const int home_anchors = lua_gettop(L);
	for (std::size_t i = 1; i <= lua_objlen(L, 2); ++i) {
		lua_rawgeti(L, 2, static_cast<int>(i));
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		const int entry = lua_gettop(L);
		if (!lua_istable(L, entry)) {
			lua_settop(L, home_anchors);
			continue;
		}
		lua_getfield(L, entry, "key");
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_settop(L, home_anchors);
			continue;
		}
		size_t key_length = 0;
		const char *key_data = lua_tolstring(L, -1, &key_length);
		const std::string anchor_key(key_data, key_length);
		lua_getfield(L, entry, "anchor");
		const int anchor = lua_gettop(L);
		if (!lua_istable(L, anchor)) {
			lua_settop(L, home_anchors);
			continue;
		}
		lua_getfield(L, anchor, "pos");
		const int home = lua_gettop(L);
		if (!lua_istable(L, home)) {
			lua_settop(L, home_anchors);
			continue;
		}
		const std::string record_key = "citizen:" + anchor_key;
		lua_pushvalue(L, 7);
		lua_pushlstring(L, record_key.data(), record_key.size());
		lua_call(L, 1, 1);
		const int record = lua_gettop(L);
		if (!lua_toboolean(L, record) ||
				(lua_type(L, record) == LUA_TSTRING && lua_objlen(L, record) == 0)) {
			lua_settop(L, home_anchors);
			continue;
		}
		lua_pushvalue(L, 19);
		lua_pushvalue(L, home);
		lua_call(L, 1, 1);
		const int position_key = lua_gettop(L);
		lua_pushvalue(L, home_anchors);
		lua_pushvalue(L, position_key);
		lua_gettable(L, -2);
		lua_remove(L, -2);
		int candidates = lua_gettop(L);
		if (!lua_istable(L, candidates)) {
			lua_pop(L, 1);
			lua_createtable(L, 0, 0);
			candidates = lua_gettop(L);
			lua_pushvalue(L, home_anchors);
			lua_pushvalue(L, position_key);
			lua_pushvalue(L, candidates);
			lua_settable(L, -3);
			lua_pop(L, 1);
		}
		lua_createtable(L, 0, 2);
		lua_pushvalue(L, entry);
		lua_setfield(L, -2, "entry");
		lua_pushvalue(L, record);
		lua_setfield(L, -2, "record");
		const int candidate = static_cast<int>(lua_objlen(L, candidates) + 1);
		lua_rawseti(L, candidates, candidate);
		lua_settop(L, home_anchors);
	}

	auto valid_position = [&](int position, bool require_finite) {
		if (!lua_istable(L, position))
			return false;
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, position, axis);
			const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
							   (!require_finite || std::isfinite(lua_tonumber(L, -1)));
			lua_pop(L, 1);
			if (!valid)
				return false;
		}
		return true;
	};

	if (lua_isfunction(L, 8)) {
		lua_pushvalue(L, 8);
		lua_pushvalue(L, 1);
		lua_pushliteral(L, "freeminer:npc");
		lua_pushvalue(L, 3);
		if (lua_pcall(L, 3, 1, 0) == 0 && lua_istable(L, -1)) {
			const int nearby = lua_gettop(L);
			bool valid = true;
			for (std::size_t i = 1; i <= lua_objlen(L, nearby); ++i) {
				lua_rawgeti(L, nearby, static_cast<int>(i));
				if (lua_isnil(L, -1)) {
					lua_pop(L, 1);
					break;
				}
				const int record = lua_gettop(L);
				if (!lua_istable(L, record)) {
					valid = false;
					lua_pop(L, 1);
					break;
				}
				lua_getfield(L, record, "object");
				const bool object_valid = lua_type(L, -1) == LUA_TUSERDATA;
				lua_pop(L, 1);
				lua_getfield(L, record, "name");
				const bool name_valid =
						lua_type(L, -1) == LUA_TSTRING &&
						std::string(lua_tostring(L, -1)) == "freeminer:npc";
				lua_pop(L, 1);
				lua_getfield(L, record, "guid");
				const bool guid_valid = lua_type(L, -1) == LUA_TSTRING;
				lua_pop(L, 1);
				lua_getfield(L, record, "position");
				const bool position_valid = valid_position(-1, true);
				lua_pop(L, 1);
				lua_getfield(L, record, "home");
				const bool home_valid = valid_position(-1, true);
				lua_pop(L, 1);
				lua_pop(L, 1);
				if (!object_valid || !name_valid || !guid_valid || !position_valid ||
						!home_valid) {
					valid = false;
					break;
				}
			}
			if (valid) {
				objects = nearby;
				indexed_query = true;
			} else
				lua_pop(L, 1);
		} else if (lua_gettop(L) > 19) {
			lua_pop(L, 1);
		}
	}
	if (!objects) {
		lua_pushvalue(L, 9);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 3);
		lua_call(L, 2, 1);
		luaL_checktype(L, -1, LUA_TTABLE);
		objects = lua_gettop(L);
		if (lua_objlen(L, objects) > 128) {
			lua_pushinteger(L, 128);
			lua_pushinteger(L, route_actor_count);
			return 2;
		}
	}

	const std::size_t object_count = lua_objlen(L, objects);
	for (std::size_t i = 1; i <= object_count; ++i) {
		lua_rawgeti(L, objects, static_cast<int>(i));
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		const int record = lua_gettop(L);
		int object = record;
		int position = 0;
		int info = 0;
		if (indexed_query) {
			lua_getfield(L, record, "object");
			object = lua_gettop(L);
			lua_getfield(L, record, "position");
			position = lua_gettop(L);
			info = record;
		} else {
			lua_getfield(L, object, "get_pos");
			lua_pushvalue(L, object);
			lua_call(L, 1, 1);
			position = lua_gettop(L);
			if (lua_isnil(L, position)) {
				lua_settop(L, objects);
				continue;
			}
			lua_getfield(L, object, "is_player");
			lua_pushvalue(L, object);
			lua_call(L, 1, 1);
			const bool is_player = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (is_player) {
				lua_settop(L, objects);
				continue;
			}
			lua_pushvalue(L, 10);
			lua_pushvalue(L, object);
			lua_call(L, 1, 1);
			info = lua_gettop(L);
		}
		if (!lua_istable(L, info)) {
			lua_settop(L, objects);
			continue;
		}
		lua_getfield(L, info, "name");
		const bool citizen = lua_type(L, -1) == LUA_TSTRING &&
							 std::string(lua_tostring(L, -1)) == "freeminer:npc";
		lua_pop(L, 1);
		if (!citizen) {
			lua_settop(L, objects);
			continue;
		}
		++count;

		int candidates = 0;
		lua_getfield(L, info, "home");
		const int home = lua_gettop(L);
		if (valid_position(home, false)) {
			lua_pushvalue(L, 19);
			lua_pushvalue(L, home);
			lua_call(L, 1, 1);
			const int home_key = lua_gettop(L);
			lua_pushvalue(L, home_anchors);
			lua_pushvalue(L, home_key);
			lua_gettable(L, -2);
			lua_remove(L, -2);
			lua_remove(L, home_key);
			candidates = lua_gettop(L);
		}
		int entry = 0;
		int mismatch = 0;
		int mapping = 0;
		lua_getfield(L, info, "guid");
		const int guid = lua_gettop(L);
		const bool guid_valid = lua_type(L, guid) == LUA_TSTRING &&
								lua_objlen(L, guid) > 0 && lua_objlen(L, guid) <= 128;
		if (candidates && lua_istable(L, candidates) && guid_valid) {
			lua_pushcfunction(L, l_native_earth_citizen_reconcile_identity);
			lua_pushvalue(L, candidates);
			lua_pushvalue(L, guid);
			lua_pushvalue(L, 7);
			lua_pushvalue(L, 11);
			lua_call(L, 4, 3);
			entry = lua_gettop(L) - 2;
			mismatch = entry + 1;
			mapping = entry + 2;
			if (lua_isnil(L, entry) && !lua_isnil(L, mismatch)) {
				lua_pushvalue(L, 12);
				lua_pushliteral(L, "warning");
				lua_pushliteral(
						L, "[freeminer_earth_mobs] citizen identity mismatch at anchor ");
				lua_pushvalue(L, mismatch);
				lua_concat(L, 2);
				lua_call(L, 2, 0);
			}
		} else {
			lua_pushnil(L);
			entry = lua_gettop(L);
			lua_pushnil(L);
			mismatch = lua_gettop(L);
			lua_pushnil(L);
			mapping = lua_gettop(L);
		}

		lua_pushcfunction(L, l_native_earth_citizen_reconcile_route_actor);
		lua_pushvalue(L, object);
		lua_pushvalue(L, 4);
		lua_pushinteger(L, route_actor_count);
		lua_pushvalue(L, 6);
		lua_pushvalue(L, entry);
		if (candidates)
			lua_pushvalue(L, candidates);
		else
			lua_pushnil(L);
		lua_pushvalue(L, guid);
		lua_pushvalue(L, mapping);
		lua_pushvalue(L, position);
		for (int callback = 13; callback <= 18; ++callback)
			lua_pushvalue(L, callback);
		lua_call(L, 15, 1);
		route_actor_count = static_cast<int>(lua_tointeger(L, -1));
		lua_settop(L, objects);
	}
	lua_pushinteger(L, count);
	lua_pushinteger(L, route_actor_count);
	return 2;
}
