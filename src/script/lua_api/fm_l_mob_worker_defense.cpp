// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_worker_common.h"

int ModApiFmMob::l_native_mob_is_defense_threat(lua_State *L)
{
	luaL_checkstack(L, 24, "native defense threat check stack");
	if (!lua_istable(L, 1) || !lua_isuserdata(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int village = 1;
	const int object = 2;
	auto call_method = [&](const char *name) {
		lua_getfield(L, object, name);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_error(L);
			return false;
		}
		return true;
	};
	if (!call_method("is_player")) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool player = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (player) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!call_method("get_guid")) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool has_guid = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
	lua_pop(L, 1);
	if (!has_guid) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, object, "get_pos");
	const bool has_position_method = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (!has_position_method) {
		lua_pushboolean(L, false);
		return 1;
	}
	bool has_identity = push_core_function(L, "get_native_mob_identity");
	if (!has_identity)
		has_identity = push_core_function(L, "get_native_mob_info");
	int identity = 0;
	if (has_identity) {
		const int identity_callback = absolute_index(L, -1);
		lua_pushvalue(L, identity_callback);
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		identity = absolute_index(L, -1);
	} else {
		lua_pushnil(L);
		identity = absolute_index(L, -1);
	}
	if (!lua_istable(L, identity)) {
		lua_pop(L, 1);
		lua_newtable(L);
		identity = absolute_index(L, -1);
	}
	if (lua_istable(L, identity)) {
		lua_getfield(L, identity, "name");
		const bool is_villager =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == "freeminer_villagers:villager";
		lua_pop(L, 1);
		if (is_villager) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	int entity = 0;
	if (call_method("get_luaentity")) {
		if (lua_istable(L, -1))
			entity = absolute_index(L, -1);
	}
	if (entity) {
		lua_getfield(L, entity, "owner");
		const bool owned = !lua_isnil(L, -1) &&
						   !(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
		lua_pop(L, 1);
		lua_getfield(L, entity, "tamed");
		const bool tamed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, entity, "groups");
		const int groups = absolute_index(L, -1);
		bool friendly_group = false;
		if (lua_istable(L, groups)) {
			for (const char *name : {"tamed", "friendly"}) {
				lua_getfield(L, groups, name);
				const bool marked = lua_type(L, -1) == LUA_TBOOLEAN
											? lua_toboolean(L, -1) != 0
											: lua_type(L, -1) == LUA_TNUMBER &&
													  lua_tonumber(L, -1) > 0.0;
				lua_pop(L, 1);
				friendly_group = friendly_group || marked;
			}
		}
		lua_pop(L, 1);
		if (owned || tamed || friendly_group) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_getfield(L, village, "defense");
	const bool has_policy = lua_istable(L, -1);
	const int policy = absolute_index(L, -1);
	lua_getfield(L, identity, "name");
	const int name = absolute_index(L, -1);
	if (lua_type(L, name) == LUA_TSTRING) {
		if (has_policy) {
			lua_getfield(L, policy, "species");
			if (lua_istable(L, -1)) {
				lua_pushvalue(L, name);
				lua_gettable(L, -2);
				const bool enabled = lua_toboolean(L, -1) != 0;
				lua_pop(L, 2);
				if (enabled) {
					lua_pushboolean(L, true);
					return 1;
				}
			} else {
				lua_pop(L, 1);
			}
		} else {
			const std::string_view mob_name(lua_tostring(L, name));
			if (mob_name == "freeminer:wolf" || mob_name == "freeminer:snow_wolf") {
				lua_pushboolean(L, true);
				return 1;
			}
		}
	}
	if (entity) {
		lua_getfield(L, entity, "groups");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		const int groups = absolute_index(L, -1);
		if (has_policy) {
			lua_getfield(L, policy, "lua_groups");
			if (lua_istable(L, -1)) {
				const int allowed = absolute_index(L, -1);
				lua_pushnil(L);
				while (lua_next(L, allowed) != 0) {
					const bool enabled = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					if (enabled) {
						const int key = absolute_index(L, -1);
						lua_pushvalue(L, key);
						lua_gettable(L, groups);
						const bool group_matches =
								lua_type(L, -1) == LUA_TBOOLEAN
										? lua_toboolean(L, -1) != 0
										: lua_type(L, -1) == LUA_TNUMBER &&
												  lua_tonumber(L, -1) > 0.0;
						lua_pop(L, 1);
						lua_pushvalue(L, key);
						lua_gettable(L, entity);
						const bool entity_flag = lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
						if (group_matches || entity_flag) {
							lua_pushboolean(L, true);
							return 1;
						}
					}
				}
			}
			lua_pop(L, 1);
		} else {
			for (const char *group : {"monster", "hostile"}) {
				lua_getfield(L, groups, group);
				const bool group_matches = lua_type(L, -1) == LUA_TBOOLEAN
												   ? lua_toboolean(L, -1) != 0
												   : lua_type(L, -1) == LUA_TNUMBER &&
															 lua_tonumber(L, -1) > 0.0;
				lua_pop(L, 1);
				lua_getfield(L, entity, group);
				const bool entity_flag = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (group_matches || entity_flag) {
					lua_pushboolean(L, true);
					return 1;
				}
			}
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_defense_scan_candidates(lua_State *L)
{
	luaL_checkstack(L, 24, "native defense candidate scan stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2))
		return luaL_error(L, "invalid native defense scan arguments");
	const int village = 1;
	const int origin = 2;
	lua_newtable(L);
	const int result = absolute_index(L, -1);
	if (!push_core_function(L, "get_objects_inside_radius"))
		return 1;
	lua_pushvalue(L, origin);
	lua_pushnumber(L, 24.0);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const int objects = absolute_index(L, -1);
	if (!lua_istable(L, objects))
		return 1;
	struct Candidate
	{
		std::string guid;
		double distance;
		int object_ref;
		int position_ref;
	};
	std::vector<Candidate> candidates;
	const std::size_t object_count = std::min<std::size_t>(lua_objlen(L, objects), 4096);
	for (std::size_t index = 1; index <= object_count; ++index) {
		lua_rawgeti(L, objects, static_cast<int>(index));
		if (!lua_isuserdata(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int object = absolute_index(L, -1);
		lua_getfield(L, object, "get_guid");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		std::size_t guid_length = 0;
		const char *guid_text = lua_type(L, -1) == LUA_TSTRING
										? lua_tolstring(L, -1, &guid_length)
										: nullptr;
		if (!guid_text || guid_length == 0) {
			lua_pop(L, 2);
			continue;
		}
		const std::string guid(guid_text, guid_length);
		lua_pop(L, 1);
		if (!push_object_position(L, object)) {
			lua_pop(L, 2);
			continue;
		}
		const int position = absolute_index(L, -1);
		if (!call_core(L, "native_mob_is_defense_threat", {village, object}, 1))
			return lua_error(L);
		const bool is_threat = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!is_threat) {
			lua_pop(L, 2);
			continue;
		}
		if (!call_core(L, "line_of_sight", {origin, position}, 1))
			return lua_error(L);
		const bool visible = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!visible) {
			lua_pop(L, 2);
			continue;
		}
		double distance = 0.0;
		const char *axes[] = {"x", "y", "z"};
		for (const char *axis : axes) {
			lua_getfield(L, position, axis);
			const double target = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			lua_getfield(L, origin, axis);
			const double source = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			const double delta = target - source;
			distance += delta * delta;
		}
		lua_pushvalue(L, object);
		const int object_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_pushvalue(L, position);
		const int position_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		candidates.push_back({guid, distance, object_ref, position_ref});
		lua_pop(L, 2);
	}
	std::sort(candidates.begin(), candidates.end(),
			[](const Candidate &first, const Candidate &second) {
				if (first.distance != second.distance)
					return first.distance < second.distance;
				return first.guid < second.guid;
			});
	const std::size_t count = std::min<std::size_t>(candidates.size(), 64);
	for (std::size_t index = 0; index < count; ++index) {
		const Candidate &candidate = candidates[index];
		lua_createtable(L, 0, 3);
		const int entry = absolute_index(L, -1);
		lua_rawgeti(L, LUA_REGISTRYINDEX, candidate.object_ref);
		lua_setfield(L, entry, "object");
		lua_pushlstring(L, candidate.guid.data(), candidate.guid.size());
		lua_setfield(L, entry, "guid");
		lua_rawgeti(L, LUA_REGISTRYINDEX, candidate.position_ref);
		lua_setfield(L, entry, "pos");
		lua_rawseti(L, result, static_cast<int>(index + 1));
	}
	for (const Candidate &candidate : candidates) {
		luaL_unref(L, LUA_REGISTRYINDEX, candidate.object_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, candidate.position_ref);
	}
	return 1;
}

int ModApiFmMob::l_native_mob_worker_interrupt(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int worker = 1;
	const int api = 2;
	lua_getfield(L, worker, "travel");
	const int travel = absolute_index(L, -1);
	if (lua_istable(L, travel)) {
		lua_pushboolean(L, false);
		const int cancel_travel = absolute_index(L, -1);
		if (!call_api(L, api, "end_travel", {travel, cancel_travel}, 0))
			return lua_error(L);
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_setfield(L, worker, "travel");
	}
	lua_pop(L, 1);
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	if (!lua_isnil(L, object)) {
		lua_pushnil(L);
		const int clear_target = absolute_index(L, -1);
		if (!call_core(L, "set_native_mob_task_target", {object, clear_target}, 0))
			return lua_error(L);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_pushnil(L);
	lua_setfield(L, worker, "defense_target");
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_report_village_threat(lua_State *L)
{
	luaL_checkstack(L, 16, "native village threat report stack");
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isuserdata(L, 2) ||
			(!lua_isnoneornil(L, 3) && !lua_istable(L, 3))) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	const int base = lua_gettop(L);
	push_defense_runtime_state(L);
	const int state = absolute_index(L, -1);
	lua_getfield(L, state, "sightings");
	const int sightings = absolute_index(L, -1);
	lua_getfield(L, state, "alarm_save_warnings");
	const int warnings = absolute_index(L, -1);
	if (!call_core(L, "get_us_time", {}, 1))
		return lua_error(L);
	const double now = lua_isnumber(L, -1) ? lua_tonumber(L, -1) / 1000000.0 : 0.0;
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_mob_raise_village_alarm);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_isnoneornil(L, 3))
		lua_pushnil(L);
	else
		lua_pushvalue(L, 3);
	lua_pushvalue(L, sightings);
	lua_pushvalue(L, warnings);
	lua_pushnumber(L, now);
	if (lua_pcall(L, 6, 2, 0) != 0)
		return lua_error(L);
	const bool saved = lua_toboolean(L, -2) != 0;
	const bool warn = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	if (warn) {
		lua_pushliteral(L, "error");
		lua_pushfstring(L, "[freeminer_villagers] could not persist village alarm for %s",
				lua_tostring(L, 1));
		if (!call_core(L, "log", {base + 1, base + 2}, 0))
			lua_settop(L, base);
		else
			lua_settop(L, base);
	}
	lua_pushboolean(L, saved);
	return 1;
}

int ModApiFmMob::l_native_mob_raise_village_alarm(lua_State *L)
{
	luaL_checkstack(L, 24, "native village alarm update stack");
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isuserdata(L, 2) ||
			(!lua_isnil(L, 3) && !lua_istable(L, 3)) || !lua_istable(L, 4) ||
			!lua_istable(L, 5) || !lua_isnumber(L, 6)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	const int village_id = 1;
	const int object = 2;
	const int reported_position = 3;
	const int sightings = 4;
	const int warnings = 5;
	const int now = 6;
	lua_pushvalue(L, village_id);
	const int village_key = absolute_index(L, -1);
	lua_createtable(L, 3, 0);
	lua_pushliteral(L, "alarm");
	lua_rawseti(L, -2, 1);
	lua_pushliteral(L, "defense");
	lua_rawseti(L, -2, 2);
	lua_pushliteral(L, "meeting");
	lua_rawseti(L, -2, 3);
	const int requested_fields = absolute_index(L, -1);
	if (!call_core(L, "native_village_store_fields", {village_key, requested_fields}, 1))
		return lua_error(L);
	const int village = absolute_index(L, -1);
	if (!lua_istable(L, village)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	if (!call_core(L, "native_mob_is_defense_threat", {village, object}, 1))
		return lua_error(L);
	const bool threat = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!threat) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_getfield(L, object, "get_guid");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_pushvalue(L, object);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	const int guid = absolute_index(L, -1);
	if (lua_type(L, guid) != LUA_TSTRING || lua_objlen(L, guid) == 0) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	if (!push_object_position(L, object)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	const int current_position = absolute_index(L, -1);
	const int position =
			lua_toboolean(L, reported_position) ? reported_position : current_position;
	lua_getfield(L, village, "meeting");
	const int meeting = absolute_index(L, -1);
	lua_pushnumber(L, 64.0);
	const int radius = absolute_index(L, -1);
	if (!call_core(L, "native_village_near", {current_position, meeting, radius}, 1))
		return lua_error(L);
	const bool current_near = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!current_near) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	if (!call_core(L, "native_village_near", {position, meeting, radius}, 1))
		return lua_error(L);
	const bool report_near = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!report_near) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_pushvalue(L, village_id);
	lua_gettable(L, sightings);
	int entries = absolute_index(L, -1);
	if (!lua_istable(L, entries)) {
		lua_pop(L, 1);
		lua_newtable(L);
		entries = absolute_index(L, -1);
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, entries);
		lua_settable(L, sightings);
	}
	lua_createtable(L, 0, 3);
	const int sighting = absolute_index(L, -1);
	lua_pushvalue(L, object);
	lua_setfield(L, sighting, "object");
	lua_pushvalue(L, now);
	lua_setfield(L, sighting, "last_seen");
	auto copy_position = [&](int source) {
		lua_createtable(L, 0, 3);
		const int copy = absolute_index(L, -1);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, source, axis);
			lua_setfield(L, copy, axis);
		}
		return copy;
	};
	copy_position(position);
	lua_setfield(L, sighting, "last_pos");
	lua_pushvalue(L, guid);
	lua_pushvalue(L, sighting);
	lua_settable(L, entries);
	lua_getfield(L, village, "alarm");
	int alarm = absolute_index(L, -1);
	if (!lua_istable(L, alarm)) {
		lua_pop(L, 1);
		lua_createtable(L, 0, 3);
		alarm = absolute_index(L, -1);
		lua_pushvalue(L, now);
		lua_setfield(L, alarm, "since");
		lua_pushinteger(L, 0);
		lua_setfield(L, alarm, "reports");
	}
	lua_pushvalue(L, now);
	lua_setfield(L, alarm, "last_seen");
	copy_position(position);
	lua_setfield(L, alarm, "last_pos");
	lua_getfield(L, alarm, "reports");
	const lua_Number reports = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_pushnumber(L, reports + 1.0);
	lua_setfield(L, alarm, "reports");
	lua_pushvalue(L, alarm);
	lua_setfield(L, village, "alarm");
	lua_newtable(L);
	const int fields = absolute_index(L, -1);
	lua_pushvalue(L, alarm);
	lua_setfield(L, fields, "alarm");
	if (!call_core(L, "native_village_store_set_village_fields", {village_id, fields}, 1))
		return lua_error(L);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushvalue(L, village_id);
	if (saved) {
		lua_pushnil(L);
		lua_settable(L, warnings);
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_gettable(L, warnings);
	const bool warn = !lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (warn) {
		lua_pushvalue(L, village_id);
		lua_pushboolean(L, true);
		lua_settable(L, warnings);
	}
	lua_pushboolean(L, false);
	lua_pushboolean(L, warn);
	return 2;
}

int ModApiFmMob::l_native_mob_defense_prune_sightings(lua_State *L)
{
	luaL_checkstack(L, 24, "native defense sighting cleanup stack");
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_isnumber(L, 6)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	const int village_id = 1;
	const int village = 2;
	const int entries = 3;
	const int sightings = 4;
	const int warnings = 5;
	const double current_time = lua_tonumber(L, 6);
	lua_getfield(L, village, "meeting");
	const int meeting = absolute_index(L, -1);
	double latest = 0.0;
	lua_pushnil(L);
	while (lua_next(L, entries) != 0) {
		const int key = absolute_index(L, -2);
		const int entry = absolute_index(L, -1);
		const bool scan_marker = lua_type(L, key) == LUA_TSTRING &&
								 std::string_view(lua_tostring(L, key)) == "scan_at";
		bool remove = false;
		if (!scan_marker) {
			if (!lua_istable(L, entry)) {
				remove = true;
			} else {
				lua_getfield(L, entry, "object");
				const int object = absolute_index(L, -1);
				if (!lua_isuserdata(L, object)) {
					remove = true;
				} else {
					lua_getfield(L, object, "get_guid");
					if (!lua_isfunction(L, -1)) {
						remove = true;
						lua_pop(L, 1);
					} else {
						lua_pushvalue(L, object);
						if (lua_pcall(L, 1, 1, 0) != 0)
							return lua_error(L);
						const bool guid_matches =
								lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, key);
						lua_pop(L, 1);
						if (!guid_matches)
							remove = true;
					}
				}
				if (!remove) {
					if (!push_object_position(L, object)) {
						lua_pop(L, 1);
						remove = true;
					} else {
						const int position = absolute_index(L, -1);
						if (!call_core(L, "native_mob_is_defense_threat",
									{village, object}, 1))
							return lua_error(L);
						const bool threat = lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
						if (!threat) {
							remove = true;
						} else {
							if (!call_core(L, "native_village_near",
										{position, meeting, 28}, 1))
								return lua_error(L);
							remove = !lua_toboolean(L, -1);
							lua_pop(L, 1);
						}
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
			}
			double last_seen = 0.0;
			if (lua_istable(L, entry)) {
				lua_getfield(L, entry, "last_seen");
				last_seen = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
				lua_pop(L, 1);
			}
			if (current_time - last_seen > 10.0)
				remove = true;
			if (!remove && last_seen > latest)
				latest = last_seen;
			if (remove) {
				lua_pushvalue(L, key);
				lua_pushnil(L);
				lua_settable(L, entries);
			}
		}
		lua_pop(L, 1);
	}
	lua_createtable(L, 1, 0);
	lua_pushliteral(L, "alarm");
	lua_rawseti(L, -2, 1);
	const int alarm_fields = absolute_index(L, -1);
	if (!call_core(L, "native_village_store_fields", {village_id, alarm_fields}, 1))
		return lua_error(L);
	const int saved_village = absolute_index(L, -1);
	if (!lua_istable(L, saved_village)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_getfield(L, saved_village, "alarm");
	const int alarm = absolute_index(L, -1);
	double alarm_last_seen = 0.0;
	if (lua_istable(L, alarm)) {
		lua_getfield(L, alarm, "last_seen");
		alarm_last_seen = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
	}
	const bool expired = lua_istable(L, alarm) && latest == 0.0 &&
						 current_time - alarm_last_seen > 10.0;
	if (!expired) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	if (!call_core(L, "native_village_store_clear_fields", {village_id, alarm_fields}, 1))
		return lua_error(L);
	const bool cleared = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!cleared) {
		lua_pushvalue(L, village_id);
		lua_gettable(L, warnings);
		const bool warn = !lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (warn) {
			lua_pushvalue(L, village_id);
			lua_pushboolean(L, true);
			lua_settable(L, warnings);
		}
		lua_pushboolean(L, warn);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_pushvalue(L, village_id);
	lua_pushnil(L);
	lua_settable(L, warnings);
	lua_pushvalue(L, village_id);
	lua_pushnil(L);
	lua_settable(L, sightings);
	lua_pushboolean(L, false);
	lua_pushboolean(L, true);
	return 2;
}

int ModApiFmMob::l_native_mob_configure_defense(lua_State *L)
{
	luaL_checkstack(L, 20, "native defense configuration stack");
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	auto copy_members = [&](int source, int destination) {
		source = absolute_index(L, source);
		destination = absolute_index(L, destination);
		std::size_t count = 0;
		lua_pushnil(L);
		while (lua_next(L, source) != 0) {
			bool valid = lua_type(L, -2) == LUA_TSTRING && lua_isboolean(L, -1);
			std::size_t length = 0;
			const char *name = valid ? lua_tolstring(L, -2, &length) : nullptr;
			valid = valid && length > 0 && length <= 128 && ++count <= 16;
			for (std::size_t index = 0; valid && index < length; ++index) {
				const unsigned char character = static_cast<unsigned char>(name[index]);
				if (std::iscntrl(character) || std::isspace(character))
					valid = false;
			}
			if (!valid) {
				lua_pop(L, 2);
				return false;
			}
			if (lua_toboolean(L, -1)) {
				lua_pushvalue(L, -2);
				lua_pushboolean(L, true);
				lua_settable(L, destination);
			}
			lua_pop(L, 1);
		}
		return true;
	};
	lua_createtable(L, 0, 2);
	const int defense = absolute_index(L, -1);
	lua_createtable(L, 0, 16);
	const int species = absolute_index(L, -1);
	if (!copy_members(2, species)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_setfield(L, defense, "species");
	lua_createtable(L, 0, 16);
	const int lua_groups = absolute_index(L, -1);
	if (!copy_members(3, lua_groups)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_setfield(L, defense, "lua_groups");
	lua_createtable(L, 0, 1);
	const int fields = absolute_index(L, -1);
	lua_pushvalue(L, defense);
	lua_setfield(L, fields, "defense");
	if (!call_core(L, "native_village_store_set_village_fields", {1, fields}, 1))
		return lua_error(L);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pushboolean(L, saved);
	return 1;
}
