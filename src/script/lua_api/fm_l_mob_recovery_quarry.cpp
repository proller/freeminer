// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_recovery_common.h"

int ModApiFmMob::l_native_mob_resident_recovery_drop_state(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_isnumber(L, 2) || !lua_istable(L, 4))
		return luaL_error(L, "invalid resident recovery drop state arguments");
	const int worker = absolute_index(L, 1);
	const double now = lua_tonumber(L, 2);
	const int task = absolute_index(L, 3);
	const int current_pos = absolute_index(L, 4);
	if (!std::isfinite(now))
		return luaL_error(L, "invalid resident recovery drop state time");
	const bool arrived = lua_type(L, task) == LUA_TSTRING &&
						 std::strcmp(lua_tostring(L, task), "arrived") == 0;
	bool failed_drop_waiting = false;
	if (arrived) {
		lua_getfield(L, worker, "travel");
		const int travel = absolute_index(L, -1);
		if (lua_istable(L, travel)) {
			lua_getfield(L, worker, "unreachable_drop_job");
			const int unreachable_job = absolute_index(L, -1);
			lua_getfield(L, travel, "job");
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "id");
				const bool same_job = lua_rawequal(L, unreachable_job, -1) != 0;
				lua_pop(L, 1);
				lua_getfield(L, worker, "unreachable_drop_since");
				const bool has_drop_time = lua_isnumber(L, -1);
				const double drop_since = has_drop_time ? lua_tonumber(L, -1) : 0.0;
				lua_pop(L, 1);
				failed_drop_waiting =
						same_job && has_drop_time && now - drop_since >= 15.0;
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	bool log_failed_drop = false;
	if (failed_drop_waiting) {
		lua_getfield(L, worker, "failed_drop_recovery_log_at");
		const double log_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		log_failed_drop = now >= log_at;
		if (log_failed_drop) {
			lua_pushnumber(L, now + 30.0);
			lua_setfield(L, worker, "failed_drop_recovery_log_at");
			double x = 0.0, y = 0.0, z = 0.0;
			position(L, current_pos, x, y, z);
			std::ostringstream message;
			message << "[fm_villagers] event=failed_drop_trap_detected village="
					<< field_text(L, worker, "village")
					<< " resident=" << field_text(L, worker, "resident")
					<< " job=" << field_text(L, worker, "unreachable_drop_job")
					<< " position=" << x << "," << y << "," << z;
			log_recovery_event(L, "action", message.str());
		}
	}
	lua_pushboolean(L, failed_drop_waiting);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_recovery_quarry_route_state(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_isnumber(L, 2) || !lua_istable(L, 3) ||
			!lua_isboolean(L, 4) || !lua_isnumber(L, 5))
		return luaL_error(L, "invalid resident quarry route recovery arguments");
	const int worker = absolute_index(L, 1);
	const double now = lua_tonumber(L, 2);
	const int current_pos = absolute_index(L, 3);
	const bool actual_trapped = lua_toboolean(L, 4) != 0;
	const double raised_sides = lua_tonumber(L, 5);
	const int task = absolute_index(L, 6);
	if (!std::isfinite(now))
		return luaL_error(L, "invalid resident quarry route recovery time");
	lua_getfield(L, worker, "quarry_route_blocked_at");
	const bool has_blocked_time = lua_isnumber(L, -1);
	const double blocked_at = has_blocked_time ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	const bool stalled = has_blocked_time && now - blocked_at >= 20.0;
	if (stalled) {
		lua_getfield(L, worker, "quarry_route_recovery_log_at");
		const double log_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (now >= log_at) {
			lua_pushnumber(L, now + 30.0);
			lua_setfield(L, worker, "quarry_route_recovery_log_at");
			double x = 0.0, y = 0.0, z = 0.0;
			position(L, current_pos, x, y, z);
			std::ostringstream message;
			message << "[fm_villagers] event=quarry_route_recovery village="
					<< field_text(L, worker, "village")
					<< " resident=" << field_text(L, worker, "resident")
					<< " position=" << x << "," << y << "," << z
					<< " actual_hole=" << (actual_trapped ? "true" : "false")
					<< " raised_sides=" << raised_sides
					<< " task=" << display_value(L, task) << " embedded=false";
			log_recovery_event(L, "action", message.str());
		}
	}
	lua_pushboolean(L, stalled);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_recovery_quarry_tread_state(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_isnumber(L, 5) || !lua_isboolean(L, 6) ||
			!lua_isboolean(L, 7) || !lua_isboolean(L, 8))
		return luaL_error(L, "invalid resident quarry tread recovery arguments");
	const int api = absolute_index(L, 1);
	const int village = absolute_index(L, 2);
	const int worker = absolute_index(L, 3);
	const int center = absolute_index(L, 4);
	const double now = lua_tonumber(L, 5);
	bool trapped = lua_toboolean(L, 6) != 0;
	bool shallow_pit = lua_toboolean(L, 7) != 0;
	const bool route_stalled = lua_toboolean(L, 8) != 0;
	double center_x = 0.0, center_y = 0.0, center_z = 0.0;
	if (!std::isfinite(now) || !position(L, center, center_x, center_y, center_z))
		return luaL_error(L, "invalid resident quarry tread recovery state");
	bool planned_tread = false;
	if (trapped) {
		const int base = lua_gettop(L);
		if (call_api(L, api, "quarry_descent_safe_tread", {village, center}, 1)) {
			planned_tread = lua_toboolean(L, -1) != 0;
			lua_settop(L, base);
		} else if (lua_gettop(L) > base) {
			return lua_error(L);
		}
	}
	if (route_stalled) {
		trapped = true;
		planned_tread = false;
	}
	bool active_quarry_job = false;
	if (planned_tread) {
		lua_getfield(L, api, "quarry_descent_area_id");
		const int quarry_area_id = absolute_index(L, -1);
		lua_getfield(L, worker, "travel");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "job");
			if (lua_istable(L, -1)) {
				const int job = absolute_index(L, -1);
				lua_getfield(L, job, "kind");
				const bool is_gather = lua_type(L, -1) == LUA_TSTRING &&
									   std::strcmp(lua_tostring(L, -1), "gather") == 0;
				lua_pop(L, 1);
				lua_getfield(L, job, "area_id");
				const bool same_area = lua_rawequal(L, quarry_area_id, -1) != 0;
				lua_pop(L, 1);
				active_quarry_job = is_gather && same_area;
				lua_getfield(L, job, "kind");
				const bool is_delivery = lua_type(L, -1) == LUA_TSTRING &&
										 std::strcmp(lua_tostring(L, -1), "deliver") == 0;
				lua_pop(L, 1);
				if (is_delivery && !active_quarry_job) {
					lua_getfield(L, village, "jobs");
					const int jobs = absolute_index(L, -1);
					if (lua_istable(L, jobs)) {
						lua_getfield(L, worker, "resident");
						const int resident_id = absolute_index(L, -1);
						for (std::size_t index = 1; index <= lua_objlen(L, jobs);
								++index) {
							lua_rawgeti(L, jobs, static_cast<int>(index));
							if (!lua_istable(L, -1)) {
								lua_pop(L, 1);
								continue;
							}
							const int queued = absolute_index(L, -1);
							lua_getfield(L, queued, "kind");
							const bool gather =
									lua_type(L, -1) == LUA_TSTRING &&
									std::strcmp(lua_tostring(L, -1), "gather") == 0;
							lua_pop(L, 1);
							lua_getfield(L, queued, "area_id");
							const bool same_area =
									lua_rawequal(L, quarry_area_id, -1) != 0;
							lua_pop(L, 1);
							lua_getfield(L, queued, "harvest_phase");
							const bool harvested =
									lua_type(L, -1) == LUA_TSTRING &&
									std::strcmp(lua_tostring(L, -1), "harvested") == 0;
							lua_pop(L, 1);
							lua_getfield(L, queued, "resident");
							const bool same_resident =
									lua_rawequal(L, resident_id, -1) != 0;
							lua_pop(L, 1);
							lua_pop(L, 1);
							if (gather && same_area && harvested && same_resident) {
								active_quarry_job = true;
								break;
							}
						}
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (active_quarry_job) {
			trapped = false;
			shallow_pit = false;
			lua_pushnil(L);
			lua_setfield(L, worker, "quarry_tread_wait_pos");
			lua_pushnil(L);
			lua_setfield(L, worker, "quarry_tread_wait_since");
		} else {
			lua_getfield(L, worker, "quarry_tread_wait_pos");
			double wait_x = 0.0, wait_y = 0.0, wait_z = 0.0;
			const bool has_wait_pos = position(L, -1, wait_x, wait_y, wait_z);
			lua_pop(L, 1);
			const double dx = center_x - wait_x;
			const double dy = center_y - wait_y;
			const double dz = center_z - wait_z;
			if (!has_wait_pos || dx * dx + dy * dy + dz * dz > 0.01) {
				push_position(L, center_x, center_y, center_z);
				lua_setfield(L, worker, "quarry_tread_wait_pos");
				lua_pushnumber(L, now);
				lua_setfield(L, worker, "quarry_tread_wait_since");
			}
			lua_getfield(L, worker, "quarry_tread_wait_since");
			const double wait_since = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : now;
			lua_pop(L, 1);
			if (now - wait_since < 15.0)
				trapped = false;
		}
	} else {
		lua_pushnil(L);
		lua_setfield(L, worker, "quarry_tread_wait_pos");
		lua_pushnil(L);
		lua_setfield(L, worker, "quarry_tread_wait_since");
	}
	lua_pushboolean(L, planned_tread);
	lua_pushboolean(L, trapped);
	lua_pushboolean(L, shallow_pit);
	return 3;
}

int ModApiFmMob::l_native_mob_resident_recovery_quarry_escape(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_isuserdata(L, 2) || !lua_istable(L, 3) ||
			!lua_isboolean(L, 4) || !lua_isboolean(L, 5) || !lua_isboolean(L, 6) ||
			!lua_istable(L, 7))
		return luaL_error(L, "invalid resident quarry escape arguments");
	const int worker = absolute_index(L, 1);
	const int object = absolute_index(L, 2);
	const int center = absolute_index(L, 3);
	const bool trapped = lua_toboolean(L, 4) != 0;
	const bool shallow_pit = lua_toboolean(L, 5) != 0;
	const bool route_stalled = lua_toboolean(L, 6) != 0;
	const int api = absolute_index(L, 7);
	lua_getfield(L, worker, "travel");
	const bool has_travel = lua_istable(L, -1);
	const int travel = absolute_index(L, -1);
	bool already_escaping = false;
	if (has_travel) {
		lua_getfield(L, travel, "job");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "managed_adapter");
			already_escaping = lua_type(L, -1) == LUA_TSTRING &&
							   std::strcmp(lua_tostring(L, -1), "quarry_escape") == 0;
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (already_escaping || !(trapped || (shallow_pit && has_travel) || route_stalled)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, worker, "village");
	const int village_id = absolute_index(L, -1);
	lua_getfield(L, worker, "resident");
	const int resident_id = absolute_index(L, -1);
	const int base = lua_gettop(L);
	if (!call_api(L, api, "plan_quarry_escape_clearance",
				{village_id, resident_id, object, center}, 1)) {
		if (lua_gettop(L) > base)
			return lua_error(L);
		lua_pop(L, 3);
		lua_pushboolean(L, false);
		return 1;
	}
	const bool queued = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	if (!queued) {
		lua_pop(L, 3);
		lua_pushboolean(L, false);
		return 1;
	}
	if (has_travel) {
		lua_getfield(L, api, "end_travel");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, travel);
			lua_pushboolean(L, false);
			if (lua_pcall(L, 2, 0, 0) != 0)
				return lua_error(L);
		} else {
			lua_pop(L, 1);
		}
		lua_pushnil(L);
		lua_setfield(L, worker, "travel");
	}
	lua_pushnil(L);
	lua_setfield(L, worker, "last_recovery_reason");
	lua_pop(L, 3);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_recovery_path_clearance(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_istable(L, 4))
		return luaL_error(L, "invalid resident path clearance recovery arguments");
	const int worker = absolute_index(L, 1);
	const int center = absolute_index(L, 2);
	const double foot_y = lua_tonumber(L, 3);
	const int api = absolute_index(L, 4);
	double center_x = 0.0, center_y = 0.0, center_z = 0.0;
	if (!std::isfinite(foot_y) || !position(L, center, center_x, center_y, center_z))
		return luaL_error(L, "invalid resident path clearance recovery state");
	lua_getfield(L, worker, "travel");
	const bool has_travel = lua_istable(L, -1);
	const int travel = absolute_index(L, -1);
	if (!has_travel) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, travel, "job");
	bool stuck_path_cut = false;
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "managed_adapter");
		stuck_path_cut = lua_type(L, -1) == LUA_TSTRING &&
						 std::strcmp(lua_tostring(L, -1), "stuck_path_cut") == 0;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	if (stuck_path_cut) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	push_position(L, center_x, foot_y, center_z);
	const int feet = absolute_index(L, -1);
	const int base = lua_gettop(L);
	if (!call_api(L, api, "plan_stuck_path_cut", {worker, feet}, 1)) {
		if (lua_gettop(L) > base)
			return lua_error(L);
		lua_settop(L, base - 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int queued_value = base + 1;
	const bool queued = lua_toboolean(L, -1) != 0;
	if (!queued) {
		lua_settop(L, base - 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int link_base = lua_gettop(L);
	if (!call_api(L, api, "link_stuck_path_clearance", {worker, queued_value}, 0) &&
			lua_gettop(L) > link_base)
		return lua_error(L);
	lua_settop(L, link_base);
	lua_getfield(L, api, "end_travel");
	bool ended = false;
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, travel);
		lua_pushboolean(L, false);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		ended = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	if (ended) {
		lua_pushnil(L);
		lua_setfield(L, worker, "travel");
		lua_pushnil(L);
		lua_setfield(L, worker, "stranded_since");
		lua_pushnil(L);
		lua_setfield(L, worker, "stranded_pos");
	}
	lua_settop(L, base - 1);
	lua_pushboolean(L, ended);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_recovery_find_landing(lua_State *L)
{
	luaL_checkstack(L, 24, "resident recovery route scan stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_isnumber(L, 5) || !lua_isuserdata(L, 6) ||
			!lua_istable(L, 7) || lua_type(L, 8) != LUA_TSTRING || !lua_istable(L, 9) ||
			!lua_isboolean(L, 10) || !lua_isnumber(L, 11) || !lua_isboolean(L, 12) ||
			!lua_istable(L, 13)) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_newtable(L);
		lua_newtable(L);
		return 4;
	}
	const int api = absolute_index(L, 1);
	const int village = absolute_index(L, 2);
	const int worker = absolute_index(L, 3);
	const int center = absolute_index(L, 4);
	const double foot_y = lua_tonumber(L, 5);
	const int object = absolute_index(L, 6);
	const int box = absolute_index(L, 7);
	const int actor = absolute_index(L, 8);
	const int recovery_targets = absolute_index(L, 9);
	const bool embedded = lua_toboolean(L, 10) != 0;
	const double now = lua_tonumber(L, 11);
	const bool trapped = lua_toboolean(L, 12) != 0;
	const int current_pos = absolute_index(L, 13);
	double center_x = 0.0, center_y = 0.0, center_z = 0.0;
	if (!std::isfinite(foot_y) || !position(L, center, center_x, center_y, center_z)) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_newtable(L);
		lua_newtable(L);
		return 4;
	}

	struct Destination
	{
		double x;
		double y;
		double z;
	};
	std::vector<Destination> destinations;
	auto add_destination = [&](int table) {
		double x = 0.0, y = 0.0, z = 0.0;
		if (!position(L, table, x, y, z))
			return;
		const auto duplicate = std::find_if(
				destinations.begin(), destinations.end(), [&](const Destination &entry) {
					return entry.x == x && entry.y == y && entry.z == z;
				});
		if (duplicate == destinations.end())
			destinations.push_back({x, y, z});
	};
	lua_getfield(L, worker, "travel");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "job");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "target");
			add_destination(-1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_getfield(L, village, "stockpile");
	add_destination(-1);
	lua_pop(L, 1);
	lua_getfield(L, village, "meeting");
	add_destination(-1);
	lua_pop(L, 1);

	std::map<std::string, std::size_t> rejection_counts;
	std::vector<std::string> rejection_samples;
	auto find_candidate = [&](double feet_x, double feet_y, double feet_z,
								  bool allow_water, int preferred, Destination *target) {
		lua_pushcfunction(L, l_native_mob_resident_recovery_candidate);
		lua_pushvalue(L, api);
		lua_pushvalue(L, village);
		lua_pushvalue(L, object);
		push_position(L, feet_x, feet_y, feet_z);
		lua_pushvalue(L, box);
		lua_pushvalue(L, actor);
		lua_pushvalue(L, recovery_targets);
		if (preferred)
			lua_pushvalue(L, preferred);
		else
			lua_pushnil(L);
		lua_pushboolean(L, allow_water);
		lua_call(L, 9, 2);
		double target_x = 0.0, target_y = 0.0, target_z = 0.0;
		const bool valid = position(L, -2, target_x, target_y, target_z);
		if (valid) {
			*target = {target_x, target_y, target_z};
			lua_pop(L, 2);
			return true;
		}
		const std::string reason = lua_type(L, -1) == LUA_TSTRING
										   ? lua_tostring(L, -1)
										   : "unloaded_or_unknown_definition";
		++rejection_counts[reason];
		if (rejection_samples.size() < 6) {
			std::ostringstream sample;
			sample << reason << "[" << feet_x << "," << feet_y << "," << feet_z << "]";
			rejection_samples.push_back(sample.str());
		}
		lua_pop(L, 2);
		return false;
	};
	auto route_reachable = [&](const Destination &target, const Destination &goal) {
		const int base = lua_gettop(L);
		push_position(L, target.x, target.y, target.z);
		const int target_position = absolute_index(L, -1);
		push_position(L, goal.x, goal.y, goal.z);
		const int goal_position = absolute_index(L, -1);
		lua_pushinteger(L, 1);
		const int path_mode = absolute_index(L, -1);
		lua_pushinteger(L, 2);
		const int path_depth = absolute_index(L, -1);
		lua_pushinteger(L, 2);
		const int path_radius = absolute_index(L, -1);
		const bool called = call_core(L, "native_mob_has_ground_path",
				{target_position, goal_position, path_mode, path_depth, path_radius}, 1);
		const bool reachable = called && lua_toboolean(L, -1) != 0;
		lua_settop(L, base);
		return reachable;
	};

	std::optional<Destination> preferred_landing;
	std::set<std::tuple<double, double, double>> route_checked;
	std::size_t route_probes = 0;
	constexpr std::size_t max_route_probes = 24;
	constexpr int route_vertical_offsets[] = {0, 1, 2, -1, -2};
	for (bool allow_water : {false, true}) {
		for (int radius = 1;
				radius <= 8 && route_probes < max_route_probes && !preferred_landing;
				radius++) {
			for (int x = -radius;
					x <= radius && route_probes < max_route_probes && !preferred_landing;
					++x) {
				for (int z = -radius; z <= radius && route_probes < max_route_probes &&
									  !preferred_landing;
						++z) {
					if (std::max(std::abs(x), std::abs(z)) != radius)
						continue;
					for (int dy : route_vertical_offsets) {
						Destination target{};
						if (find_candidate(center_x + x, foot_y + dy, center_z + z,
									allow_water, 0, &target) &&
								route_checked.emplace(target.x, target.y, target.z)
										.second) {
							++route_probes;
							for (const Destination &goal : destinations) {
								if (route_reachable(target, goal)) {
									preferred_landing = target;
									break;
								}
							}
						}
						if (preferred_landing || route_probes >= max_route_probes)
							break;
					}
				}
			}
		}
		if (preferred_landing)
			break;
	}
	int preferred_position = 0;
	if (preferred_landing) {
		push_position(
				L, preferred_landing->x, preferred_landing->y, preferred_landing->z);
		preferred_position = absolute_index(L, -1);
	}

	std::vector<Destination> fallback_destinations;
	if (destinations.size() > 0)
		fallback_destinations.push_back(destinations.front());
	Destination stockpile{};
	bool has_stockpile = false;
	lua_getfield(L, village, "stockpile");
	has_stockpile = position(L, -1, stockpile.x, stockpile.y, stockpile.z);
	lua_pop(L, 1);
	if (!has_stockpile) {
		lua_getfield(L, village, "meeting");
		has_stockpile = position(L, -1, stockpile.x, stockpile.y, stockpile.z);
		lua_pop(L, 1);
	}
	if (has_stockpile && (fallback_destinations.empty() ||
								 fallback_destinations.front().x != stockpile.x ||
								 fallback_destinations.front().y != stockpile.y ||
								 fallback_destinations.front().z != stockpile.z))
		fallback_destinations.push_back(stockpile);

	std::size_t elevated_path_probes = 0;
	std::optional<Destination> selected;
	for (bool allow_water : {false, true}) {
		for (int radius = embedded ? 0 : 1; radius <= 8 && !selected; ++radius) {
			for (int x = -radius; x <= radius && !selected; ++x) {
				for (int z = -radius; z <= radius && !selected; ++z) {
					if (std::max(std::abs(x), std::abs(z)) != radius)
						continue;
					std::vector<int> offsets;
					if (radius == 0)
						offsets = {3, 4};
					else if (embedded)
						offsets = {0, 1, 2, 3, 4, -1, -2};
					else
						offsets = {0, 1, 2, -1, -2};
					for (int dy : offsets) {
						Destination target{};
						if (!find_candidate(center_x + x, foot_y + dy, center_z + z,
									allow_water, preferred_position, &target))
							continue;
						if (embedded && dy >= 3 && !preferred_landing &&
								elevated_path_probes < 4) {
							++elevated_path_probes;
							for (const Destination &goal : fallback_destinations) {
								if (route_reachable(target, goal)) {
									preferred_landing = target;
									break;
								}
							}
						}
						selected = target;
						break;
					}
				}
			}
		}
		if (selected)
			break;
	}

	if (selected)
		push_position(L, selected->x, selected->y, selected->z);
	else {
		lua_pushnil(L);
		lua_getfield(L, worker, "recovery_failure_log_at");
		const double log_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (std::isfinite(now) && now >= log_at) {
			lua_pushnumber(L, now + 30.0);
			lua_setfield(L, worker, "recovery_failure_log_at");
			double pos_x = 0.0, pos_y = 0.0, pos_z = 0.0;
			position(L, current_pos, pos_x, pos_y, pos_z);
			std::ostringstream reasons;
			bool first = true;
			for (const auto &[reason, count] : rejection_counts) {
				if (!first)
					reasons << ",";
				first = false;
				reasons << reason << "=" << count;
			}
			std::ostringstream samples;
			for (std::size_t i = 0; i < rejection_samples.size(); ++i) {
				if (i)
					samples << " | ";
				samples << rejection_samples[i];
			}
			std::ostringstream message;
			message << "[fm_villagers] event=resident_recovery_blocked village="
					<< field_text(L, worker, "village")
					<< " resident=" << field_text(L, worker, "resident")
					<< " reason=no_safe_landing embedded="
					<< (embedded ? "true" : "false")
					<< " one_node_hole=" << (trapped ? "true" : "false")
					<< " position=" << pos_x << "," << pos_y << "," << pos_z
					<< " rejected=" << reasons.str() << " samples=" << samples.str();
			log_recovery_event(L, "warning", message.str());
		}
	}
	if (preferred_landing)
		push_position(
				L, preferred_landing->x, preferred_landing->y, preferred_landing->z);
	else
		lua_pushnil(L);
	lua_newtable(L);
	for (const auto &[reason, count] : rejection_counts) {
		lua_pushinteger(L, static_cast<lua_Integer>(count));
		lua_setfield(L, -2, reason.c_str());
	}
	lua_createtable(L, static_cast<int>(rejection_samples.size()), 0);
	for (std::size_t i = 0; i < rejection_samples.size(); ++i) {
		lua_pushlstring(L, rejection_samples[i].data(), rejection_samples[i].size());
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	return 4;
}
