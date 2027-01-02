// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_needs_common.h"

int ModApiFmVillagePlanning::l_native_village_find_guest_bed(lua_State *L)
{
	luaL_checkstack(L, 24, "native guest bed selection stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isstring(L, 3))
		return luaL_error(L, "invalid native guest bed selection arguments");
	const int api = 1;
	const int village = 2;
	const int player_name = 3;
	lua_getfield(L, village, "beds");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	}
	const int beds = absolute_index(L, -1);
	struct Candidate
	{
		std::string id;
		bool own_reservation;
	};
	std::vector<Candidate> candidates;
	lua_pushnil(L);
	while (lua_next(L, beds) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
			const std::string bed_id = lua_tostring(L, -2);
			const int bed = absolute_index(L, -1);
			lua_getfield(L, bed, "usable");
			const bool usable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, bed, "resident");
			const bool assigned = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, bed, "pos");
			const bool has_position = lua_istable(L, -1);
			lua_pop(L, 1);
			if (usable && !assigned && has_position &&
					call_api(L, api, "guest_bed_is_reserved",
							{village, absolute_index(L, -2), player_name}, 1)) {
				const bool reserved_for_other = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!reserved_for_other) {
					bool own_reservation = false;
					lua_getfield(L, village, "guest_bed_reservations");
					if (lua_istable(L, -1)) {
						lua_pushvalue(L, -3);
						lua_gettable(L, -2);
						if (lua_istable(L, -1)) {
							lua_getfield(L, -1, "player");
							own_reservation = lua_type(L, -1) == LUA_TSTRING &&
											  std::string_view(lua_tostring(L, -1)) ==
													  lua_tostring(L, player_name);
							lua_pop(L, 1);
						}
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
					if (own_reservation && call_api(L, api, "guest_bed_is_reserved",
												   {village, absolute_index(L, -2)}, 1)) {
						own_reservation = lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
					}
					candidates.push_back({bed_id, own_reservation});
				}
			}
		}
		lua_pop(L, 1);
	}
	std::sort(candidates.begin(), candidates.end(),
			[](const Candidate &a, const Candidate &b) {
				if (a.own_reservation != b.own_reservation)
					return a.own_reservation;
				return a.id < b.id;
			});
	auto near = [&](int first, int second, double distance) {
		lua_getfield(L, api, "near");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushvalue(L, first);
		lua_pushvalue(L, second);
		lua_pushnumber(L, distance);
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	for (const Candidate &candidate : candidates) {
		lua_getfield(L, beds, candidate.id.c_str());
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int bed = absolute_index(L, -1);
		lua_getfield(L, bed, "pos");
		const int bed_pos = absolute_index(L, -1);
		bool claimed = false;
		lua_getfield(L, village, "residents");
		if (lua_istable(L, -1)) {
			const int residents = absolute_index(L, -1);
			lua_pushnil(L);
			while (lua_next(L, residents) != 0) {
				if (lua_istable(L, -1)) {
					lua_getfield(L, -1, "bed");
					if (lua_istable(L, -1) && near(absolute_index(L, -1), bed_pos, 0.01))
						claimed = true;
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
				if (claimed) {
					lua_pop(L, 1);
					break;
				}
			}
		}
		lua_pop(L, 1);
		if (claimed) {
			lua_pop(L, 2);
			continue;
		}
		lua_pushliteral(L, "");
		const int actor = absolute_index(L, -1);
		lua_getfield(L, village, "setup_actor");
		if (lua_type(L, -1) == LUA_TSTRING)
			lua_replace(L, actor);
		else
			lua_pop(L, 1);
		if (!call_api(L, api, "get_bed_standing", {bed_pos, actor, village}, 1))
			return lua_error(L);
		const int standing = absolute_index(L, -1);
		if (!lua_istable(L, standing)) {
			lua_pop(L, 4);
			continue;
		}
		if (!call_core(L, "is_protected", {standing, actor}, 1))
			return lua_error(L);
		const bool protected_by_actor = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_pushliteral(L, "");
		const int public_actor = absolute_index(L, -1);
		if (!call_core(L, "is_protected", {standing, public_actor}, 1))
			return lua_error(L);
		const bool publicly_protected = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_pop(L, 1);
		if (!protected_by_actor && !publicly_protected) {
			lua_pushlstring(L, candidate.id.data(), candidate.id.size());
			lua_pushvalue(L, standing);
			return 2;
		}
		lua_pop(L, 4);
	}
	lua_pushnil(L);
	lua_pushnil(L);
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_start_guard_escort(lua_State *L)
{
	luaL_checkstack(L, 40, "native guard escort start stack");
	if (!lua_istable(L, 1) || !lua_isstring(L, 2) || !lua_istable(L, 3) ||
			!lua_isuserdata(L, 4) || !lua_istable(L, 5) || !lua_istable(L, 7) ||
			!lua_istable(L, 8) || !lua_isnumber(L, 9))
		return luaL_error(L, "invalid native guard escort start arguments");
	const int api = 1;
	const int player_name = 2;
	const int session = 3;
	const int player = 4;
	const int village = 5;
	const int destination_id_arg = 6;
	const int escorts = 7;
	const int escort_owner = 8;
	const int now = 9;
	auto reject = [&](const std::string &message) {
		lua_pushboolean(L, false);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	lua_getfield(L, session, "resident");
	const int resident_id = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1))
		return reject("Only a village guard can escort you");
	lua_pushvalue(L, resident_id);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1))
		return reject("Only a village guard can escort you");
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "role");
	const bool is_guard = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "guard";
	lua_pop(L, 1);
	if (!is_guard)
		return reject("Only a village guard can escort you");
	int destination_id = destination_id_arg;
	if (lua_isnil(L, destination_id_arg)) {
		lua_pushliteral(L, "stockpile");
		destination_id = absolute_index(L, -1);
	}
	if (!call_api(L, api, "get_village_destination", {village, destination_id}, 1) ||
			!lua_istable(L, -1))
		return reject("That public destination is no longer available");
	const int destination = absolute_index(L, -1);
	lua_getfield(L, destination, "waypoint");
	if (!lua_istable(L, -1))
		return reject("That public destination is no longer available");
	const int target = absolute_index(L, -1);
	lua_getfield(L, destination, "label");
	const std::string label = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1)
															 : std::string("destination");
	lua_pop(L, 1);
	lua_getfield(L, session, "object");
	if (!lua_isuserdata(L, -1))
		return reject("The guard is no longer available");
	const int object = absolute_index(L, -1);
	lua_getfield(L, session, "guid");
	if (lua_type(L, -1) != LUA_TSTRING)
		return reject("The guard is no longer available");
	const int guid = absolute_index(L, -1);
	lua_pushvalue(L, guid);
	lua_gettable(L, escort_owner);
	const bool already_escorting = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (already_escorting)
		return reject("This guard is already escorting someone");
	auto object_position = [&](int ref) {
		lua_getfield(L, ref, "get_pos");
		if (!lua_isfunction(L, -1))
			return luaL_error(L, "escort position API is unavailable");
		lua_pushvalue(L, ref);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		return absolute_index(L, -1);
	};
	const int object_pos = object_position(object);
	const int player_pos = object_position(player);
	if (!lua_istable(L, object_pos) || !lua_istable(L, player_pos))
		return reject(label + " is not reachable for a short escort");
	auto coordinate = [&](int pos, const char *axis) {
		lua_getfield(L, pos, axis);
		const double value = lua_tonumber(L, -1);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER && std::isfinite(value);
		lua_pop(L, 1);
		return std::pair<bool, double>(valid, value);
	};
	auto near = [&](int first, int second, double distance) {
		lua_getfield(L, api, "near");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushvalue(L, first);
		lua_pushvalue(L, second);
		lua_pushnumber(L, distance);
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	if (!near(object_pos, target, 32.0) || !near(player_pos, object_pos, 4.0))
		return reject(label + " is not reachable for a short escort");
	const auto [valid_x, object_x] = coordinate(object_pos, "x");
	const auto [valid_y, object_y] = coordinate(object_pos, "y");
	const auto [valid_z, object_z] = coordinate(object_pos, "z");
	if (!valid_x || !valid_y || !valid_z)
		return reject(label + " is not reachable for a short escort");
	const double origin_x = std::floor(object_x + 0.5);
	const double origin_y = std::floor(object_y + 0.5);
	const double origin_z = std::floor(object_z + 0.5);
	const auto [valid_tx, target_x] = coordinate(target, "x");
	const auto [valid_ty, target_y] = coordinate(target, "y");
	const auto [valid_tz, target_z] = coordinate(target, "z");
	if (!valid_tx || !valid_ty || !valid_tz)
		return reject(label + " is not reachable for a short escort");
	lua_newtable(L);
	const int origin = absolute_index(L, -1);
	for (const auto &[axis, value] : {std::pair<const char *, double>("x", origin_x),
				 std::pair<const char *, double>("y", origin_y),
				 std::pair<const char *, double>("z", origin_z)}) {
		lua_pushnumber(L, value);
		lua_setfield(L, origin, axis);
	}
	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absolute_index(L, -1);
	if (!call_api(L, api, "line_to_node_clear", {origin, target}, 1))
		return lua_error(L);
	const bool visible = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!visible)
		return reject(label + " is not visible along a safe escort route");
	const double dx = target_x - origin_x;
	const double dy = target_y - origin_y;
	const double dz = target_z - origin_z;
	const int samples =
			static_cast<int>(std::ceil(std::sqrt(dx * dx + dy * dy + dz * dz) * 2.0));
	for (int index = 0; index <= samples; ++index) {
		const double fraction = samples > 0 ? static_cast<double>(index) / samples : 0.0;
		lua_newtable(L);
		const int point = absolute_index(L, -1);
		lua_pushnumber(L, std::floor(origin_x + dx * fraction + 0.5));
		lua_setfield(L, point, "x");
		lua_pushnumber(L, std::floor(origin_y + dy * fraction + 0.5));
		lua_setfield(L, point, "y");
		lua_pushnumber(L, std::floor(origin_z + dz * fraction + 0.5));
		lua_setfield(L, point, "z");
		if (!call_core(L, "is_protected", {point, actor}, 1))
			return lua_error(L);
		const bool protected_by_actor = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_pushliteral(L, "");
		const int public_actor = absolute_index(L, -1);
		if (!call_core(L, "is_protected", {point, public_actor}, 1))
			return lua_error(L);
		const bool publicly_protected = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		if (protected_by_actor || publicly_protected)
			return reject("A protected area blocks the escort route");
		lua_pop(L, 1);
	}
	lua_pushinteger(L, 1);
	const int path_step = absolute_index(L, -1);
	lua_pushinteger(L, 2);
	const int path_limit = absolute_index(L, -1);
	if (!call_core(L, "native_mob_has_ground_path",
				{origin, target, path_step, path_limit}, 1))
		return lua_error(L);
	const bool has_path = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!has_path)
		return reject("There is no clear walking route to " + label);
	int worker = LUA_NOREF;
	lua_getfield(L, api, "_active_workers");
	if (lua_istable(L, -1)) {
		const int workers = absolute_index(L, -1);
		const std::size_t count = lua_objlen(L, workers);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, workers, static_cast<int>(index));
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "object");
				const bool matches = lua_rawequal(L, object, -1);
				lua_pop(L, 1);
				if (matches) {
					worker = luaL_ref(L, LUA_REGISTRYINDEX);
					break;
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	if (worker != LUA_NOREF) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, worker);
		const int worker_ref = absolute_index(L, -1);
		if (!call_core(L, "native_mob_worker_interrupt", {worker_ref, api}, 1))
			return lua_error(L);
		lua_pop(L, 1);
		lua_pushnumber(L, lua_tonumber(L, now) + 95.0);
		lua_setfield(L, worker_ref, "pause_until");
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	const int no_target = absolute_index(L, -1);
	if (!call_core(L, "set_native_mob_task_target", {object, no_target}, 0))
		return lua_error(L);
	lua_pushnumber(L, 1.5);
	const int speed = absolute_index(L, -1);
	if (!call_core(L, "set_native_mob_task_target", {object, target, speed}, 1))
		return lua_error(L);
	const bool target_set = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!target_set) {
		if (worker != LUA_NOREF) {
			lua_rawgeti(L, LUA_REGISTRYINDEX, worker);
			lua_pushnumber(L, lua_tonumber(L, now));
			lua_setfield(L, -2, "pause_until");
			lua_pop(L, 1);
			luaL_unref(L, LUA_REGISTRYINDEX, worker);
		}
		return reject("The guard could not start the escort");
	}
	lua_newtable(L);
	const int escort = absolute_index(L, -1);
	lua_pushvalue(L, object);
	lua_setfield(L, escort, "object");
	lua_pushvalue(L, guid);
	lua_setfield(L, escort, "guid");
	lua_getfield(L, session, "village");
	lua_setfield(L, escort, "village");
	lua_pushvalue(L, resident_id);
	lua_setfield(L, escort, "resident");
	if (worker != LUA_NOREF) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, worker);
		lua_setfield(L, escort, "worker");
		luaL_unref(L, LUA_REGISTRYINDEX, worker);
	}
	lua_pushnumber(L, lua_tonumber(L, now) + 90.0);
	lua_setfield(L, escort, "deadline");
	lua_getfield(L, destination, "id");
	lua_setfield(L, escort, "destination_id");
	lua_pushlstring(L, label.data(), label.size());
	lua_setfield(L, escort, "label");
	if (!call_api(L, api, "_copy", {target}, 1))
		return lua_error(L);
	lua_setfield(L, escort, "target");
	lua_pushvalue(L, player_name);
	lua_pushvalue(L, escort);
	lua_settable(L, escorts);
	lua_pushvalue(L, guid);
	lua_pushvalue(L, player_name);
	lua_settable(L, escort_owner);
	const std::string message =
			"Your guard is leading you to " + label + ". Follow along.";
	lua_pushboolean(L, true);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_find_reportable_threat(lua_State *L)
{
	luaL_checkstack(L, 24, "native reportable threat selection stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			(!lua_isnil(L, 4) && !lua_isstring(L, 4)))
		return luaL_error(L, "invalid reportable threat selection arguments");
	const int village = 1;
	const int center = 2;
	const double radius = lua_tonumber(L, 3);
	const int expected_guid = 4;
	auto none = [&]() {
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	};
	if (!std::isfinite(radius) || radius < 0.0)
		return none();
	auto position = [&](int pos, double &x, double &y, double &z) {
		if (!lua_istable(L, pos))
			return false;
		auto axis = [&](const char *name, double &value) {
			lua_getfield(L, pos, name);
			const bool valid =
					lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
			value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			return valid;
		};
		return axis("x", x) && axis("y", y) && axis("z", z);
	};
	double center_x = 0.0, center_y = 0.0, center_z = 0.0;
	if (!position(center, center_x, center_y, center_z))
		return none();
	lua_getfield(L, village, "meeting");
	const int meeting = absolute_index(L, -1);
	double meeting_x = 0.0, meeting_y = 0.0, meeting_z = 0.0;
	if (!position(meeting, meeting_x, meeting_y, meeting_z))
		return none();
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1))
		return none();
	lua_getfield(L, -1, "get_objects_inside_radius");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return none();
	lua_pushvalue(L, center);
	lua_pushnumber(L, radius);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return none();
	}
	const int objects = absolute_index(L, -1);
	if (!lua_istable(L, objects))
		return none();
	const std::size_t count = std::min<std::size_t>(lua_objlen(L, objects), 64);
	int best_object = LUA_NOREF;
	double best_distance = 0.0;
	std::string best_guid;
	for (std::size_t index = 1; index <= count; ++index) {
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
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 2);
			continue;
		}
		size_t guid_length = 0;
		const char *guid_data = lua_type(L, -1) == LUA_TSTRING
										? lua_tolstring(L, -1, &guid_length)
										: nullptr;
		if (!guid_data || guid_length == 0) {
			lua_pop(L, 2);
			continue;
		}
		const std::string guid(guid_data, guid_length);
		lua_pop(L, 1);
		if (!lua_isnil(L, expected_guid) &&
				guid != std::string(lua_tostring(L, expected_guid))) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, object, "get_pos");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 2);
			continue;
		}
		const int target = absolute_index(L, -1);
		double target_x = 0.0, target_y = 0.0, target_z = 0.0;
		if (!position(target, target_x, target_y, target_z)) {
			lua_pop(L, 2);
			continue;
		}
		const int candidate_base = lua_gettop(L);
		if (!call_core(L, "native_mob_is_defense_threat", {village, object}, 1)) {
			if (lua_gettop(L) > candidate_base)
				lua_pop(L, 1);
			lua_pop(L, 2);
			continue;
		}
		const bool is_threat = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!is_threat) {
			lua_pop(L, 2);
			continue;
		}
		const double mdx = target_x - meeting_x;
		const double mdy = target_y - meeting_y;
		const double mdz = target_z - meeting_z;
		if (mdx * mdx + mdy * mdy + mdz * mdz > 64.0 * 64.0) {
			lua_pop(L, 2);
			continue;
		}
		const double dx = target_x - center_x;
		const double dy = target_y - center_y;
		const double dz = target_z - center_z;
		const double distance = dx * dx + dy * dy + dz * dz;
		if (best_object == LUA_NOREF || distance < best_distance ||
				(distance == best_distance && guid < best_guid)) {
			if (best_object != LUA_NOREF)
				luaL_unref(L, LUA_REGISTRYINDEX, best_object);
			lua_pushvalue(L, object);
			best_object = luaL_ref(L, LUA_REGISTRYINDEX);
			best_distance = distance;
			best_guid = guid;
		}
		lua_pop(L, 2);
	}
	if (best_object == LUA_NOREF)
		return none();
	lua_rawgeti(L, LUA_REGISTRYINDEX, best_object);
	luaL_unref(L, LUA_REGISTRYINDEX, best_object);
	lua_pushlstring(L, best_guid.data(), best_guid.size());
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_guard_road_warning(lua_State *L)
{
	luaL_checkstack(L, 32, "native guard road warning stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2))
		return luaL_error(L, "invalid native guard road warning arguments");
	const int api = 1;
	const int village = 2;
	auto result = [&](const char *message) {
		if (message)
			lua_pushstring(L, message);
		else
			lua_pushnil(L);
		return 1;
	};
	lua_getfield(L, village, "road_surfaces");
	if (!lua_istable(L, -1) || lua_objlen(L, -1) == 0)
		return result(nullptr);
	const int surfaces = absolute_index(L, -1);
	const std::size_t surface_count = lua_objlen(L, surfaces);
	const std::size_t inspected = std::min<std::size_t>(surface_count, 256);
	bool unavailable = false;
	auto valid_position = [&](int position) {
		const int base = lua_gettop(L);
		if (!call_api(L, api, "_position", {position}, 1)) {
			if (lua_gettop(L) > base)
				lua_pop(L, 1);
			return false;
		}
		const bool valid = lua_istable(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	auto number = [&](int table, const char *field, double &value) {
		lua_getfield(L, table, field);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	auto get_node = [&](int position, int &node) {
		const int base = lua_gettop(L);
		if (!call_core(L, "get_node_or_nil", {position}, 1)) {
			if (lua_gettop(L) > base)
				lua_pop(L, 1);
			node = LUA_NOREF;
			return false;
		}
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			node = LUA_NOREF;
			return false;
		}
		node = luaL_ref(L, LUA_REGISTRYINDEX);
		return true;
	};
	auto safe_node_position = [&](int position) {
		const int base = lua_gettop(L);
		if (!call_api(L, api, "is_safe_node_position", {position}, 1)) {
			if (lua_gettop(L) > base)
				lua_pop(L, 1);
			return false;
		}
		const bool safe = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return safe;
	};
	auto safe_road_surface = [&](int node) {
		const int base = lua_gettop(L);
		if (!call_api(L, api, "is_safe_road_surface", {node}, 1)) {
			if (lua_gettop(L) > base)
				lua_pop(L, 1);
			return false;
		}
		const bool safe = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return safe;
	};
	auto item_group = [&](int name, const char *group) {
		lua_pushstring(L, group);
		const int group_name = absolute_index(L, -1);
		const int base = lua_gettop(L);
		if (!call_core(L, "get_item_group", {name, group_name}, 1)) {
			if (lua_gettop(L) > base)
				lua_pop(L, 1);
			lua_pop(L, 1);
			return 0.0;
		}
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_pop(L, 1);
		return value;
	};
	auto node_name = [&](int node) {
		lua_getfield(L, node, "name");
		const std::string name =
				lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : std::string();
		lua_pop(L, 1);
		return name;
	};
	auto format_position = [&](int position) {
		double x = 0.0, y = 0.0, z = 0.0;
		number(position, "x", x);
		number(position, "y", y);
		number(position, "z", z);
		return std::to_string(static_cast<long long>(x)) + ", " +
			   std::to_string(static_cast<long long>(y)) + ", " +
			   std::to_string(static_cast<long long>(z));
	};
	for (std::size_t index = 1; index <= inspected; ++index) {
		lua_rawgeti(L, surfaces, static_cast<int>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			unavailable = true;
			continue;
		}
		const int surface = absolute_index(L, -1);
		lua_getfield(L, surface, "area_id");
		const bool area_id_valid = lua_type(L, -1) == LUA_TSTRING;
		const int area_id = absolute_index(L, -1);
		lua_getfield(L, surface, "actor");
		const bool actor_valid = lua_type(L, -1) == LUA_TSTRING;
		lua_pop(L, 1);
		lua_getfield(L, surface, "node");
		const bool node_name_valid = lua_type(L, -1) == LUA_TSTRING;
		const std::string expected_node = node_name_valid ? lua_tostring(L, -1) : "";
		lua_pop(L, 1);
		lua_getfield(L, surface, "param2");
		const bool param2_valid = lua_type(L, -1) == LUA_TNUMBER;
		const double expected_param2 = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, surface, "pos");
		const int surface_pos = absolute_index(L, -1);
		const bool surface_position_valid = valid_position(surface_pos);
		lua_pop(L, 1);
		if (!area_id_valid || !actor_valid || !node_name_valid || !param2_valid ||
				!surface_position_valid) {
			lua_pop(L, 2);
			unavailable = true;
			continue;
		}
		if (!call_api(L, api, "area_for", {village, area_id}, 1) || !lua_istable(L, -1)) {
			return result(
					"An approved road section lost its authorization; ask the builder to inspect it.");
		}
		const int area = absolute_index(L, -1);
		const std::string area_kind = [&]() {
			lua_getfield(L, area, "kind");
			const std::string value =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : std::string();
			lua_pop(L, 1);
			return value;
		}();
		lua_getfield(L, area, "actor");
		lua_getfield(L, surface, "actor");
		const bool same_actor =
				lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -2)) == lua_tostring(L, -1);
		lua_pop(L, 2);
		if (area_kind != "road" || !same_actor)
			return result(
					"An approved road section lost its authorization; ask the builder to inspect it.");
		lua_getfield(L, area, "min");
		const int area_min = absolute_index(L, -1);
		const bool min_valid = valid_position(area_min);
		lua_getfield(L, area, "max");
		const int area_max = absolute_index(L, -1);
		const bool max_valid = valid_position(area_max);
		double surface_x = 0.0, surface_y = 0.0, surface_z = 0.0;
		double min_x = 0.0, min_y = 0.0, min_z = 0.0;
		double max_x = 0.0, max_y = 0.0, max_z = 0.0;
		const bool bounds_valid =
				min_valid && max_valid && number(surface_pos, "x", surface_x) &&
				number(surface_pos, "y", surface_y) &&
				number(surface_pos, "z", surface_z) && number(area_min, "x", min_x) &&
				number(area_min, "y", min_y) && number(area_min, "z", min_z) &&
				number(area_max, "x", max_x) && number(area_max, "y", max_y) &&
				number(area_max, "z", max_z);
		if (!bounds_valid || surface_x < min_x || surface_x > max_x ||
				surface_z < min_z || surface_z > max_z || surface_y < min_y - 1.0 ||
				surface_y > max_y)
			return result(
					"An approved road surface is now outside its authorized area; ask the builder to inspect it.");
		int surface_node = LUA_NOREF;
		const bool surface_safe_position = safe_node_position(surface_pos);
		const bool surface_node_available =
				surface_safe_position && get_node(surface_pos, surface_node);
		if (!surface_node_available) {
			unavailable = true;
			lua_pop(L, 5);
			continue;
		}
		lua_rawgeti(L, LUA_REGISTRYINDEX, surface_node);
		const int surface_node_table = absolute_index(L, -1);
		const std::string actual_name = node_name(surface_node_table);
		if (actual_name == "ignore") {
			luaL_unref(L, LUA_REGISTRYINDEX, surface_node);
			lua_pop(L, 1);
			unavailable = true;
			lua_pop(L, 5);
			continue;
		}
		lua_getfield(L, surface_node_table, "param2");
		const double actual_param2 = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		const bool safe_surface = actual_name == expected_node &&
								  actual_param2 == expected_param2 &&
								  safe_road_surface(surface_node_table);
		luaL_unref(L, LUA_REGISTRYINDEX, surface_node);
		lua_pop(L, 1);
		if (!safe_surface) {
			const std::string message = "An approved road surface changed near " +
										format_position(surface_pos) +
										"; ask the builder to inspect it.";
			return result(message.c_str());
		}
		const int offsets[] = {-1, 1, 2};
		int nearby_nodes[3] = {LUA_NOREF, LUA_NOREF, LUA_NOREF};
		int nearby_positions[3] = {LUA_NOREF, LUA_NOREF, LUA_NOREF};
		bool nearby_available = true;
		for (int part = 0; part < 3; ++part) {
			lua_newtable(L);
			const int check_pos = absolute_index(L, -1);
			lua_pushnumber(L, surface_x);
			lua_setfield(L, check_pos, "x");
			lua_pushnumber(L, surface_y + offsets[part]);
			lua_setfield(L, check_pos, "y");
			lua_pushnumber(L, surface_z);
			lua_setfield(L, check_pos, "z");
			nearby_positions[part] = luaL_ref(L, LUA_REGISTRYINDEX);
			lua_rawgeti(L, LUA_REGISTRYINDEX, nearby_positions[part]);
			const int check_position = absolute_index(L, -1);
			if (safe_node_position(check_position))
				nearby_available =
						get_node(check_position, nearby_nodes[part]) && nearby_available;
			else
				nearby_available = false;
			lua_pop(L, 1);
		}
		if (!nearby_available) {
			for (int ref : nearby_nodes) {
				if (ref != LUA_NOREF)
					luaL_unref(L, LUA_REGISTRYINDEX, ref);
			}
			for (int ref : nearby_positions)
				luaL_unref(L, LUA_REGISTRYINDEX, ref);
			unavailable = true;
			lua_pop(L, 5);
			continue;
		}
		lua_rawgeti(L, LUA_REGISTRYINDEX, nearby_nodes[0]);
		const int support = absolute_index(L, -1);
		lua_rawgeti(L, LUA_REGISTRYINDEX, nearby_nodes[1]);
		const int head = absolute_index(L, -1);
		lua_rawgeti(L, LUA_REGISTRYINDEX, nearby_nodes[2]);
		const int head_top = absolute_index(L, -1);
		const std::string support_name = node_name(support);
		const std::string head_name = node_name(head);
		const std::string head_top_name = node_name(head_top);
		if (support_name == "ignore" || head_name == "ignore" ||
				head_top_name == "ignore") {
			for (int ref : nearby_nodes)
				luaL_unref(L, LUA_REGISTRYINDEX, ref);
			for (int ref : nearby_positions)
				luaL_unref(L, LUA_REGISTRYINDEX, ref);
			lua_pop(L, 3);
			unavailable = true;
			lua_pop(L, 5);
			continue;
		}
		auto node_definition_clear = [&](const std::string &name) {
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "registered_nodes");
			lua_remove(L, -2);
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				return false;
			}
			lua_pushlstring(L, name.data(), name.size());
			lua_gettable(L, -2);
			lua_remove(L, -2);
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				return false;
			}
			const int definition = absolute_index(L, -1);
			lua_getfield(L, definition, "walkable");
			const bool walkable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, definition, "liquidtype");
			const bool liquid = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) != "none";
			lua_pop(L, 1);
			lua_getfield(L, definition, "damage_per_second");
			const bool damaging = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0.0;
			lua_pop(L, 1);
			lua_pop(L, 1);
			lua_pushlstring(L, name.data(), name.size());
			const int node_name_index = absolute_index(L, -1);
			const bool no_water = item_group(node_name_index, "water") <= 0.0;
			const bool no_lava = item_group(node_name_index, "lava") <= 0.0;
			lua_pop(L, 1);
			return !walkable && !liquid && !damaging && no_water && no_lava;
		};
		const bool clear_head = node_definition_clear(head_name);
		const bool clear_top = node_definition_clear(head_top_name);
		const bool safe_support = safe_road_surface(support);
		const int support_name_ref = absolute_index(L, support);
		lua_getfield(L, support_name_ref, "name");
		const int support_name_index = absolute_index(L, -1);
		const bool falling = item_group(support_name_index, "falling_node") > 0.0;
		lua_pop(L, 1);
		const std::string surface_location = format_position(surface_pos);
		for (int ref : nearby_nodes)
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		for (int ref : nearby_positions)
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		lua_pop(L, 5);
		if (!safe_support || falling || !clear_head || !clear_top) {
			const std::string message =
					"An approved road surface lacks safe footing or clearance near " +
					surface_location + "; ask the builder to inspect it.";
			return result(message.c_str());
		}
	}
	if (unavailable)
		return result(
				"Some approved road surfaces are unavailable, so I cannot verify their current condition.");
	if (surface_count > 256)
		return result(
				"There are more approved road surfaces than I can inspect at once; ask a builder to check the route.");
	return result(nullptr);
}

int ModApiFmVillagePlanning::l_native_village_survival_worker_decision(lua_State *L)
{
	luaL_checkstack(L, 24, "native survival worker decision stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isuserdata(L, 4) || !lua_isnumber(L, 5) || !lua_istable(L, 6) ||
			!lua_isnumber(L, 7))
		return luaL_error(L, "invalid native survival worker decision arguments");
	const int worker = 1;
	const int village = 2;
	const int resident = 3;
	const int object = 4;
	const int now = 5;
	const int api = 6;
	const int game_time = 7;
	lua_pushboolean(L, false);
	const int carried = absolute_index(L, -1);
	lua_getfield(L, worker, "survival_carried_retry_at");
	const bool retry_ready =
			!lua_isnumber(L, -1) || lua_tonumber(L, now) >= lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (retry_ready) {
		lua_getfield(L, worker, "resident");
		const int resident_id = absolute_index(L, -1);
		if (!call_core(L, "native_village_find_survival_meal",
					{village, resident_id, object}, 1))
			return lua_error(L);
		const bool has_carried_meal = lua_istable(L, -1);
		lua_pop(L, 2);
		lua_pushboolean(L, has_carried_meal);
		lua_replace(L, carried);
	}
	if (!call_core(L, "native_village_survival_stock_meal",
				{worker, village, resident, object, now, game_time, api}, 1))
		return lua_error(L);
	const int stock_meal = absolute_index(L, -1);
	lua_newtable(L);
	const int facts = absolute_index(L, -1);
	auto set_boolean = [&](const char *name, bool value) {
		lua_pushboolean(L, value);
		lua_setfield(L, facts, name);
	};
	set_boolean("threat", false);
	set_boolean("transfer_pending", false);
	set_boolean("can_interrupt", true);
	set_boolean("carried_meal", lua_toboolean(L, carried) != 0);
	set_boolean("stock_meal", lua_toboolean(L, stock_meal) != 0);
	lua_getfield(L, worker, "survival_forage_retry_at");
	set_boolean("forage_available",
			!lua_isnumber(L, -1) || lua_tonumber(L, now) >= lua_tonumber(L, -1));
	lua_pop(L, 1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_find_village_shelter");
	const bool has_shelter = lua_isfunction(L, -1);
	lua_pop(L, 2);
	lua_getfield(L, api, "find_reachable_candidate");
	const bool has_reachable = lua_isfunction(L, -1);
	lua_pop(L, 1);
	set_boolean("shelter_available", has_shelter || has_reachable);
	lua_getfield(L, worker, "survival_action");
	if (lua_toboolean(L, -1))
		lua_setfield(L, facts, "previous_action");
	else {
		lua_pop(L, 1);
		lua_pushliteral(L, "work");
		lua_setfield(L, facts, "previous_action");
	}
	lua_pushnumber(L, 2.0);
	lua_setfield(L, facts, "thermal_margin");
	if (!call_core(L, "native_village_survival_decision", {object, facts}, 2))
		return lua_error(L);
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_survival_worker_step(lua_State *L)
{
	luaL_checkstack(L, 36, "native survival worker step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isnumber(L, 4))
		return luaL_error(L, "invalid native survival worker step arguments");
	const int worker = 1;
	const int api = 2;
	const int now = 3;
	const int game_time = 4;
	lua_newtable(L);
	const int result = absolute_index(L, -1);
	auto finish = [&]() {
		lua_pushvalue(L, result);
		return 1;
	};
	auto set_boolean = [&](const char *name, bool value) {
		lua_pushboolean(L, value);
		lua_setfield(L, result, name);
	};
	auto load_village = [&]() {
		lua_getfield(L, worker, "village");
		const int village_id = absolute_index(L, -1);
		lua_getglobal(L, "core");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "native_village_store_fields");
			const bool has_native_view = lua_isfunction(L, -1);
			lua_pop(L, 2);
			if (has_native_view) {
				lua_newtable(L);
				const int fields = absolute_index(L, -1);
				const char *names[] = {"alarm", "beds", "boundary", "id", "jobs",
						"meeting", "projects", "residents", "resource_areas",
						"sector_approach_bounds", "sectors", "setup_actor", "stockpile"};
				for (std::size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
					lua_pushstring(L, names[i]);
					lua_rawseti(L, fields, static_cast<int>(i + 1));
				}
				if (!call_core(L, "native_village_store_fields", {village_id, fields}, 1))
					return lua_error(L);
				if (lua_toboolean(L, -1))
					return absolute_index(L, -1);
				lua_pop(L, 1);
			}
		} else {
			lua_pop(L, 1);
		}
		if (!call_api(L, api, "_load", {village_id}, 1))
			return luaL_error(L, "native survival village lookup is unavailable");
		return absolute_index(L, -1);
	};
	auto find_resident = [&](int village) {
		village = absolute_index(L, village);
		if (!lua_istable(L, village)) {
			lua_pushnil(L);
			return absolute_index(L, -1);
		}
		lua_getfield(L, village, "residents");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return absolute_index(L, -1);
		}
		lua_getfield(L, worker, "resident");
		lua_gettable(L, -2);
		lua_remove(L, -2);
		return absolute_index(L, -1);
	};
	int village = load_village();
	int resident = find_resident(village);
	if (!lua_istable(L, resident)) {
		lua_getfield(L, worker, "object");
		if (!clear_survival(L, worker, -1, false))
			return luaL_error(L, "native survival handoff failed");
		set_boolean("handled", false);
		return finish();
	}
	lua_getfield(L, resident, "survival_meal");
	const bool has_pending_meal = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (has_pending_meal) {
		lua_getfield(L, worker, "village");
		const int village_id = absolute_index(L, -1);
		lua_getfield(L, worker, "resident");
		const int resident_id = absolute_index(L, -1);
		if (!call_core(L, "native_village_recover_survival_meal",
					{api, village_id, resident_id, now}, 2))
			return lua_error(L);
		lua_pop(L, 2);
		village = load_village();
		resident = find_resident(village);
		if (!lua_istable(L, resident)) {
			set_boolean("handled", true);
			return finish();
		}
		lua_getfield(L, resident, "survival_meal");
		const bool meal_still_pending = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (meal_still_pending) {
			set_boolean("handled", true);
			return finish();
		}
	}
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, worker, "object");
		if (!clear_survival(L, worker, -1, false))
			return luaL_error(L, "native survival handoff failed");
		set_boolean("handled", false);
		return finish();
	}
	lua_getfield(L, -1, "native_village_survival_decision");
	const bool decision_available = lua_isfunction(L, -1);
	lua_pop(L, 2);
	const double current_time = lua_tonumber(L, now);
	lua_getfield(L, worker, "gallery_retreat");
	const bool worker_retreat = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, resident, "gallery_retreat");
	const bool resident_retreat = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, resident, "transfer");
	const bool transfer = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, worker, "pause_until");
	const bool paused = lua_isnumber(L, -1) && lua_tonumber(L, -1) > current_time;
	lua_pop(L, 1);
	lua_getfield(L, village, "alarm");
	const bool alarm = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!decision_available || worker_retreat || resident_retreat || transfer || paused ||
			alarm) {
		lua_getfield(L, worker, "object");
		if (!clear_survival(L, worker, -1, false))
			return luaL_error(L, "native survival handoff failed");
		set_boolean("handled", false);
		return finish();
	}
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	const bool has_object = lua_toboolean(L, object) != 0;
	if (has_object) {
		lua_getfield(L, object, "get_guid");
		const bool has_guid = lua_isfunction(L, -1);
		lua_pop(L, 1);
		if (!has_guid) {
			if (!clear_survival(L, worker, object, false))
				return luaL_error(L, "native survival handoff failed");
			set_boolean("handled", false);
			return finish();
		}
	} else {
		if (!clear_survival(L, worker, object, false))
			return luaL_error(L, "native survival handoff failed");
		set_boolean("handled", false);
		return finish();
	}
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "get_native_mob_summary");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, core, "get_native_mob_info");
	}
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		if (!clear_survival(L, worker, object, false))
			return luaL_error(L, "native survival handoff failed");
		set_boolean("handled", false);
		return finish();
	}
	lua_pushvalue(L, object);
	lua_createtable(L, 3, 0);
	for (int i = 1; i <= 3; ++i) {
		const char *field = i == 1 ? "name" : i == 2 ? "guid" : "hunger";
		lua_pushstring(L, field);
		lua_rawseti(L, -2, i);
	}
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const int info = absolute_index(L, -1);
	if (!lua_istable(L, info)) {
		if (!clear_survival(L, worker, object, false))
			return luaL_error(L, "native survival handoff failed");
		set_boolean("handled", false);
		return finish();
	}
	if (!call_core(L, "native_village_survival_forage_progress",
				{worker, object, info, now, api}, 3))
		return lua_error(L);
	const bool forage_done = lua_toboolean(L, -3) != 0;
	set_boolean("forage_done", forage_done);
	if (forage_done) {
		if (!lua_isnil(L, -2)) {
			lua_pushvalue(L, -2);
			lua_setfield(L, result, "forage_event");
		}
		if (!lua_isnil(L, -1)) {
			lua_pushvalue(L, -1);
			lua_setfield(L, result, "forage_reason");
		}
		set_boolean("handled", false);
		return finish();
	}
	lua_pop(L, 3);
	auto invalid_decision = [&](int error_value) {
		lua_pushvalue(L, error_value);
		lua_setfield(L, result, "decision_error");
		lua_getfield(L, worker, "survival_error_log_at");
		const double log_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		const bool should_log = current_time >= log_at;
		if (should_log) {
			lua_pushnumber(L, current_time + 60.0);
			lua_setfield(L, worker, "survival_error_log_at");
		}
		set_boolean("decision_error_log", should_log);
		if (!clear_survival(L, worker, object, false))
			return luaL_error(L, "native survival handoff failed");
		set_boolean("handled", false);
		return finish();
	};
	if (!call_core(L, "native_village_survival_worker_decision",
				{worker, village, resident, object, now, api, game_time}, 2)) {
		return invalid_decision(absolute_index(L, -1));
	}
	const int decision = absolute_index(L, -2);
	const int detail = absolute_index(L, -1);
	if (!lua_istable(L, decision)) {
		return invalid_decision(lua_toboolean(L, detail) ? detail : decision);
	}
	lua_getfield(L, decision, "action");
	const bool valid_action = lua_type(L, -1) == LUA_TSTRING;
	if (!valid_action) {
		lua_pop(L, 1);
		return invalid_decision(lua_toboolean(L, detail) ? detail : decision);
	}
	const bool log_interrupt = valid_action &&
							   std::string_view(lua_tostring(L, -1)) != "work" &&
							   std::string_view(lua_tostring(L, -1)) != "wait";
	if (log_interrupt) {
		lua_pushvalue(L, -1);
		lua_setfield(L, result, "interrupt_action");
		lua_getfield(L, decision, "reason");
		lua_setfield(L, result, "interrupt_reason");
	}
	lua_pop(L, 1);
	if (!call_core(L, "native_village_apply_survival_decision",
				{worker, object, village, resident, info, decision, now, api}, 1))
		return lua_error(L);
	set_boolean("handled", lua_toboolean(L, -1) != 0);
	lua_pushvalue(L, decision);
	lua_setfield(L, result, "decision");
	return finish();
}

int ModApiFmVillagePlanning::l_native_village_select_role(lua_State *L)
{
	if (!lua_istable(L, 1))
		return invalid(L, "role snapshot must be a table");
	fm_village_needs::RoleSnapshot snapshot;
	if (!read_integer(L, 1, "population", 1, 128, &snapshot.population) ||
			!read_boolean(L, 1, "threat", false, true, &snapshot.threat) ||
			!read_string(L, 1, "fallback", "gatherer", false, &snapshot.fallback))
		return invalid(L, "invalid population, threat, or fallback");

	lua_getfield(L, 1, "roles");
	if (!lua_istable(L, -1))
		return invalid(L, "roles must be a dense array");
	const int roles_table = lua_gettop(L);
	std::array<bool, 16> present{};
	std::size_t count = 0;
	lua_pushnil(L);
	while (lua_next(L, roles_table) != 0) {
		const double index = lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : -1.0;
		if (!std::isfinite(index) || index < 1 || index > 16 ||
				std::floor(index) != index || !lua_istable(L, -1)) {
			lua_pop(L, 2);
			return invalid(L, "roles must contain 1 to 16 dense table entries");
		}
		present[static_cast<std::size_t>(index) - 1] = true;
		++count;
		lua_pop(L, 1);
	}
	if (count == 0)
		return invalid(L, "roles must contain at least one entry");
	for (std::size_t i = 0; i < count; ++i)
		if (!present[i])
			return invalid(L, "roles array has a hole");

	snapshot.roles.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, roles_table, static_cast<lua_Integer>(i));
		const int role_table = lua_gettop(L);
		fm_village_needs::RoleNeed role;
		const bool valid =
				read_string(L, role_table, "role", "", true, &role.role) &&
				read_integer(L, role_table, "current", 0, 128, &role.current) &&
				read_integer(L, role_table, "target", 0, 128, &role.target) &&
				read_number(L, role_table, "demand", 0.0, true, &role.demand) &&
				read_integer(L, role_table, "jobs", 0, 512, &role.jobs);
		lua_pop(L, 1);
		if (!valid)
			return invalid(L, "invalid role entry");
		snapshot.roles.push_back(std::move(role));
	}

	const auto decision = fm_village_needs::select_role(snapshot);
	if (!decision)
		return invalid(L, "invalid role snapshot, duplicate role, or fallback");
	lua_createtable(L, 0, 2);
	lua_pushlstring(L, decision->role.data(), decision->role.size());
	lua_setfield(L, -2, "role");
	lua_pushlstring(L, decision->reason.data(), decision->reason.size());
	lua_setfield(L, -2, "reason");
	return 1;
}
