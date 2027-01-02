// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_worker_common.h"

int ModApiFmMob::l_native_mob_guard_target_select(lua_State *L)
{
	luaL_checkstack(L, 32, "native guard target selection stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_isnumber(L, 5)) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 3;
	}
	const int worker = 1;
	const int village = 2;
	const int entries = 3;
	const int guard_position = 4;
	const double current_time = lua_tonumber(L, 5);
	lua_getglobal(L, "freeminer_villagers");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 3;
	}
	const int api = absolute_index(L, -1);
	lua_getfield(L, village, "meeting");
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 3;
	}
	const int meeting = absolute_index(L, -1);
	struct Candidate
	{
		std::string guid;
		double distance;
	};
	std::vector<Candidate> candidates;
	lua_pushnil(L);
	while (lua_next(L, entries) != 0) {
		const int key = absolute_index(L, -2);
		const int entry = absolute_index(L, -1);
		const bool scan_marker = lua_type(L, key) == LUA_TSTRING &&
								 std::string_view(lua_tostring(L, key)) == "scan_at";
		if (!scan_marker && lua_type(L, key) == LUA_TSTRING && lua_istable(L, entry)) {
			std::size_t guid_length = 0;
			const char *guid_text = lua_tolstring(L, key, &guid_length);
			lua_getfield(L, entry, "object");
			const int object = absolute_index(L, -1);
			if (guid_length > 0 && lua_isuserdata(L, object)) {
				lua_getfield(L, object, "get_guid");
				if (lua_isfunction(L, -1)) {
					lua_pushvalue(L, object);
					if (lua_pcall(L, 1, 1, 0) != 0)
						return lua_error(L);
					const bool guid_matches =
							lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, key);
					lua_pop(L, 1);
					if (guid_matches) {
						if (!push_object_position(L, object)) {
							lua_pop(L, 1);
						} else {
							const int position = absolute_index(L, -1);
							if (!call_core(L, "native_mob_is_defense_threat",
										{village, object}, 1))
								return lua_error(L);
							const bool threat = lua_toboolean(L, -1) != 0;
							lua_pop(L, 1);
							if (threat) {
								double distance = 0.0;
								for (const char *axis : {"x", "y", "z"}) {
									lua_getfield(L, position, axis);
									const double target = lua_isnumber(L, -1)
																  ? lua_tonumber(L, -1)
																  : 0.0;
									lua_pop(L, 1);
									lua_getfield(L, meeting, axis);
									const double center = lua_isnumber(L, -1)
																  ? lua_tonumber(L, -1)
																  : 0.0;
									lua_pop(L, 1);
									const double delta = target - center;
									distance += delta * delta;
								}
								if (distance <= 24.0 * 24.0) {
									candidates.push_back(
											{std::string(guid_text, guid_length),
													distance});
								}
							}
							lua_pop(L, 1);
						}
					}
				} else {
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	std::sort(candidates.begin(), candidates.end(),
			[](const Candidate &first, const Candidate &second) {
				if (first.distance != second.distance)
					return first.distance < second.distance;
				return first.guid < second.guid;
			});
	if (candidates.size() > 8)
		candidates.resize(8);
	auto push_candidate = [&](const std::string &guid) {
		const int base = lua_gettop(L);
		lua_pushlstring(L, guid.data(), guid.size());
		lua_gettable(L, entries);
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			return false;
		}
		lua_getfield(L, -1, "object");
		if (!lua_isuserdata(L, -1)) {
			lua_settop(L, base);
			return false;
		}
		if (!push_object_position(L, -1)) {
			lua_settop(L, base);
			return false;
		}
		return true;
	};
	auto near = [&](int first, int second, double radius) {
		lua_pushnumber(L, radius);
		const int radius_index = absolute_index(L, -1);
		if (!call_core(L, "native_village_near", {first, second, radius_index}, 1)) {
			lua_error(L);
			return false;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	int selected_object_ref = LUA_NOREF;
	int selected_position_ref = LUA_NOREF;
	int selected_intercept_ref = LUA_NOREF;
	const int pursuit_base = lua_gettop(L);
	lua_getfield(L, worker, "defense_pursuit");
	const int pursuit = absolute_index(L, -1);
	if (lua_istable(L, pursuit)) {
		lua_getfield(L, pursuit, "expires");
		const bool active = lua_isnumber(L, -1) && lua_tonumber(L, -1) > current_time;
		lua_pop(L, 1);
		if (active) {
			lua_getfield(L, pursuit, "guid");
			const std::string pursuit_guid =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
			lua_pop(L, 1);
			for (const Candidate &candidate : candidates) {
				if (candidate.guid != pursuit_guid)
					continue;
				const int candidate_base = lua_gettop(L);
				if (push_candidate(candidate.guid)) {
					const int object = absolute_index(L, -2);
					const int position = absolute_index(L, -1);
					lua_getfield(L, pursuit, "position");
					const int pursued_position = absolute_index(L, -1);
					bool accepted = lua_istable(L, pursued_position) &&
									near(position, pursued_position, 2.0);
					lua_pop(L, 1);
					lua_getfield(L, pursuit, "stand");
					const int stand = absolute_index(L, -1);
					int intercept = 0;
					if (accepted && lua_isnil(L, stand)) {
						accepted = near(guard_position, position, 2.4);
					} else if (accepted && lua_istable(L, stand)) {
						accepted = near(stand, position, 3.0);
						if (accepted) {
							if (!call_api(L, api, "is_safe_node_position", {stand}, 1))
								return lua_error(L);
							accepted = lua_toboolean(L, -1) != 0;
							lua_pop(L, 1);
						}
						if (accepted) {
							if (!call_api(L, api, "inside_village", {village, stand}, 1))
								return lua_error(L);
							accepted = lua_toboolean(L, -1) != 0;
							lua_pop(L, 1);
						}
						lua_getfield(L, village, "setup_actor");
						const int actor = absolute_index(L, -1);
						if (accepted && !lua_isnil(L, actor)) {
							if (!call_core(L, "is_protected", {stand, actor}, 1))
								return lua_error(L);
							accepted = !lua_toboolean(L, -1);
							lua_pop(L, 1);
						}
						lua_pop(L, 1);
						if (accepted) {
							lua_pushliteral(L, "");
							const int empty_actor = absolute_index(L, -1);
							if (!call_core(L, "is_protected", {stand, empty_actor}, 1))
								return lua_error(L);
							accepted = !lua_toboolean(L, -1);
							lua_pop(L, 2);
						}
						if (accepted)
							intercept = stand;
					} else {
						accepted = false;
					}
					if (accepted) {
						lua_pushvalue(L, object);
						selected_object_ref = luaL_ref(L, LUA_REGISTRYINDEX);
						lua_pushvalue(L, position);
						selected_position_ref = luaL_ref(L, LUA_REGISTRYINDEX);
						if (intercept) {
							lua_pushvalue(L, intercept);
							selected_intercept_ref = luaL_ref(L, LUA_REGISTRYINDEX);
						}
					}
				}
				lua_settop(L, candidate_base);
				break;
			}
		}
	}
	lua_settop(L, pursuit_base);
	if (selected_object_ref == LUA_NOREF) {
		lua_pushnil(L);
		lua_setfield(L, worker, "defense_pursuit");
		for (const Candidate &candidate : candidates) {
			const int candidate_base = lua_gettop(L);
			if (!push_candidate(candidate.guid))
				continue;
			const int object = absolute_index(L, -2);
			const int position = absolute_index(L, -1);
			int intercept = 0;
			if (!near(guard_position, position, 2.4)) {
				if (!call_core(L, "native_mob_guard_intercept_target",
							{village, guard_position, position}, 1))
					return lua_error(L);
				if (lua_istable(L, -1))
					intercept = absolute_index(L, -1);
			}
			if (near(guard_position, position, 2.4) || intercept) {
				lua_pushvalue(L, object);
				selected_object_ref = luaL_ref(L, LUA_REGISTRYINDEX);
				lua_pushvalue(L, position);
				selected_position_ref = luaL_ref(L, LUA_REGISTRYINDEX);
				if (intercept) {
					lua_pushvalue(L, intercept);
					selected_intercept_ref = luaL_ref(L, LUA_REGISTRYINDEX);
				}
				lua_createtable(L, 0, 4);
				const int next_pursuit = absolute_index(L, -1);
				lua_pushlstring(L, candidate.guid.data(), candidate.guid.size());
				lua_setfield(L, next_pursuit, "guid");
				auto copy_position = [&](int source, const char *field) {
					lua_createtable(L, 0, 3);
					const int copy = absolute_index(L, -1);
					for (const char *axis : {"x", "y", "z"}) {
						lua_getfield(L, source, axis);
						lua_setfield(L, copy, axis);
					}
					lua_setfield(L, next_pursuit, field);
				};
				copy_position(position, "position");
				if (intercept)
					copy_position(intercept, "stand");
				lua_pushnumber(L, current_time + 0.75);
				lua_setfield(L, next_pursuit, "expires");
				lua_setfield(L, worker, "defense_pursuit");
				lua_settop(L, candidate_base);
				break;
			}
			lua_settop(L, candidate_base);
		}
	}
	if (selected_object_ref != LUA_NOREF) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, selected_object_ref);
		lua_rawgeti(L, LUA_REGISTRYINDEX, selected_position_ref);
		if (selected_intercept_ref != LUA_NOREF)
			lua_rawgeti(L, LUA_REGISTRYINDEX, selected_intercept_ref);
		else
			lua_pushnil(L);
		luaL_unref(L, LUA_REGISTRYINDEX, selected_object_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, selected_position_ref);
		if (selected_intercept_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, selected_intercept_ref);
	} else {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
	}
	return 3;
}

int ModApiFmMob::l_native_mob_guard_intercept_target(lua_State *L)
{
	luaL_checkstack(L, 24, "native guard interception stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const int village = 1;
	const int guard_position = 2;
	const int threat_position = 3;
	lua_getglobal(L, "freeminer_villagers");
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int api = absolute_index(L, -1);
	for (const char *name :
			{"find_standing_candidates", "find_reachable_candidate", "inside_village"}) {
		lua_getfield(L, api, name);
		const bool available = lua_isfunction(L, -1);
		lua_pop(L, 1);
		if (!available) {
			lua_pushnil(L);
			return 1;
		}
	}
	lua_getfield(L, village, "setup_actor");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absolute_index(L, -1);
	lua_getfield(L, village, "meeting");
	const int meeting = absolute_index(L, -1);
	lua_createtable(L, 0, 3);
	const int work = absolute_index(L, -1);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, threat_position, axis);
		const double coordinate = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_pushnumber(L, std::floor(coordinate + 0.5));
		lua_setfield(L, work, axis);
	}
	lua_pushinteger(L, 2);
	const int max_down = absolute_index(L, -1);
	lua_pushnil(L);
	const int accept_feet = absolute_index(L, -1);
	lua_pushinteger(L, 2);
	const int max_radius = absolute_index(L, -1);
	if (!call_api(L, api, "find_standing_candidates",
				{work, actor, max_down, accept_feet, max_radius}, 1))
		return lua_error(L);
	const int candidates = absolute_index(L, -1);
	if (!lua_istable(L, candidates)) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(
			L, static_cast<int>(std::min<std::size_t>(lua_objlen(L, candidates), 64)), 0);
	const int safe = absolute_index(L, -1);
	const std::size_t count = std::min<std::size_t>(lua_objlen(L, candidates), 4096);
	std::size_t safe_count = 0;
	for (std::size_t index = 1; index <= count; ++index) {
		const int candidate_base = lua_gettop(L);
		lua_rawgeti(L, candidates, static_cast<int>(index));
		const int candidate = absolute_index(L, -1);
		bool accepted = lua_istable(L, candidate);
		if (accepted) {
			lua_pushnumber(L, 3.0);
			const int radius = absolute_index(L, -1);
			if (!call_core(L, "native_village_near", {candidate, threat_position, radius},
						1))
				return lua_error(L);
			accepted = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		if (accepted) {
			lua_pushnumber(L, 24.0);
			const int radius = absolute_index(L, -1);
			if (!call_core(L, "native_village_near", {candidate, meeting, radius}, 1))
				return lua_error(L);
			accepted = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		if (accepted) {
			if (!call_api(L, api, "inside_village", {village, candidate}, 1))
				return lua_error(L);
			accepted = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		if (accepted) {
			if (!call_core(L, "is_protected", {candidate, actor}, 1))
				return lua_error(L);
			accepted = !lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		if (accepted) {
			lua_pushliteral(L, "");
			const int empty_actor = absolute_index(L, -1);
			if (!call_core(L, "is_protected", {candidate, empty_actor}, 1))
				return lua_error(L);
			accepted = !lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		if (accepted) {
			lua_pushvalue(L, candidate);
			lua_rawseti(L, safe, static_cast<int>(++safe_count));
		}
		lua_settop(L, candidate_base);
	}
	lua_pushinteger(L, 1);
	const int max_jump = absolute_index(L, -1);
	lua_pushinteger(L, 2);
	const int max_drop = absolute_index(L, -1);
	if (!call_api(L, api, "find_reachable_candidate",
				{guard_position, safe, max_jump, max_drop}, 1))
		return lua_error(L);
	return 1;
}

int ModApiFmMob::l_native_mob_guard_attack(lua_State *L)
{
	luaL_checkstack(L, 40, "native guard attack stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isuserdata(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_istable(L, 6) ||
			!lua_isnumber(L, 7)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int worker = 1;
	const int village = 2;
	const int target = 3;
	const int target_position = 4;
	const int guard_position = 5;
	const int attacks = 6;
	const double current_time = lua_tonumber(L, 7);
	lua_pushnumber(L, 2.4);
	const int range = absolute_index(L, -1);
	if (!call_core(L, "native_village_near", {guard_position, target_position, range}, 1))
		return lua_error(L);
	const bool in_range = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!in_range) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	if (!lua_isuserdata(L, object)) {
		lua_pushboolean(L, true);
		return 1;
	}
	if (!push_core_function(L, "set_native_mob_task_target"))
		return luaL_error(L, "native mob task target API is unavailable");
	lua_pushvalue(L, object);
	lua_pushnil(L);
	if (lua_pcall(L, 2, 0, 0) != 0)
		return lua_error(L);
	if (!call_core(L, "line_of_sight", {guard_position, target_position}, 1))
		return lua_error(L);
	const bool visible = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!visible) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, village, "setup_actor");
	const int setup_actor = absolute_index(L, -1);
	if (lua_isnil(L, setup_actor)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absolute_index(L, -1);
	if (!call_core(L, "is_protected", {target_position, actor}, 1))
		return lua_error(L);
	const bool protected_target = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	if (protected_target) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushvalue(L, object);
	lua_gettable(L, attacks);
	const double attack_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (attack_at > current_time) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushvalue(L, object);
	lua_pushnumber(L, current_time + 1.25);
	lua_settable(L, attacks);
	lua_getglobal(L, "freeminer_villagers");
	const int api = absolute_index(L, -1);
	if (!lua_istable(L, api)) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, object, "get_wielded_item");
	int best_ref = LUA_NOREF;
	std::string wielded_name;
	std::string best_name;
	double best_damage = 0.0;
	double best_interval = 1.25;
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const int wielded = absolute_index(L, -1);
		if (call_api(L, api, "sword_rank", {wielded}, 3)) {
			const bool ranked = lua_isnumber(L, -3) && lua_isnumber(L, -2) &&
								lua_type(L, -1) == LUA_TSTRING &&
								lua_tonumber(L, -3) > 0.0 && lua_tonumber(L, -2) > 0.0;
			if (ranked) {
				best_damage = lua_tonumber(L, -3);
				best_interval = lua_tonumber(L, -2);
				best_name = lua_tostring(L, -1);
				lua_pushvalue(L, wielded);
				best_ref = luaL_ref(L, LUA_REGISTRYINDEX);
			}
			lua_pop(L, 3);
		}
		lua_getfield(L, wielded, "get_name");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, wielded);
			if (lua_pcall(L, 1, 1, 0) != 0)
				return lua_error(L);
			if (lua_type(L, -1) == LUA_TSTRING)
				wielded_name = lua_tostring(L, -1);
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "residents");
	const int residents = absolute_index(L, -1);
	if (!lua_istable(L, residents)) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, worker, "resident");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		return 1;
	}
	lua_gettable(L, residents);
	const int resident = absolute_index(L, -1);
	if (!lua_istable(L, resident)) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, resident, "inventory");
	const int inventory = absolute_index(L, -1);
	if (lua_istable(L, inventory)) {
		const std::size_t count = std::min<std::size_t>(lua_objlen(L, inventory), 512);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, inventory, static_cast<int>(index));
			const int item = absolute_index(L, -1);
			if (lua_type(L, item) == LUA_TSTRING &&
					call_api(L, api, "sword_rank", {item}, 3)) {
				const bool ranked = lua_isnumber(L, -3) && lua_isnumber(L, -2) &&
									lua_type(L, -1) == LUA_TSTRING &&
									lua_tonumber(L, -3) > 0.0 &&
									lua_tonumber(L, -2) > 0.0;
				const double damage = ranked ? lua_tonumber(L, -3) : 0.0;
				const double interval = ranked ? lua_tonumber(L, -2) : best_interval;
				const std::string name = ranked ? lua_tostring(L, -1) : "";
				const bool better =
						ranked &&
						(damage > best_damage ||
								(damage == best_damage && interval < best_interval));
				lua_pop(L, 3);
				if (better) {
					lua_getglobal(L, "ItemStack");
					lua_pushvalue(L, item);
					if (lua_pcall(L, 1, 1, 0) == 0 && lua_isuserdata(L, -1)) {
						if (best_ref != LUA_NOREF)
							luaL_unref(L, LUA_REGISTRYINDEX, best_ref);
						best_ref = luaL_ref(L, LUA_REGISTRYINDEX);
						best_damage = damage;
						best_interval = interval;
						best_name = name;
					} else {
						lua_pop(L, 1);
					}
				}
			}
			lua_pop(L, 1);
		}
	}
	const bool wielded =
			best_ref != LUA_NOREF && !wielded_name.empty() && best_name == wielded_name;
	if (best_ref != LUA_NOREF) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, best_ref);
		const int weapon = absolute_index(L, -1);
		lua_getfield(L, weapon, "get_tool_capabilities");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, weapon);
			if (lua_pcall(L, 1, 1, 0) != 0)
				return lua_error(L);
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
		int capabilities = absolute_index(L, -1);
		double interval = 1.25;
		bool has_damage_groups = false;
		if (lua_istable(L, capabilities)) {
			lua_getfield(L, capabilities, "full_punch_interval");
			if (lua_isnumber(L, -1))
				interval = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, capabilities, "damage_groups");
			if (lua_istable(L, -1)) {
				lua_pushnil(L);
				has_damage_groups = lua_next(L, -2) != 0;
				if (has_damage_groups)
					lua_pop(L, 2);
			}
			lua_pop(L, 1);
		}
		if (!has_damage_groups) {
			lua_createtable(L, 0, 3);
			capabilities = absolute_index(L, -1);
			lua_pushnumber(L, 1.25);
			lua_setfield(L, capabilities, "full_punch_interval");
			lua_createtable(L, 0, 1);
			lua_pushnumber(L, 4.0);
			lua_setfield(L, -2, "fleshy");
			lua_setfield(L, capabilities, "damage_groups");
			lua_pushinteger(L, 0);
			lua_setfield(L, capabilities, "punch_attack_uses");
			interval = 1.25;
		}
		lua_createtable(L, 0, 3);
		const int direction = absolute_index(L, -1);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, target_position, axis);
			const double target_axis = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			lua_getfield(L, guard_position, axis);
			const double guard_axis = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			lua_pushnumber(L, target_axis - guard_axis);
			lua_setfield(L, direction, axis);
		}
		lua_getfield(L, target, "punch");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, target);
			lua_pushvalue(L, object);
			lua_pushnumber(L, interval);
			lua_pushvalue(L, capabilities);
			lua_pushvalue(L, direction);
			if (lua_pcall(L, 5, 1, 0) != 0)
				return lua_error(L);
			const double wear = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			if (wielded && wear > 0.0) {
				lua_getfield(L, weapon, "add_wear");
				if (lua_isfunction(L, -1)) {
					lua_pushvalue(L, weapon);
					lua_pushnumber(L, wear);
					if (lua_pcall(L, 2, 0, 0) != 0)
						return lua_error(L);
					lua_getfield(L, object, "set_wielded_item");
					if (lua_isfunction(L, -1)) {
						lua_pushvalue(L, object);
						lua_pushvalue(L, weapon);
						if (lua_pcall(L, 2, 0, 0) != 0)
							return lua_error(L);
					} else {
						lua_pop(L, 1);
					}
				} else {
					lua_pop(L, 1);
				}
			}
		} else {
			lua_pop(L, 1);
		}
		luaL_unref(L, LUA_REGISTRYINDEX, best_ref);
	}
	lua_pushboolean(L, true);
	return 1;
}
