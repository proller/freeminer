// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_job_cargo_common.h"

int ModApiFmMob::l_native_mob_job_claim_state(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checknumber(L, 5);
	luaL_checktype(L, 7, LUA_TNUMBER);
	luaL_checktype(L, 9, LUA_TTABLE);
	luaL_checktype(L, 10, LUA_TBOOLEAN);

	lua_newtable(L);
	const int result = lua_gettop(L);

	lua_pushcfunction(L, l_native_mob_job_occupancy);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_isnoneornil(L, 8))
		lua_pushnil(L);
	else
		lua_pushvalue(L, 8);
	lua_call(L, 3, 1);
	lua_setfield(L, result, "occupied");

	lua_pushcfunction(L, l_native_mob_job_dependency_state);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 5);
	if (lua_isnoneornil(L, 6))
		lua_pushnil(L);
	else
		lua_pushvalue(L, 6);
	lua_call(L, 3, 1);
	lua_setfield(L, result, "dependencies");

	lua_pushcfunction(L, l_native_mob_job_cargo_state);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 7);
	lua_call(L, 4, 1);
	lua_setfield(L, result, "cargo");

	const std::size_t count = lua_objlen(L, 1);
	bool needs_hoe = false;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "kind");
			needs_hoe = lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "prepare_soil";
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (needs_hoe)
			break;
	}
	bool inventory_has_hoe = false;
	if (needs_hoe && lua_toboolean(L, 10)) {
		lua_getfield(L, 4, "inventory");
		if (lua_istable(L, -1)) {
			const int inventory = lua_gettop(L);
			IItemDefManager *itemdef = getGameDef(L)->idef();
			const std::size_t inventory_count = lua_objlen(L, inventory);
			for (std::size_t i = 1; i <= inventory_count; ++i) {
				lua_rawgeti(L, inventory, static_cast<int>(i));
				if (lua_type(L, -1) == LUA_TSTRING) {
					ItemStack stack = read_item(L, -1, itemdef);
					if (!stack.empty()) {
						const ItemDefinition &definition = stack.getDefinition(itemdef);
						const auto hoe_group = definition.groups.find("hoe");
						inventory_has_hoe = definition.type == ITEM_TOOL &&
											hoe_group != definition.groups.end() &&
											hoe_group->second > 0;
					}
				}
				lua_pop(L, 1);
				if (inventory_has_hoe)
					break;
			}
		}
		lua_pop(L, 1);
	}
	lua_createtable(L, static_cast<int>(count), 0);
	const int resident_results = lua_gettop(L);
	lua_createtable(L, static_cast<int>(count), 0);
	const int bootstrap_results = lua_gettop(L);
	lua_createtable(L, static_cast<int>(count), 0);
	const int tool_results = lua_gettop(L);
	const bool bootstrap_pending = [&]() {
		lua_getfield(L, 9, "bootstrap_stockpile_pending");
		const bool pending = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return pending;
	}();
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const int job = lua_gettop(L);
		auto matches_or_unassigned = [&](const char *field) {
			lua_getfield(L, job, field);
			const bool matches = !lua_toboolean(L, -1) || lua_equal(L, -1, 3);
			lua_pop(L, 1);
			return matches;
		};
		const bool resident_ready = matches_or_unassigned("resident") &&
									matches_or_unassigned("assigned_resident");
		lua_getfield(L, job, "kind");
		const bool needs_job_hoe =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == "prepare_soil";
		lua_pop(L, 1);
		const bool tool_ready =
				!needs_job_hoe || (lua_toboolean(L, 10) && inventory_has_hoe);
		bool bootstrap_ready = !bootstrap_pending;
		if (bootstrap_pending) {
			lua_getfield(L, job, "kind");
			const bool build = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "build";
			lua_pop(L, 1);
			lua_getfield(L, job, "managed_adapter");
			const bool stockpile =
					lua_type(L, -1) == LUA_TSTRING &&
					std::string_view(lua_tostring(L, -1)) == "bootstrap_stockpile";
			lua_pop(L, 1);
			lua_getfield(L, 9, "bootstrap_stockpile_resident");
			if (!lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				lua_pushliteral(L, "resident_1");
			}
			const bool bootstrap_resident = lua_equal(L, -1, 3);
			lua_pop(L, 1);
			bootstrap_ready = build && stockpile && bootstrap_resident;
		}
		lua_pushboolean(L, resident_ready);
		lua_rawseti(L, resident_results, static_cast<int>(i));
		lua_pushboolean(L, bootstrap_ready);
		lua_rawseti(L, bootstrap_results, static_cast<int>(i));
		lua_pushboolean(L, tool_ready);
		lua_rawseti(L, tool_results, static_cast<int>(i));
		lua_pop(L, 1);
	}
	lua_pushboolean(L, needs_hoe);
	lua_setfield(L, result, "needs_hoe");
	lua_setfield(L, result, "tool");
	lua_setfield(L, result, "bootstrap");
	lua_setfield(L, result, "resident");
	return 1;
}

int ModApiFmMob::l_native_mob_villager_job_states(lua_State *L)
{
	luaL_checkstack(L, 28, "native villager job state stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			!lua_istable(L, 4) || !lua_isnumber(L, 5) ||
			(!lua_isnil(L, 6) && !lua_isnumber(L, 6)) ||
			(!lua_isnil(L, 7) && !lua_istable(L, 7)) || !lua_istable(L, 9))
		return luaL_error(L, "invalid villager job state arguments");
	const int jobs = absolute_index(L, 1);
	const int active = absolute_index(L, 2);
	const int resident_id = absolute_index(L, 3);
	const int resident = absolute_index(L, 4);
	const int now = absolute_index(L, 5);
	const int ignored_job_id = absolute_index(L, 6);
	const int village = absolute_index(L, 7);
	const int object = absolute_index(L, 8);
	const int api = absolute_index(L, 9);
	auto fail = [L](const char *message) {
		lua_settop(L, 9);
		for (int i = 0; i < 6; ++i)
			lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushstring(L, message);
		lua_pushnil(L);
		return 9;
	};
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_gametime");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		if (lua_pcall(L, 0, 1, 0) != 0) {
			lua_settop(L, base);
			lua_pushnil(L);
		} else if (lua_type(L, -1) != LUA_TNUMBER ||
				   !std::isfinite(lua_tonumber(L, -1)) || lua_tonumber(L, -1) < 0.0) {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	const int world_now = absolute_index(L, -1);
	lua_getfield(L, api, "resident_inventory_size");
	const int inventory_size = absolute_index(L, -1);
	if (!lua_isnumber(L, inventory_size))
		return fail("native job claim state unavailable");
	lua_getfield(L, api, "is_farming_hoe");
	const bool has_hoe_api = lua_isfunction(L, -1);
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_mob_job_claim_state);
	lua_pushvalue(L, jobs);
	lua_pushvalue(L, active);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, now);
	lua_pushvalue(L, world_now);
	lua_pushvalue(L, inventory_size);
	if (lua_isnil(L, ignored_job_id))
		lua_pushnil(L);
	else
		lua_pushvalue(L, ignored_job_id);
	if (lua_istable(L, village))
		lua_pushvalue(L, village);
	else
		lua_pushnil(L);
	lua_pushboolean(L, has_hoe_api);
	if (lua_pcall(L, 10, 1, 0) != 0)
		return fail("native job claim state failed");
	if (!lua_istable(L, -1))
		return fail("native job claim state failed");
	const int state = absolute_index(L, -1);
	const std::size_t count = lua_objlen(L, jobs);
	auto valid_boolean_array = [&](const char *name) {
		lua_getfield(L, state, name);
		const int values = absolute_index(L, -1);
		bool valid = lua_istable(L, values) && lua_objlen(L, values) == count;
		for (std::size_t i = 1; valid && i <= count; ++i) {
			lua_rawgeti(L, values, static_cast<int>(i));
			valid = lua_isboolean(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		return valid;
	};
	if (!valid_boolean_array("occupied") || !valid_boolean_array("cargo") ||
			!valid_boolean_array("resident") || !valid_boolean_array("bootstrap") ||
			!valid_boolean_array("tool"))
		return fail("native job claim state failed");
	lua_getfield(L, state, "dependencies");
	const int dependencies = absolute_index(L, -1);
	bool dependencies_valid =
			lua_istable(L, dependencies) && lua_objlen(L, dependencies) == count;
	for (std::size_t i = 1; dependencies_valid && i <= count; ++i) {
		lua_rawgeti(L, dependencies, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			dependencies_valid = false;
		} else {
			lua_getfield(L, -1, "retry_ready");
			dependencies_valid = lua_isboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, -1, "dependencies_ready");
			dependencies_valid = dependencies_valid && lua_isboolean(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	if (!dependencies_valid)
		return fail("native job claim state failed");
	lua_getfield(L, state, "needs_hoe");
	const bool needs_hoe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	bool wielded_hoe = false;
	if (needs_hoe && has_hoe_api && !lua_isnil(L, object)) {
		lua_getfield(L, object, "get_wielded_item");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, object);
			if (lua_pcall(L, 1, 1, 0) != 0)
				return fail("wielded item lookup failed");
			const int wielded = absolute_index(L, -1);
			lua_getfield(L, api, "is_farming_hoe");
			lua_pushvalue(L, wielded);
			if (lua_pcall(L, 1, 1, 0) != 0)
				return fail("farming hoe check failed");
			wielded_hoe = lua_toboolean(L, -1) != 0;
			lua_pop(L, 2);
		} else {
			lua_pop(L, 1);
		}
	}
	lua_getfield(L, state, "occupied");
	lua_getfield(L, state, "dependencies");
	lua_getfield(L, state, "cargo");
	lua_getfield(L, state, "resident");
	lua_getfield(L, state, "bootstrap");
	lua_getfield(L, state, "tool");
	lua_pushboolean(L, wielded_hoe);
	lua_pushnil(L);
	lua_pushvalue(L, state);
	return 9;
}

int ModApiFmMob::l_native_mob_villager_should_preempt(lua_State *L)
{
	luaL_checkstack(L, 56, "native villager preemption stack");
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && !lua_isfunction(L, 2)) ||
			!lua_istable(L, 3) || !lua_isfunction(L, 4) || !lua_isfunction(L, 5) ||
			!lua_isnumber(L, 6) || !lua_isfunction(L, 7) || !lua_isfunction(L, 8) ||
			!lua_isfunction(L, 9))
		return luaL_error(L, "invalid villager preemption arguments");
	const int travel = 1;
	const int eligible = 2;
	const int api = 3;
	const int load = 4;
	const int expire = 5;
	const int priority_delta = 6;
	const int cargo_available = 7;
	const int cached_routes = 8;
	const int cancel_routes = 9;
	const int base = lua_gettop(L);
	auto result = [L, base](bool should_preempt, const char *reason = nullptr) {
		lua_settop(L, base);
		lua_pushboolean(L, should_preempt);
		if (reason)
			lua_pushstring(L, reason);
		else
			lua_pushnil(L);
		return 2;
	};
	lua_getfield(L, travel, "village");
	const int village_id = absolute_index(L, -1);
	lua_getfield(L, travel, "resident");
	const int resident_id = absolute_index(L, -1);
	lua_getfield(L, travel, "job");
	const int traveling_job = absolute_index(L, -1);
	if (lua_type(L, village_id) != LUA_TSTRING ||
			lua_type(L, resident_id) != LUA_TSTRING || !lua_istable(L, traveling_job))
		return result(false);
	lua_getfield(L, traveling_job, "id");
	const int job_id = absolute_index(L, -1);
	lua_getfield(L, traveling_job, "priority");
	const int travel_priority = absolute_index(L, -1);
	if (!lua_isnumber(L, job_id) || !lua_isnumber(L, travel_priority))
		return result(false);
	lua_pushvalue(L, load);
	lua_pushvalue(L, village_id);
	if (lua_pcall(L, 1, 2, 0) != 0)
		return result(false, "village lookup failed");
	const int village = absolute_index(L, -2);
	if (!lua_istable(L, village))
		return result(false);
	lua_getfield(L, village, "residents");
	const int residents = absolute_index(L, -1);
	if (!lua_istable(L, residents))
		return result(false);
	lua_pushvalue(L, resident_id);
	lua_gettable(L, residents);
	const int resident = absolute_index(L, -1);
	if (!lua_istable(L, resident))
		return result(false);
	lua_getfield(L, resident, "transfer");
	const bool transferring = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	const bool carrying = lua_isstring(L, -1) && lua_tostring(L, -1)[0] != '\0';
	lua_pop(L, 1);
	if (transferring || carrying)
		return result(false);
	lua_pushvalue(L, expire);
	lua_pushvalue(L, village_id);
	if (lua_pcall(L, 1, 2, 0) != 0)
		return result(false, "lease lookup failed");
	const int active = absolute_index(L, -2);
	const int now = absolute_index(L, -1);
	if (!lua_istable(L, active) || !lua_isnumber(L, now))
		return result(false, "lease lookup failed");
	lua_pushvalue(L, job_id);
	lua_gettable(L, active);
	const int lease = absolute_index(L, -1);
	if (!lua_istable(L, lease))
		return result(false);
	lua_getfield(L, lease, "resident");
	const bool lease_owner_matches = lua_rawequal(L, -1, resident_id);
	lua_pop(L, 1);
	lua_getfield(L, lease, "token");
	lua_getfield(L, travel, "token");
	const bool lease_token_matches = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	if (!lease_owner_matches || !lease_token_matches)
		return result(false);
	lua_getfield(L, village, "jobs");
	const int jobs = absolute_index(L, -1);
	if (!lua_istable(L, jobs))
		return result(false, "native preemption job index unavailable");
	if (!call_native_core(L, "native_mob_job_index", {jobs, job_id}, 1))
		return result(false, "native preemption job index unavailable");
	const int job_index = absolute_index(L, -1);
	if (!lua_isnil(L, job_index) &&
			(!lua_isnumber(L, job_index) || lua_tonumber(L, job_index) < 1 ||
					lua_tonumber(L, job_index) > lua_objlen(L, jobs) ||
					std::floor(lua_tonumber(L, job_index)) != lua_tonumber(L, job_index)))
		return result(false, "native preemption job index failed");
	if (lua_isnil(L, job_index))
		return result(true);
	lua_rawgeti(L, jobs, static_cast<int>(lua_tointeger(L, job_index)));
	const int current_job = absolute_index(L, -1);
	if (!lua_istable(L, current_job))
		return result(true);
	for (const char *field : {"plant_phase", "harvest_phase"}) {
		lua_getfield(L, current_job, field);
		const bool phase_active =
				!lua_isnil(L, -1) && lua_toboolean(L, -1) &&
				(lua_type(L, -1) != LUA_TSTRING || lua_tostring(L, -1)[0] != '\0');
		lua_pop(L, 1);
		if (phase_active)
			return result(false);
	}
	lua_getfield(L, current_job, "target");
	const int current_target = absolute_index(L, -1);
	lua_getfield(L, traveling_job, "target");
	const int old_target = absolute_index(L, -1);
	const bool target_changed = !positions_equal(L, current_target, old_target);
	lua_pop(L, 2);
	lua_getfield(L, current_job, "work_pos");
	const int current_work = absolute_index(L, -1);
	lua_getfield(L, traveling_job, "work_pos");
	const int old_work = absolute_index(L, -1);
	const bool current_has_work = !lua_isnil(L, current_work);
	const bool old_has_work = !lua_isnil(L, old_work);
	const bool work_changed =
			current_has_work != old_has_work ||
			(current_has_work && !positions_equal(L, current_work, old_work));
	lua_pop(L, 2);
	if (target_changed || work_changed)
		return result(true, "stale_target");
	lua_getfield(L, api, "inherited_job_priorities");
	int inherited = 0;
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return result(false, "inherited priority lookup failed");
		inherited = absolute_index(L, -1);
		if (lua_isnil(L, inherited) ||
				(lua_isboolean(L, inherited) && !lua_toboolean(L, inherited))) {
			lua_pop(L, 1);
			lua_newtable(L);
			inherited = absolute_index(L, -1);
		} else if (!lua_istable(L, inherited)) {
			return result(false, "inherited priority lookup failed");
		}
	} else {
		lua_pop(L, 1);
		lua_newtable(L);
		inherited = absolute_index(L, -1);
	}
	double minimum_priority = 0.0;
	lua_pushvalue(L, job_id);
	lua_gettable(L, inherited);
	if (lua_isnumber(L, -1)) {
		minimum_priority = lua_tonumber(L, -1);
	} else {
		lua_pop(L, 1);
		lua_getfield(L, current_job, "priority");
		minimum_priority = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	}
	lua_pop(L, 1);
	minimum_priority += lua_tonumber(L, priority_delta);
	if (!std::isfinite(minimum_priority))
		return result(false, "invalid preemption priority");
	lua_getfield(L, travel, "object");
	const int object = absolute_index(L, -1);
	if (lua_isnil(L, object))
		return result(false);
	lua_getfield(L, object, "get_pos");
	if (!lua_isfunction(L, -1))
		return result(false);
	lua_pushvalue(L, object);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return result(false, "worker position lookup failed");
	const int origin = absolute_index(L, -1);
	if (!lua_istable(L, origin))
		return result(false);
	lua_pushcfunction(L, l_native_mob_villager_job_states);
	lua_pushvalue(L, jobs);
	lua_pushvalue(L, active);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, now);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, village);
	lua_pushvalue(L, object);
	lua_pushvalue(L, api);
	if (lua_pcall(L, 9, 9, 0) != 0)
		return result(false, "native job claim state failed");
	const int wielded_hoe_index = absolute_index(L, -3);
	const int native_error = absolute_index(L, -2);
	const int native_state = absolute_index(L, -1);
	if (!lua_isnil(L, native_error)) {
		const char *message = lua_tostring(L, native_error);
		const std::string copied = message ? message : "native job claim state failed";
		return result(false, copied.c_str());
	}
	lua_pushnumber(L, minimum_priority);
	const int minimum_priority_index = absolute_index(L, -1);
	if (!call_native_core(L, "native_mob_preempt_job_candidates",
				{jobs, native_state, eligible, cargo_available, job_id, resident_id,
						resident, inherited, minimum_priority_index, village,
						wielded_hoe_index},
				2))
		return result(false, "native preemption candidate selection failed");
	const int candidates = absolute_index(L, -2);
	const int candidate_error = absolute_index(L, -1);
	if (!lua_istable(L, candidates) || lua_objlen(L, candidates) > 512) {
		const char *message = lua_tostring(L, candidate_error);
		const std::string copied =
				message ? message : "native preemption candidate selection failed";
		return result(false, copied.c_str());
	}
	if (!call_native_core(L, "native_mob_preempt_candidates", {candidates, origin}, 2))
		return result(false, "native preemption ranking failed");
	const int candidate_order = absolute_index(L, -2);
	const int order_error = absolute_index(L, -1);
	if (!lua_istable(L, candidate_order) || lua_objlen(L, candidate_order) > 4) {
		const char *message = lua_tostring(L, order_error);
		const std::string copied = message ? message : "native preemption ranking failed";
		return result(false, copied.c_str());
	}
	const std::size_t order_count = lua_objlen(L, candidate_order);
	std::vector<bool> seen(lua_objlen(L, candidates) + 1, false);
	lua_createtable(L, static_cast<int>(order_count), 0);
	const int route_targets = absolute_index(L, -1);
	bool has_route_api = false;
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_ground_path_costs");
	has_route_api = lua_isfunction(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, -1, "native_mob_has_ground_path");
	has_route_api = has_route_api || lua_isfunction(L, -1);
	lua_pop(L, 2);
	for (std::size_t i = 1; i <= order_count; ++i) {
		lua_rawgeti(L, candidate_order, static_cast<int>(i));
		const lua_Number number = lua_tonumber(L, -1);
		const bool valid_index = lua_type(L, -1) == LUA_TNUMBER && number >= 1 &&
								 number <= static_cast<lua_Number>(seen.size() - 1) &&
								 std::floor(number) == number;
		if (!valid_index || seen[static_cast<std::size_t>(number)])
			return result(false, "malformed native preemption ranking");
		const int index = static_cast<int>(number);
		seen[static_cast<std::size_t>(index)] = true;
		if (!has_route_api) {
			lua_pop(L, 1);
			continue;
		}
		lua_rawgeti(L, candidates, index);
		const int entry = absolute_index(L, -1);
		if (!lua_istable(L, entry))
			return result(false, "malformed native preemption ranking");
		lua_getfield(L, entry, "job");
		lua_getfield(L, -1, "target");
		const int target = absolute_index(L, -1);
		if (!lua_istable(L, target))
			return result(false, "malformed native preemption target");
		lua_pushvalue(L, target);
		lua_rawseti(L, route_targets, static_cast<int>(i));
		lua_pushinteger(L, static_cast<lua_Integer>(i));
		lua_setfield(L, entry, "route_index");
		lua_pop(L, 4);
	}
	if (lua_objlen(L, route_targets) == 0) {
		lua_pushvalue(L, cancel_routes);
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 0, 0) != 0)
			return result(false, "route cancellation failed");
		return result(false);
	}
	lua_pushvalue(L, cached_routes);
	lua_pushvalue(L, origin);
	lua_pushvalue(L, route_targets);
	lua_pushvalue(L, object);
	if (lua_pcall(L, 3, 1, 0) != 0)
		return result(false, "route query failed");
	const int route_costs = absolute_index(L, -1);
	if (!lua_istable(L, route_costs))
		return result(false, "route_pending");
	for (std::size_t i = 1; i <= lua_objlen(L, route_targets); ++i) {
		lua_rawgeti(L, route_costs, static_cast<int>(i));
		const bool reachable =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1)) &&
				lua_tonumber(L, -1) >= 0.0 && lua_tonumber(L, -1) <= 4096.0 &&
				std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (reachable)
			return result(true);
	}
	return result(false);
}

int ModApiFmMob::l_native_mob_villager_claim_commit(lua_State *L)
{
	luaL_checkstack(L, 24, "native villager claim commit stack");
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_istable(L, 3) || !lua_istable(L, 4) || !lua_istable(L, 5) ||
			!lua_isfunction(L, 6))
		return luaL_error(L, "invalid villager claim commit arguments");
	const int resident_id = 2;
	const int job = 3;
	const int village = 4;
	const int resident = 5;
	const int save = 6;
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto save_village = [&]() {
		lua_pushvalue(L, save);
		lua_pushvalue(L, village);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return -1;
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return saved ? 1 : 0;
	};
	const std::string kind = field_text(L, job, "kind");
	const std::string adapter = field_text(L, job, "managed_adapter");
	if (kind == "gather" && adapter == "stuck_path_cut") {
		lua_getfield(L, job, "resident");
		const bool has_owner = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!has_owner) {
			lua_pushvalue(L, resident_id);
			lua_setfield(L, job, "resident");
			const int saved = save_village();
			if (saved < 0)
				return lua_error(L);
			if (!saved) {
				lua_pushnil(L);
				lua_setfield(L, job, "resident");
				return fail("could not assign stuck-path clearance");
			}
		}
	}
	if (kind == "gather" && field_text(L, job, "harvest_phase") == "harvested") {
		lua_getfield(L, job, "harvest_resident");
		const bool has_harvest_owner = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, job, "resident");
		const bool has_owner = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!has_harvest_owner && !has_owner) {
			lua_pushvalue(L, resident_id);
			lua_setfield(L, job, "resident");
			const int saved = save_village();
			if (saved < 0)
				return lua_error(L);
			if (!saved) {
				lua_pushnil(L);
				lua_setfield(L, job, "resident");
				return fail("could not assign harvested drop recovery");
			}
		}
	}
	lua_getfield(L, resident, "carried");
	const int carried = absolute_index(L, -1);
	const bool has_cargo =
			lua_isstring(L, carried) && lua_tostring(L, carried)[0] != '\0';
	if (has_cargo && kind == "deliver") {
		lua_getfield(L, village, "jobs");
		const int jobs = absolute_index(L, -1);
		if (lua_istable(L, jobs)) {
			for (std::size_t i = 1; i <= lua_objlen(L, jobs); ++i) {
				lua_rawgeti(L, jobs, static_cast<int>(i));
				if (!lua_istable(L, -1)) {
					lua_pop(L, 1);
					continue;
				}
				const int pending = absolute_index(L, -1);
				const std::string pending_kind = field_text(L, pending, "kind");
				if (pending_kind != "replant" && pending_kind != "plant_crop" &&
						pending_kind != "plant_wheat") {
					lua_pop(L, 1);
					continue;
				}
				lua_getfield(L, pending, "returning_seed");
				const bool returning_seed = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				lua_getfield(L, pending, "resident");
				const bool same_resident = lua_rawequal(L, -1, resident_id);
				lua_pop(L, 1);
				lua_getfield(L, pending, "return_item");
				const bool same_item = lua_rawequal(L, -1, carried);
				lua_pop(L, 1);
				if (!returning_seed || !same_resident || !same_item) {
					lua_pop(L, 1);
					continue;
				}
				lua_getfield(L, job, "actor");
				lua_getfield(L, pending, "actor");
				const bool actor_conflict = !lua_rawequal(L, -1, -2);
				lua_pop(L, 2);
				lua_getfield(L, pending, "return_delivery_id");
				lua_getfield(L, job, "id");
				const bool delivery_conflict =
						lua_toboolean(L, -2) && !lua_rawequal(L, -1, -2);
				lua_pop(L, 2);
				lua_getfield(L, job, "returning_seed_job");
				lua_getfield(L, pending, "id");
				const bool planting_conflict =
						lua_toboolean(L, -2) && !lua_rawequal(L, -1, -2);
				lua_pop(L, 2);
				if (actor_conflict || delivery_conflict || planting_conflict) {
					lua_pop(L, 1);
					return fail("return delivery ownership conflict");
				}
				lua_getfield(L, pending, "return_delivery_id");
				const int previous_delivery_id = absolute_index(L, -1);
				lua_getfield(L, job, "returning_seed_job");
				const int previous_planting_job = absolute_index(L, -1);
				lua_getfield(L, pending, "id");
				const int pending_id = absolute_index(L, -1);
				lua_getfield(L, job, "id");
				const int selected_job_id = absolute_index(L, -1);
				const bool needs_update =
						!lua_rawequal(L, previous_delivery_id, selected_job_id) ||
						!lua_rawequal(L, previous_planting_job, pending_id);
				if (needs_update) {
					lua_pushvalue(L, selected_job_id);
					lua_setfield(L, pending, "return_delivery_id");
					lua_pushvalue(L, pending_id);
					lua_setfield(L, job, "returning_seed_job");
					const int saved = save_village();
					if (saved < 0)
						return lua_error(L);
					if (!saved) {
						lua_pushvalue(L, previous_delivery_id);
						lua_setfield(L, pending, "return_delivery_id");
						lua_pushvalue(L, previous_planting_job);
						lua_setfield(L, job, "returning_seed_job");
						lua_pop(L, 1);
						return fail("could not migrate seed return delivery");
					}
				}
				break;
			}
		}
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_villager_prepare_claim(lua_State *L)
{
	luaL_checkstack(L, 24, "native villager claim preparation stack");
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_istable(L, 3) || !lua_istable(L, 4) || !lua_istable(L, 5) ||
			!lua_isfunction(L, 6))
		return luaL_error(L, "invalid villager claim preparation arguments");
	const int village_id = 1;
	const int resident_id = 2;
	const int village = 3;
	const int resident = 4;
	const int api = 5;
	const int load = 6;
	const int base = lua_gettop(L);
	auto fail = [L, base](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	lua_getfield(L, resident, "transfer");
	const bool transferring = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	const int carried = absolute_index(L, -1);
	const bool has_cargo =
			lua_isstring(L, carried) && lua_tostring(L, carried)[0] != '\0';
	if (!transferring && has_cargo) {
		lua_getfield(L, village, "jobs");
		const int jobs = absolute_index(L, -1);
		if (!lua_istable(L, jobs))
			return fail("native delivery handoff selection failed");
		if (!call_native_core(
					L, "native_mob_delivery_handoffs", {jobs, resident_id, carried}, 1))
			return fail("native delivery handoff selection failed");
		const int handoffs = absolute_index(L, -1);
		if (!lua_istable(L, handoffs))
			return fail("native delivery handoff selection failed");
		for (std::size_t i = 1; i <= lua_objlen(L, handoffs); ++i) {
			lua_rawgeti(L, handoffs, static_cast<int>(i));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int handoff = absolute_index(L, -1);
			lua_getfield(L, api, "queue_delivery");
			if (!lua_isfunction(L, -1))
				return luaL_error(L, "delivery queue callback is unavailable");
			lua_pushvalue(L, village_id);
			lua_pushvalue(L, resident_id);
			lua_getfield(L, handoff, "actor");
			lua_getfield(L, handoff, "source_job_id");
			if (lua_pcall(L, 4, 2, 0) != 0)
				return lua_error(L);
			const bool queued = lua_toboolean(L, -2) != 0;
			lua_pop(L, 2);
			lua_pop(L, 1);
			if (!queued)
				continue;
			lua_pushvalue(L, load);
			lua_pushvalue(L, village_id);
			if (lua_pcall(L, 1, 2, 0) != 0)
				return lua_error(L);
			const int reloaded_village = absolute_index(L, -2);
			if (!lua_istable(L, reloaded_village))
				return fail("village disappeared after delivery recovery");
			lua_getfield(L, reloaded_village, "residents");
			if (!lua_istable(L, -1))
				return fail("village disappeared after delivery recovery");
			lua_pushvalue(L, resident_id);
			lua_gettable(L, -2);
			lua_remove(L, -2);
			if (!lua_istable(L, -1))
				return fail("village disappeared after delivery recovery");
			lua_replace(L, resident);
			lua_pushvalue(L, reloaded_village);
			lua_replace(L, village);
			lua_settop(L, base);
			break;
		}
	}
	lua_getfield(L, village, "jobs");
	const int jobs = absolute_index(L, -1);
	if (!lua_istable(L, jobs))
		return fail("planting requires reconciliation");
	for (std::size_t i = 1; i <= lua_objlen(L, jobs); ++i) {
		lua_rawgeti(L, jobs, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = absolute_index(L, -1);
		const std::string kind = field_text(L, job, "kind");
		if ((kind != "plant_wheat" && kind != "plant_crop") ||
				field_text(L, job, "plant_phase") != "prepared") {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, job, "resident");
		const bool assigned_here = lua_rawequal(L, -1, resident_id);
		lua_pop(L, 1);
		if (!assigned_here) {
			lua_pop(L, 1);
			continue;
		}
		int site = 0;
		if (kind == "plant_wheat") {
			lua_getfield(L, resident, "carried");
			const int resident_carried = absolute_index(L, -1);
			lua_getfield(L, job, "seed_before");
			const bool has_seed = lua_rawequal(L, -1, resident_carried);
			lua_pop(L, 1);
			lua_getfield(L, resident, "transfer");
			const bool has_transfer = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, api, "inspect_default_wheat_plant_site");
			if (has_seed && !has_transfer && lua_isfunction(L, -1)) {
				lua_getfield(L, job, "area_id");
				lua_getfield(L, job, "work_pos");
				lua_getfield(L, job, "target");
				lua_pushvalue(L, village_id);
				lua_insert(L, -4);
				if (lua_pcall(L, 4, 1, 0) != 0)
					return lua_error(L);
				lua_replace(L, resident_carried);
				site = resident_carried;
			} else {
				lua_pop(L, 1);
				lua_pop(L, 1);
			}
		}
		bool valid_site = lua_istable(L, site);
		if (valid_site) {
			lua_getfield(L, site, "actor");
			lua_getfield(L, job, "actor");
			valid_site = lua_rawequal(L, -1, -2);
			lua_pop(L, 2);
			lua_getfield(L, job, "expected");
			const int expected = absolute_index(L, -1);
			if (!lua_istable(L, expected)) {
				valid_site = false;
			} else {
				lua_getfield(L, site, "soil_param2");
				lua_getfield(L, expected, "param2");
				valid_site = valid_site && lua_rawequal(L, -1, -2);
				lua_pop(L, 2);
			}
			lua_pop(L, 1);
		}
		if (!valid_site)
			return fail("planting requires reconciliation");
		if (site != 0)
			lua_pop(L, 1);
		lua_pop(L, 1);
	}
	lua_settop(L, base);
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	return 2;
}
