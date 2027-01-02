// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_worker_common.h"

int ModApiFmMob::l_native_mob_villager_punch_alarm(lua_State *L)
{
	luaL_checkstack(L, 24, "native villager punch alarm stack");
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isuserdata(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_isnumber(L, 5)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_createtable(L, 2, 0);
	lua_pushliteral(L, "id");
	lua_rawseti(L, -2, 1);
	lua_pushliteral(L, "defense");
	lua_rawseti(L, -2, 2);
	const int fields = absolute_index(L, -1);
	if (!call_core(L, "native_village_store_fields", {1, fields}, 1))
		return lua_error(L);
	const int village = absolute_index(L, -1);
	if (!lua_istable(L, village)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	if (!call_core(L, "native_mob_is_defense_threat", {village, 2}, 1))
		return lua_error(L);
	const bool threat = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!threat || !push_object_position(L, 2)) {
		if (threat)
			lua_pop(L, 1);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	const int position = absolute_index(L, -1);
	if (!call_core(L, "native_mob_raise_village_alarm", {1, 2, position, 3, 4, 5}, 2))
		return lua_error(L);
	return 2;
}

int ModApiFmMob::l_native_mob_first_reachable(lua_State *L)
{
	luaL_checkstack(L, 20, "native first reachable stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const int from = 1;
	const int targets = 2;
	const std::size_t count = std::min<std::size_t>(lua_objlen(L, targets), 4096);
	std::size_t first_pending = 1;
	while (first_pending <= count) {
		const std::size_t last = std::min(count, first_pending + 15);
		const int base = lua_gettop(L);
		lua_createtable(L, static_cast<int>(last - first_pending + 1), 0);
		const int batch = absolute_index(L, -1);
		for (std::size_t index = first_pending; index <= last; ++index) {
			lua_rawgeti(L, targets, static_cast<int>(index));
			lua_rawseti(L, batch, static_cast<int>(index - first_pending + 1));
		}
		lua_pushinteger(L, 1);
		const int step_height = absolute_index(L, -1);
		lua_pushinteger(L, 2);
		const int jump_height = absolute_index(L, -1);
		lua_pushboolean(L, true);
		const int partial = absolute_index(L, -1);
		if (!call_core(L, "native_mob_has_ground_paths",
					{from, batch, step_height, jump_height, partial}, 1)) {
			lua_settop(L, base);
			break;
		}
		const int routes = absolute_index(L, -1);
		const std::size_t route_count =
				lua_istable(L, routes)
						? std::min<std::size_t>(lua_objlen(L, routes), 4096)
						: 0;
		bool valid = route_count > 0 && route_count <= last - first_pending + 1;
		bool reaches_last = false;
		for (std::size_t index = 1; valid && index <= route_count; ++index) {
			lua_rawgeti(L, routes, static_cast<int>(index));
			if (!lua_isboolean(L, -1)) {
				valid = false;
			} else {
				const bool reachable = lua_toboolean(L, -1) != 0;
				if (reachable && index != route_count)
					valid = false;
				if (index == route_count)
					reaches_last = reachable;
			}
			lua_pop(L, 1);
		}
		if (route_count < last - first_pending + 1 && !reaches_last)
			valid = false;
		if (!valid) {
			lua_settop(L, base);
			break;
		}
		if (reaches_last) {
			lua_pushinteger(L, static_cast<lua_Integer>(first_pending + route_count - 1));
			return 1;
		}
		first_pending = last + 1;
		lua_settop(L, base);
	}
	for (std::size_t index = first_pending; index <= count; ++index) {
		const int base = lua_gettop(L);
		lua_rawgeti(L, targets, static_cast<int>(index));
		const int target = absolute_index(L, -1);
		lua_pushinteger(L, 1);
		const int step_height = absolute_index(L, -1);
		lua_pushinteger(L, 2);
		const int jump_height = absolute_index(L, -1);
		if (!call_core(L, "native_mob_has_ground_path",
					{from, target, step_height, jump_height}, 1))
			return lua_error(L);
		const bool reachable = lua_toboolean(L, -1) != 0;
		lua_settop(L, base);
		if (reachable) {
			lua_pushinteger(L, static_cast<lua_Integer>(index));
			return 1;
		}
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_find_village_shelter(lua_State *L)
{
	luaL_checkstack(L, 40, "native village shelter search stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			(!lua_isnoneornil(L, 4) && !lua_isfunction(L, 4) &&
					!(lua_isboolean(L, 4) && !lua_toboolean(L, 4)))) {
		lua_pushnil(L);
		return 1;
	}
	const int village = 1;
	const int worker = 2;
	const int resident = 3;
	const int filter = 4;
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	if (!lua_isuserdata(L, object)) {
		lua_pushnil(L);
		return 1;
	}
	if (!push_object_position(L, object)) {
		lua_pushnil(L);
		return 1;
	}
	const int from = absolute_index(L, -1);
	lua_getglobal(L, "freeminer_villagers");
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int api = absolute_index(L, -1);
	lua_getfield(L, village, "setup_actor");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absolute_index(L, -1);
	const int context_base = lua_gettop(L);
	auto call_api_checked = [&](const char *name, std::initializer_list<int> args,
									int results) {
		const int base = lua_gettop(L);
		if (call_api(L, api, name, args, results))
			return true;
		if (lua_gettop(L) == base)
			lua_pushfstring(L, "missing village shelter callback %s", name);
		lua_error(L);
		return false;
	};
	auto copy_position = [&](int source) {
		if (!lua_istable(L, source)) {
			lua_pushnil(L);
			return absolute_index(L, -1);
		}
		lua_createtable(L, 0, 3);
		const int copy = absolute_index(L, -1);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, source, axis);
			lua_setfield(L, copy, axis);
		}
		return copy;
	};
	auto push_shelter = [&](int bed_ref, int stand_ref) {
		lua_createtable(L, 0, 2);
		const int shelter = absolute_index(L, -1);
		if (bed_ref != LUA_NOREF) {
			lua_rawgeti(L, LUA_REGISTRYINDEX, bed_ref);
			lua_setfield(L, shelter, "bed");
		}
		lua_rawgeti(L, LUA_REGISTRYINDEX, stand_ref);
		lua_setfield(L, shelter, "stand");
	};
	struct BedCandidate
	{
		int bed_ref;
		int stand_ref;
		double distance;
		double x;
		double y;
		double z;
	};
	std::vector<BedCandidate> beds;
	lua_getfield(L, village, "beds");
	const int bed_map = absolute_index(L, -1);
	if (lua_istable(L, bed_map)) {
		lua_pushnil(L);
		while (lua_next(L, bed_map) != 0) {
			const int bed = absolute_index(L, -1);
			if (lua_istable(L, bed)) {
				lua_getfield(L, bed, "usable");
				const bool usable = lua_isboolean(L, -1) && lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				lua_getfield(L, bed, "pos");
				const int bed_position = absolute_index(L, -1);
				if (usable && lua_istable(L, bed_position)) {
					call_api_checked("is_safe_node_position", {bed_position}, 1);
					const bool safe = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					if (safe) {
						call_api_checked(
								"get_bed_standing", {bed_position, actor, village}, 1);
						const int stand = absolute_index(L, -1);
						bool accepted = lua_istable(L, stand);
						if (accepted && lua_isfunction(L, filter)) {
							if (!call_function(L, filter, {stand}, 1))
								return lua_error(L);
							accepted = lua_toboolean(L, -1) != 0;
							lua_pop(L, 1);
						}
						if (accepted) {
							double coordinates[3] = {};
							const char *axes[] = {"x", "y", "z"};
							for (int axis = 0; axis < 3; ++axis) {
								lua_getfield(L, bed_position, axes[axis]);
								coordinates[axis] =
										lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
								lua_pop(L, 1);
							}
							double distance = 0.0;
							for (int axis = 0; axis < 3; ++axis) {
								lua_getfield(L, stand, axes[axis]);
								const double target =
										lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
								lua_pop(L, 1);
								lua_getfield(L, from, axes[axis]);
								const double origin =
										lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
								lua_pop(L, 1);
								const double delta = target - origin;
								distance += delta * delta;
							}
							const int bed_copy = copy_position(bed_position);
							lua_pushvalue(L, bed_copy);
							const int bed_ref = luaL_ref(L, LUA_REGISTRYINDEX);
							const int stand_copy = copy_position(stand);
							lua_pushvalue(L, stand_copy);
							const int stand_ref = luaL_ref(L, LUA_REGISTRYINDEX);
							beds.push_back({bed_ref, stand_ref, distance, coordinates[0],
									coordinates[1], coordinates[2]});
						}
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	std::sort(beds.begin(), beds.end(),
			[](const BedCandidate &first, const BedCandidate &second) {
				if (first.distance != second.distance)
					return first.distance < second.distance;
				if (first.x != second.x)
					return first.x < second.x;
				if (first.y != second.y)
					return first.y < second.y;
				return first.z < second.z;
			});
	if (!beds.empty()) {
		lua_createtable(L, static_cast<int>(beds.size()), 0);
		const int targets = absolute_index(L, -1);
		for (std::size_t index = 0; index < beds.size(); ++index) {
			lua_rawgeti(L, LUA_REGISTRYINDEX, beds[index].stand_ref);
			lua_rawseti(L, targets, static_cast<int>(index + 1));
		}
		if (!call_core(L, "native_mob_first_reachable", {from, targets}, 1))
			return lua_error(L);
		const lua_Integer reachable = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
		lua_pop(L, 1);
		if (reachable > 0 && static_cast<std::size_t>(reachable) <= beds.size()) {
			const BedCandidate &bed = beds[static_cast<std::size_t>(reachable - 1)];
			push_shelter(bed.bed_ref, bed.stand_ref);
			for (const BedCandidate &entry : beds) {
				luaL_unref(L, LUA_REGISTRYINDEX, entry.bed_ref);
				luaL_unref(L, LUA_REGISTRYINDEX, entry.stand_ref);
			}
			return 1;
		}
	}
	for (const BedCandidate &bed : beds) {
		luaL_unref(L, LUA_REGISTRYINDEX, bed.bed_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, bed.stand_ref);
	}
	lua_settop(L, context_base);
	lua_getfield(L, resident, "bed");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, resident, "pos");
	}
	const int home_position_source = absolute_index(L, -1);
	const int home_position_copy = copy_position(home_position_source);
	int home_position_ref = LUA_NOREF;
	if (lua_istable(L, home_position_copy)) {
		lua_pushvalue(L, home_position_copy);
		home_position_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	}
	lua_settop(L, context_base);
	lua_getglobal(L, "freeminer_villagers");
	const int fallback_api = absolute_index(L, -1);
	lua_getfield(L, village, "setup_actor");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int fallback_actor = absolute_index(L, -1);
	if (!call_api(
				L, fallback_api, "inspect_bed", {village, resident, fallback_actor}, 1)) {
		if (home_position_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, home_position_ref);
		return lua_error(L);
	}
	const int home = absolute_index(L, -1);
	bool home_ok = lua_istable(L, home);
	if (home_ok && lua_isfunction(L, filter)) {
		if (!call_function(L, filter, {home}, 1))
			return lua_error(L);
		home_ok = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "meeting");
	const int meeting_source = absolute_index(L, -1);
	const int meeting = copy_position(meeting_source);
	bool meeting_ok = lua_istable(L, meeting);
	if (meeting_ok && lua_isfunction(L, filter)) {
		if (!call_function(L, filter, {meeting}, 1))
			return lua_error(L);
		meeting_ok = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	int fallback_home_ref = LUA_NOREF;
	int fallback_meeting_ref = LUA_NOREF;
	lua_createtable(L, 2, 0);
	const int fallback_targets = absolute_index(L, -1);
	int fallback_count = 0;
	if (home_ok) {
		lua_pushvalue(L, home);
		fallback_home_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_rawgeti(L, LUA_REGISTRYINDEX, fallback_home_ref);
		lua_rawseti(L, fallback_targets, ++fallback_count);
	}
	if (meeting_ok) {
		lua_pushvalue(L, meeting);
		fallback_meeting_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_rawgeti(L, LUA_REGISTRYINDEX, fallback_meeting_ref);
		lua_rawseti(L, fallback_targets, ++fallback_count);
	}
	lua_Integer fallback_index = 0;
	if (fallback_count > 0) {
		if (!call_core(L, "native_mob_first_reachable", {from, fallback_targets}, 1))
			return lua_error(L);
		fallback_index = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
		lua_pop(L, 1);
	}
	if (fallback_index > 0 && fallback_index <= fallback_count) {
		const bool chose_home = fallback_index == 1 && home_ok;
		const int stand_ref = chose_home ? fallback_home_ref : fallback_meeting_ref;
		push_shelter(chose_home ? home_position_ref : LUA_NOREF, stand_ref);
	} else if (!lua_isfunction(L, filter) && home_ok) {
		const int stand_ref = fallback_home_ref;
		push_shelter(LUA_NOREF, stand_ref);
	} else if (!lua_isfunction(L, filter) && meeting_ok) {
		push_shelter(LUA_NOREF, fallback_meeting_ref);
	} else {
		lua_pushnil(L);
	}
	if (home_position_ref != LUA_NOREF)
		luaL_unref(L, LUA_REGISTRYINDEX, home_position_ref);
	if (fallback_home_ref != LUA_NOREF)
		luaL_unref(L, LUA_REGISTRYINDEX, fallback_home_ref);
	if (fallback_meeting_ref != LUA_NOREF)
		luaL_unref(L, LUA_REGISTRYINDEX, fallback_meeting_ref);
	return 1;
}

int ModApiFmMob::l_native_mob_active_shelter(lua_State *L)
{
	luaL_checkstack(L, 24, "native active shelter stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isnumber(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	const int worker = 1;
	const int village = 2;
	const int resident = 3;
	const double current_time = lua_tonumber(L, 4);
	lua_getfield(L, worker, "defense_shelter");
	int shelter = absolute_index(L, -1);
	const int shelter_base = lua_gettop(L);
	bool has_shelter = lua_istable(L, shelter);
	bool changed = false;
	if (has_shelter) {
		lua_getfield(L, shelter, "bed");
		const int bed = absolute_index(L, -1);
		if (lua_istable(L, bed)) {
			lua_getfield(L, village, "setup_actor");
			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				lua_pushliteral(L, "");
			}
			const int actor = absolute_index(L, -1);
			lua_getglobal(L, "freeminer_villagers");
			const int api = absolute_index(L, -1);
			if (!call_api(L, api, "get_bed_standing", {bed, actor, village}, 1))
				return lua_error(L);
			const int stand = absolute_index(L, -1);
			if (!lua_istable(L, stand)) {
				has_shelter = false;
				changed = true;
			} else {
				lua_getfield(L, shelter, "stand");
				const int previous_stand = absolute_index(L, -1);
				lua_pushnumber(L, 0.01);
				const int radius = absolute_index(L, -1);
				if (!call_core(
							L, "native_village_near", {stand, previous_stand, radius}, 1))
					return lua_error(L);
				const bool same = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!same) {
					lua_pushvalue(L, stand);
					lua_setfield(L, shelter, "stand");
					changed = true;
				}
			}
			if (!has_shelter) {
				lua_pushnil(L);
				lua_setfield(L, worker, "defense_shelter");
			}
		}
		lua_settop(L, shelter_base);
	}
	if (has_shelter) {
		lua_getfield(L, shelter, "checked_at");
		const double checked_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (checked_at <= current_time) {
			lua_getfield(L, worker, "object");
			const int object = absolute_index(L, -1);
			bool reachable = false;
			if (lua_isuserdata(L, object) && push_object_position(L, object)) {
				const int from = absolute_index(L, -1);
				lua_getfield(L, shelter, "stand");
				const int stand = absolute_index(L, -1);
				lua_pushinteger(L, 1);
				const int step = absolute_index(L, -1);
				lua_pushinteger(L, 2);
				const int jump = absolute_index(L, -1);
				if (!call_core(L, "native_mob_has_ground_path", {from, stand, step, jump},
							1))
					return lua_error(L);
				reachable = lua_toboolean(L, -1) != 0;
				lua_pop(L, 5);
			} else if (lua_isuserdata(L, object)) {
				lua_pop(L, 1);
			}
			if (!reachable) {
				has_shelter = false;
				changed = true;
				lua_pushnil(L);
				lua_setfield(L, worker, "defense_shelter");
			}
		}
		lua_settop(L, shelter_base);
	}
	if (!has_shelter) {
		if (!call_core(
					L, "native_mob_find_village_shelter", {village, worker, resident}, 1))
			return lua_error(L);
		shelter = absolute_index(L, -1);
		has_shelter = lua_istable(L, shelter);
	}
	if (changed) {
		lua_getfield(L, worker, "object");
		const int object = absolute_index(L, -1);
		lua_pushnil(L);
		const int target = absolute_index(L, -1);
		if (!call_core(L, "set_native_mob_task_target", {object, target}, 0))
			return lua_error(L);
		lua_pop(L, 2);
	}
	if (has_shelter) {
		lua_pushnumber(L, current_time + 1.0);
		lua_setfield(L, shelter, "checked_at");
		lua_pushvalue(L, shelter);
	} else {
		lua_pushnil(L);
	}
	lua_pushvalue(L, -1);
	lua_setfield(L, worker, "defense_shelter");
	return 1;
}

int ModApiFmMob::l_native_mob_defense_step(lua_State *L)
{
	luaL_checkstack(L, 40, "native defense step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_isnumber(L, 5)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 3;
	}
	const int worker = 1;
	const int sightings = 2;
	const int attacks = 3;
	const int warnings = 4;
	const double current_time = lua_tonumber(L, 5);
	lua_getglobal(L, "freeminer_villagers");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 3;
	}
	const int api = absolute_index(L, -1);
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	if (!lua_isuserdata(L, object)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 3;
	}
	for (const char *method : {"get_pos", "get_guid"}) {
		lua_getfield(L, object, method);
		const bool available = lua_isfunction(L, -1);
		lua_pop(L, 1);
		if (!available) {
			lua_pushboolean(L, false);
			lua_pushboolean(L, false);
			lua_pushboolean(L, false);
			return 3;
		}
	}
	lua_getfield(L, worker, "village");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 3;
	}
	const int village_id = absolute_index(L, -1);
	auto load_village = [&]() {
		lua_createtable(L, 14, 0);
		const int fields = absolute_index(L, -1);
		const char *names[] = {"alarm", "beds", "boundary", "defense", "id", "jobs",
				"meeting", "projects", "residents", "resource_areas",
				"sector_approach_bounds", "sectors", "setup_actor", "stockpile"};
		for (std::size_t index = 0; index < sizeof(names) / sizeof(names[0]); ++index) {
			lua_pushstring(L, names[index]);
			lua_rawseti(L, fields, static_cast<int>(index + 1));
		}
		if (!call_core(L, "native_village_store_fields", {village_id, fields}, 1))
			return lua_error(L);
		if (lua_istable(L, -1))
			return absolute_index(L, -1);
		lua_pop(L, 1);
		if (!call_api(L, api, "_load", {village_id}, 1))
			return lua_error(L);
		return absolute_index(L, -1);
	};
	auto clear_worker_defense = [&]() {
		lua_pushnil(L);
		lua_setfield(L, worker, "defense_target");
		lua_pushnil(L);
		lua_setfield(L, worker, "defense_shelter");
	};
	auto set_target = [&](int target, double speed) {
		lua_pushnumber(L, speed);
		const int speed_index = absolute_index(L, -1);
		if (!call_core(L, "set_native_mob_task_target", {object, target, speed_index}, 0))
			return lua_error(L);
		return 0;
	};
	bool alarm_warning = false;
	bool clear_warning = false;
	int village = load_village();
	if (!lua_istable(L, village)) {
		clear_worker_defense();
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 3;
	}
	if (push_object_position(L, object)) {
		const int worker_position = absolute_index(L, -1);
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
		lua_getfield(L, entries, "scan_at");
		const double scan_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (scan_at < current_time) {
			lua_pushnumber(L, current_time + 1.0);
			lua_setfield(L, entries, "scan_at");
			if (!call_core(L, "native_mob_defense_scan_candidates",
						{village, worker_position}, 1))
				return lua_error(L);
			const int candidates = absolute_index(L, -1);
			const std::size_t count =
					lua_istable(L, candidates)
							? std::min<std::size_t>(lua_objlen(L, candidates), 4096)
							: 0;
			for (std::size_t index = 1; index <= count; ++index) {
				lua_rawgeti(L, candidates, static_cast<int>(index));
				const int candidate = absolute_index(L, -1);
				if (lua_istable(L, candidate)) {
					lua_getfield(L, candidate, "object");
					const int target = absolute_index(L, -1);
					lua_getfield(L, candidate, "pos");
					const int target_position = absolute_index(L, -1);
					if (lua_isuserdata(L, target) && lua_istable(L, target_position)) {
						if (!call_core(L, "native_mob_raise_village_alarm",
									{village_id, target, target_position, sightings,
											warnings, 5},
									2))
							return lua_error(L);
						alarm_warning = alarm_warning || lua_toboolean(L, -1) != 0;
						lua_pop(L, 2);
					}
					lua_pop(L, 2);
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
		if (!call_core(L, "native_mob_defense_prune_sightings",
					{village_id, village, entries, sightings, warnings, 5}, 2))
			return lua_error(L);
		clear_warning = lua_toboolean(L, -2) != 0;
		lua_pop(L, 2);
	}
	village = load_village();
	if (!lua_istable(L, village) || lua_isnil(L, village)) {
		clear_worker_defense();
		lua_pushboolean(L, false);
		lua_pushboolean(L, alarm_warning);
		lua_pushboolean(L, clear_warning);
		return 3;
	}
	lua_getfield(L, village, "alarm");
	const bool alarm_active = lua_istable(L, -1);
	lua_pop(L, 1);
	if (!alarm_active) {
		clear_worker_defense();
		lua_pushboolean(L, false);
		lua_pushboolean(L, alarm_warning);
		lua_pushboolean(L, clear_warning);
		return 3;
	}
	lua_getfield(L, village, "residents");
	const int residents = absolute_index(L, -1);
	lua_getfield(L, worker, "resident");
	lua_gettable(L, residents);
	const int resident = absolute_index(L, -1);
	if (!lua_istable(L, resident)) {
		lua_pushboolean(L, true);
		lua_pushboolean(L, alarm_warning);
		lua_pushboolean(L, clear_warning);
		return 3;
	}
	if (!push_object_position(L, object)) {
		lua_pushboolean(L, true);
		lua_pushboolean(L, alarm_warning);
		lua_pushboolean(L, clear_warning);
		return 3;
	}
	const int guard_position = absolute_index(L, -1);
	lua_pushvalue(L, village_id);
	lua_gettable(L, sightings);
	int sighting_entries = absolute_index(L, -1);
	if (!lua_istable(L, sighting_entries)) {
		lua_pop(L, 1);
		lua_newtable(L);
		sighting_entries = absolute_index(L, -1);
	}
	lua_getfield(L, worker, "defense_target");
	const bool has_defense_target = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!has_defense_target) {
		if (!call_core(L, "native_mob_worker_interrupt", {worker, api}, 1))
			return lua_error(L);
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		lua_setfield(L, worker, "defense_target");
	}
	lua_getfield(L, resident, "role");
	const bool is_guard = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "guard";
	lua_pop(L, 1);
	auto push_active_shelter = [&]() {
		lua_pushnumber(L, current_time);
		const int now = absolute_index(L, -1);
		if (!call_core(
					L, "native_mob_active_shelter", {worker, village, resident, now}, 1))
			return lua_error(L);
		return 0;
	};
	if (!is_guard) {
		push_active_shelter();
		const int shelter = absolute_index(L, -1);
		if (lua_istable(L, shelter)) {
			lua_getfield(L, shelter, "stand");
			const int target = absolute_index(L, -1);
			if (!lua_isnil(L, target))
				set_target(target, 0.5);
		}
		lua_pushboolean(L, true);
		lua_pushboolean(L, alarm_warning);
		lua_pushboolean(L, clear_warning);
		return 3;
	}
	const char *summary_names[] = {"hp", "hp_max"};
	lua_createtable(L, 2, 0);
	const int summary_fields = absolute_index(L, -1);
	for (std::size_t index = 0; index < sizeof(summary_names) / sizeof(summary_names[0]);
			++index) {
		lua_pushstring(L, summary_names[index]);
		lua_rawseti(L, summary_fields, static_cast<int>(index + 1));
	}
	int summary = 0;
	if (push_core_function(L, "get_native_mob_summary"))
		summary = absolute_index(L, -1);
	else if (push_core_function(L, "get_native_mob_info"))
		summary = absolute_index(L, -1);
	if (summary) {
		lua_pushvalue(L, object);
		lua_pushvalue(L, summary_fields);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		const int info = absolute_index(L, -1);
		double hp = 0.0;
		double hp_max = 0.0;
		if (lua_istable(L, info)) {
			lua_getfield(L, info, "hp");
			hp = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			lua_getfield(L, info, "hp_max");
			hp_max = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (hp_max > 0.0 && hp < hp_max * 0.3) {
			push_active_shelter();
			const int shelter = absolute_index(L, -1);
			if (lua_istable(L, shelter))
				lua_getfield(L, shelter, "stand");
			else
				lua_pushnil(L);
			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				lua_getfield(L, village, "meeting");
			}
			const int target = absolute_index(L, -1);
			set_target(target, 1.0);
			lua_pushboolean(L, true);
			lua_pushboolean(L, alarm_warning);
			lua_pushboolean(L, clear_warning);
			return 3;
		}
	}
	if (!call_core(L, "native_mob_guard_target_select",
				{worker, village, sighting_entries, guard_position, 5}, 3))
		return lua_error(L);
	const int target = absolute_index(L, -3);
	const int target_position = absolute_index(L, -2);
	const int intercept = absolute_index(L, -1);
	if (lua_isnil(L, target)) {
		lua_pop(L, 3);
		lua_pushnil(L);
		lua_setfield(L, worker, "defense_pursuit");
		lua_getfield(L, village, "meeting");
		const int meeting = absolute_index(L, -1);
		set_target(meeting, 1.0);
	} else {
		if (!call_core(L, "native_mob_guard_attack",
					{worker, village, target, target_position, guard_position, attacks,
							5},
					1))
			return lua_error(L);
		const bool in_range = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!in_range) {
			int move_target = intercept;
			if (lua_isnil(L, move_target)) {
				lua_getfield(L, village, "meeting");
				move_target = absolute_index(L, -1);
			}
			set_target(move_target, 1.6);
		}
	}
	lua_pushboolean(L, true);
	lua_pushboolean(L, alarm_warning);
	lua_pushboolean(L, clear_warning);
	return 3;
}
