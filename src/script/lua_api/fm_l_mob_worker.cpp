// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_worker_common.h"

int ModApiFmMob::l_native_mob_worker_eligibility_gate(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker retry gate stack");
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && !lua_istable(L, 2)) ||
			(!lua_isnil(L, 3) && !lua_istable(L, 3)) || !lua_istable(L, 4) ||
			!lua_isuserdata(L, 5) || !lua_isnumber(L, 6) || !lua_istable(L, 7) ||
			!lua_istable(L, 8) || !lua_istable(L, 9) || !lua_istable(L, 10)) {
		lua_pushboolean(L, false);
		lua_pushstring(L, "invalid worker eligibility state");
		return 2;
	}
	const int job = 1;
	const int worker = 2;
	const int api = 3;
	const int retry_state = 4;
	const int retry_context = 5;
	const int now = 6;
	const int cargo_cache = 7;
	const int handlers = 8;
	const int build_cache = 9;
	const int gather_cache = 10;
	lua_getfield(L, worker, "village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, worker, "resident");
	const int resident = absolute_index(L, -1);
	lua_getfield(L, job, "id");
	const int job_id = absolute_index(L, -1);
	lua_getfield(L, job, "kind");
	const int kind = absolute_index(L, -1);

	// Route retries use a resident-scoped key that stays stable as a failed
	// approach target is refreshed.
	lua_newtable(L);
	const int route_job = absolute_index(L, -1);
	lua_pushvalue(L, job_id);
	lua_setfield(L, route_job, "id");
	lua_pushvalue(L, kind);
	lua_setfield(L, route_job, "kind");
	if (!push_retry_key(L, village, route_job, resident, true))
		return lua_error(L);
	const int route_key = absolute_index(L, -1);
	if (!push_retry_deadline(L, retry_context, route_key, now))
		return lua_error(L);
	const bool route_blocked =
			lua_isnumber(L, -1) && lua_tonumber(L, -1) > lua_tonumber(L, now);
	lua_pop(L, 3); // deadline, route key, route job
	if (route_blocked) {
		lua_pushboolean(L, false);
		lua_pushstring(L, "route retry delay");
		return 2;
	}

	lua_getfield(L, job, "kind");
	const bool is_process = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "process";
	lua_pop(L, 1);
	if (is_process) {
		lua_getfield(L, api, "processing_conflicts_with_build");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, job);
			lua_pushvalue(L, village);
			if (lua_pcall(L, 2, 1, 0) != 0)
				return lua_error(L);
			const bool conflicts = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (conflicts) {
				lua_pushboolean(L, false);
				lua_pushstring(L, "active build reserves recipe inputs");
				return 2;
			}
		} else {
			lua_pop(L, 1);
		}
	}

	const int cargo_result = quarry_cargo_return_needed(L, worker, api, cargo_cache);
	if (cargo_result < 0)
		return lua_error(L);
	const bool cargo_needed = cargo_result != 0;
	if (cargo_needed) {
		lua_getfield(L, job, "kind");
		const bool is_deliver = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "deliver";
		const bool is_gather = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "gather";
		lua_pop(L, 1);
		lua_getfield(L, job, "managed_adapter");
		const bool quarry_escape =
				is_gather && lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == "quarry_escape";
		lua_pop(L, 1);
		lua_getfield(L, job, "resident");
		const bool assigned_here = lua_rawequal(L, -1, resident) != 0;
		lua_pop(L, 1);
		bool current_job = false;
		lua_getfield(L, worker, "travel");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "job");
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "id");
				current_job = lua_rawequal(L, -1, job_id) != 0;
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (!is_deliver && !(quarry_escape && assigned_here) && !current_job) {
			lua_pushboolean(L, false);
			lua_pushstring(L, "quarry cargo return has priority");
			return 2;
		}
	}

	bool retry_blocked = false;
	if (!lua_isnil(L, job_id)) {
		lua_pushvalue(L, job_id);
		lua_gettable(L, retry_state);
		if (lua_type(L, -1) == LUA_TBOOLEAN) {
			retry_blocked = lua_toboolean(L, -1) != 0;
		} else {
			lua_pop(L, 1);
			if (!push_retry_key(L, village, job, resident, false))
				return lua_error(L);
			const int shared_key = absolute_index(L, -1);
			if (!push_retry_deadline(L, retry_context, shared_key, now))
				return lua_error(L);
			retry_blocked =
					lua_isnumber(L, -1) && lua_tonumber(L, -1) > lua_tonumber(L, now);
			lua_pop(L, 2);
			if (!retry_blocked) {
				if (!push_retry_key(L, village, job, resident, true))
					return lua_error(L);
				const int resident_key = absolute_index(L, -1);
				if (!push_retry_deadline(L, retry_context, resident_key, now))
					return lua_error(L);
				retry_blocked =
						lua_isnumber(L, -1) && lua_tonumber(L, -1) > lua_tonumber(L, now);
				lua_pop(L, 2);
			}
		}
		lua_pop(L, 1);
	}
	// The prerequisite binding owns retry rejection alongside handler,
	// material, tool, and replant checks.
	lua_pushcfunction(L, ModApiFmMob::l_native_village_worker_job_prerequisites);
	lua_pushvalue(L, job);
	lua_getfield(L, worker, "object");
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, handlers);
	lua_pushvalue(L, api);
	lua_pushvalue(L, build_cache);
	lua_pushvalue(L, gather_cache);
	lua_pushboolean(L, retry_blocked);
	if (lua_pcall(L, 9, 2, 0) != 0)
		return lua_error(L);
	return 2;
}

int ModApiFmMob::l_native_mob_worker_quarry_cargo_return_needed(lua_State *L)
{
	luaL_checkstack(L, 12, "native worker quarry cargo check stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int result = quarry_cargo_return_needed(L, 1, 2, 3);
	if (result < 0)
		return lua_error(L);
	lua_pushboolean(L, result != 0);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_carried_cargo(lua_State *L)
{
	luaL_checkstack(L, 32, "native worker carried cargo stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isnumber(L, 4) || !lua_isboolean(L, 5) || !lua_istable(L, 6)) {
		lua_pushnil(L);
		return 1;
	}
	const int worker = 1;
	const int village = 2;
	const int resident = 3;
	const int now = 4;
	const bool usable_job = lua_toboolean(L, 5) != 0;
	const int api = 6;
	if (usable_job) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, village, "stockpile");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int stockpile = absolute_index(L, -1);
	if (!call_api(L, api, "is_safe_node_position", {stockpile}, 1))
		return luaL_error(L, "worker stockpile safety callback failed");
	const bool safe_stockpile = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!safe_stockpile) {
		lua_pushnil(L);
		return 1;
	}
	if (!call_core(L, "get_node_or_nil", {stockpile}, 1))
		return lua_error(L);
	const int stock_node = absolute_index(L, -1);
	if (!lua_istable(L, stock_node)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, stock_node, "name");
	const bool is_stockpile =
			lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -1)) == "freeminer_villagers:stockpile";
	lua_pop(L, 2);
	if (!is_stockpile) {
		lua_pushnil(L);
		return 1;
	}

	lua_getfield(L, worker, "village");
	const int village_id = absolute_index(L, -1);
	lua_getfield(L, worker, "resident");
	const int resident_id = absolute_index(L, -1);
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int setup_actor = absolute_index(L, -1);
	if (!call_api(L, api, "queue_delivery", {village_id, resident_id, setup_actor}, 2))
		return luaL_error(L, "worker delivery queue callback failed");
	const int delivery = absolute_index(L, -2);
	const int delivery_error = absolute_index(L, -1);
	if (lua_toboolean(L, delivery)) {
		lua_pushnil(L);
		lua_setfield(L, worker, "cargo_delivery_retry_at");
		lua_pushnil(L);
		return 1;
	}
	const bool already_queued = lua_type(L, delivery_error) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, delivery_error)) ==
										"delivery already queued";
	if (already_queued) {
		lua_pushnumber(L, lua_tonumber(L, now) + 5.0);
		lua_setfield(L, worker, "cargo_delivery_retry_at");
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, resident, "carried");
	const int carried = absolute_index(L, -1);
	bool stowed = false;
	lua_getfield(L, api, "stow_idle_resident_carry");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, resident_id);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		stowed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}

	const int repair_event = lua_gettop(L) + 1;
	lua_pushnil(L);
	const int repair_value = lua_gettop(L);
	lua_getfield(L, worker, "object");
	const bool has_object = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	const double repair_retry_at = [&]() {
		lua_getfield(L, worker, "stockpile_repair_retry_at");
		const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		return value;
	}();
	if (has_object && lua_tonumber(L, now) >= repair_retry_at) {
		lua_getfield(L, api, "plan_stockpile_access_repair");
		if (lua_isfunction(L, -1)) {
			lua_pushnumber(L, lua_tonumber(L, now) + 30.0);
			lua_setfield(L, worker, "stockpile_repair_retry_at");
			lua_pushvalue(L, village_id);
			lua_pushvalue(L, resident_id);
			lua_getfield(L, worker, "object");
			if (lua_pcall(L, 3, 2, 0) != 0) {
				lua_pushliteral(L, "failed");
				lua_replace(L, repair_event);
				lua_replace(L, repair_value);
			} else {
				const int repair = absolute_index(L, -2);
				const int repair_error = absolute_index(L, -1);
				if (lua_toboolean(L, repair)) {
					lua_pushliteral(L, "planned");
					lua_replace(L, repair_event);
					lua_pushvalue(L, repair);
					lua_replace(L, repair_value);
				} else {
					const bool already_accessible =
							lua_type(L, repair_error) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, repair_error)) ==
									"stockpile already accessible";
					if (!already_accessible) {
						lua_pushliteral(L, "unavailable");
						lua_replace(L, repair_event);
						lua_pushvalue(L, repair_error);
						lua_replace(L, repair_value);
					}
				}
				lua_pop(L, 2);
			}
		} else {
			lua_pop(L, 1);
		}
	}

	const int cargo_event = lua_gettop(L) + 1;
	lua_pushnil(L);
	if (stowed) {
		lua_pushvalue(L, setup_actor);
		const int delivery_actor = absolute_index(L, -1);
		lua_getfield(L, village, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absolute_index(L, -1);
			const std::size_t count = lua_objlen(L, jobs);
			for (std::size_t i = 1; i <= count; ++i) {
				lua_rawgeti(L, jobs, static_cast<int>(i));
				if (lua_istable(L, -1)) {
					const int queued = absolute_index(L, -1);
					lua_getfield(L, queued, "kind");
					const bool delivery_job =
							lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "deliver";
					lua_pop(L, 1);
					lua_getfield(L, queued, "resident");
					const bool same_resident = lua_rawequal(L, -1, resident_id) != 0;
					lua_pop(L, 1);
					if (delivery_job && same_resident) {
						lua_getfield(L, queued, "actor");
						if (lua_toboolean(L, -1)) {
							lua_replace(L, delivery_actor);
							lua_pop(L, 1);
							break;
						}
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		lua_getfield(L, api, "queue_delivery");
		if (!lua_isfunction(L, -1))
			return luaL_error(L, "worker delivery upgrade callback is unavailable");
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, resident_id);
		lua_pushvalue(L, delivery_actor);
		lua_pushnil(L);
		lua_pushboolean(L, true);
		if (lua_pcall(L, 5, 2, 0) != 0)
			return lua_error(L);
		const bool upgraded = lua_toboolean(L, -2) != 0;
		const int upgrade_error = absolute_index(L, -1);
		if (upgraded) {
			lua_pop(L, 2);
			lua_pushnil(L);
			lua_setfield(L, worker, "cargo_delivery_retry_at");
			lua_pushliteral(L, "cargo_stowed_for_work");
			lua_replace(L, cargo_event);
		} else {
			lua_pushnumber(L, lua_tonumber(L, now) + 5.0);
			lua_setfield(L, worker, "cargo_delivery_retry_at");
			lua_pushliteral(L, "cargo_inventory_delivery_upgrade_failed");
			lua_replace(L, cargo_event);
			lua_pushvalue(L, upgrade_error);
			lua_replace(L, delivery_error);
			lua_pop(L, 2);
		}
	} else {
		lua_pushnumber(L, lua_tonumber(L, now) + 5.0);
		lua_setfield(L, worker, "cargo_delivery_retry_at");
		lua_getfield(L, worker, "cargo_delivery_log_at");
		const double log_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (lua_tonumber(L, now) >= log_at) {
			lua_pushnumber(L, lua_tonumber(L, now) + 60.0);
			lua_setfield(L, worker, "cargo_delivery_log_at");
			lua_pushliteral(L, "cargo_delivery_blocked");
			lua_replace(L, cargo_event);
		}
	}

	lua_pushvalue(L, repair_event);
	lua_pushvalue(L, repair_value);
	lua_pushvalue(L, cargo_event);
	lua_pushvalue(L, carried);
	lua_pushvalue(L, delivery_error);
	return 5;
}

int ModApiFmMob::l_native_mob_worker_inventory_delivery(lua_State *L)
{
	luaL_checkstack(L, 16, "native worker inventory delivery stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 4) || !lua_isnumber(L, 5) ||
			!lua_isnumber(L, 6) || !lua_isboolean(L, 7) || !lua_isboolean(L, 8)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int worker = 1;
	const int village = 2;
	const int resident = 3;
	const int api = 4;
	const double now = lua_tonumber(L, 5);
	const double cargo_count = lua_tonumber(L, 6);
	const bool material_needed = lua_toboolean(L, 7) != 0;
	const bool force_queue = lua_toboolean(L, 8) != 0;
	if (cargo_count == 0.0) {
		lua_pushnil(L);
		lua_setfield(L, worker, "inventory_delivery_due_at");
		lua_pushboolean(L, false);
		return 1;
	}
	if (!lua_istable(L, village) || !lua_istable(L, resident)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!force_queue) {
		lua_getfield(L, worker, "inventory_delivery_due_at");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushnumber(L, now + 30.0);
			lua_pushvalue(L, -1);
			lua_setfield(L, worker, "inventory_delivery_due_at");
		}
		const double due_at = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, api, "resident_inventory_size");
		const double capacity = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (material_needed || !(cargo_count >= capacity || now >= due_at)) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	if (cargo_count <= 0.0) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, resident, "transfer");
	const bool has_transfer = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	const bool carry_empty = lua_isnil(L, -1) ||
							 (lua_type(L, -1) == LUA_TBOOLEAN && !lua_toboolean(L, -1)) ||
							 (lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
	lua_pop(L, 1);
	lua_getfield(L, worker, "inventory_delivery_retry_at");
	const double retry_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (has_transfer || !carry_empty || now < retry_at) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, village, "stockpile");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int stockpile = absolute_index(L, -1);
	if (!call_api(L, api, "is_safe_node_position", {stockpile}, 1))
		return luaL_error(L, "worker stockpile safety callback failed");
	const bool safe_stockpile = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!safe_stockpile) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!call_core(L, "get_node_or_nil", {stockpile}, 1))
		return lua_error(L);
	const int stock_node = absolute_index(L, -1);
	if (!lua_istable(L, stock_node)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, stock_node, "name");
	const bool is_stockpile =
			lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -1)) == "freeminer_villagers:stockpile";
	lua_pop(L, 2);
	if (!is_stockpile) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushnumber(L, now + 5.0);
	lua_setfield(L, worker, "inventory_delivery_retry_at");
	lua_getfield(L, worker, "village");
	const int village_id = absolute_index(L, -1);
	lua_getfield(L, worker, "resident");
	const int resident_id = absolute_index(L, -1);
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absolute_index(L, -1);
	lua_getfield(L, api, "queue_delivery");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "worker inventory delivery callback is unavailable");
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, actor);
	lua_pushnil(L);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 5, 0, 0) != 0)
		return lua_error(L);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_village_brain(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker village brain stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_istable(L, 6) ||
			!lua_isnumber(L, 7) || !lua_istable(L, 8)) {
		lua_pushinteger(L, 0);
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 6;
	}
	const int worker = 1;
	const int village = 2;
	const int resident = 3;
	const int api = 4;
	const int brains = 5;
	const int job_models = 6;
	const bool cargo_present = lua_tonumber(L, 7) > 0.0;
	const int cargo_cache = 8;
	lua_getfield(L, resident, "role");
	const int role = absolute_index(L, -1);
	lua_pushvalue(L, role);
	lua_gettable(L, brains);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, brains, "villager");
	}
	const int brain = absolute_index(L, -1);
	if (!lua_toboolean(L, brain)) {
		lua_pushinteger(L, 0);
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 6;
	}
	lua_getfield(L, resident, "transfer");
	lua_pushboolean(L, !lua_isnil(L, -1));
	lua_remove(L, -2);
	const int transfer_present = absolute_index(L, -1);
	lua_getfield(L, resident, "carried");
	const bool carried_present =
			lua_toboolean(L, -1) != 0 &&
			!(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
	lua_pop(L, 1);
	lua_pushboolean(L, carried_present);
	const int carried = absolute_index(L, -1);
	lua_pushboolean(L, cargo_present);
	const int cargo = absolute_index(L, -1);
	const int quarry_result = quarry_cargo_return_needed(L, worker, api, cargo_cache);
	if (quarry_result < 0)
		return lua_error(L);
	lua_pushboolean(L, quarry_result != 0);
	const int quarry = absolute_index(L, -1);
	if (!call_core(L, "native_village_brain_mandatory",
				{transfer_present, carried, cargo, quarry}, 1))
		return lua_error(L);
	const int mandatory = absolute_index(L, -1);
	lua_getfield(L, village, "jobs");
	const lua_Integer job_count =
			lua_istable(L, -1) ? static_cast<lua_Integer>(lua_objlen(L, -1)) : 0;
	lua_pop(L, 1);
	lua_pushinteger(L, job_count);
	const int jobs = absolute_index(L, -1);
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	lua_pushboolean(L, false);
	const int social_available = absolute_index(L, -1);
	lua_pushboolean(L, true);
	const int include_tree_flags = absolute_index(L, -1);
	if (!call_core(L, "native_village_brain_decide",
				{brain, jobs, object, mandatory, social_available, include_tree_flags},
				6)) {
		lua_pop(L, 1);
		lua_pushvalue(L, mandatory);
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 6;
	}
	const int activity = absolute_index(L, -6);
	const int proposal = absolute_index(L, -5);
	const int continue_selection = absolute_index(L, -3);
	bool use_job_brain = lua_tonumber(L, mandatory) == 0.0;
	lua_pushvalue(L, role);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "villager");
	}
	lua_gettable(L, job_models);
	use_job_brain = use_job_brain && lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (use_job_brain)
		use_job_brain = push_core_function(L, "native_village_brain_job_category");
	if (use_job_brain)
		lua_pop(L, 1);
	lua_pushvalue(L, mandatory);
	if (use_job_brain)
		lua_pushvalue(L, brain);
	else
		lua_pushnil(L);
	lua_pushboolean(L, true);
	lua_pushvalue(L, activity);
	lua_pushvalue(L, proposal);
	lua_pushvalue(L, continue_selection);
	return 6;
}

int ModApiFmMob::l_native_mob_worker_quarry_escape_clearance(lua_State *L)
{
	luaL_checkstack(L, 12, "native quarry escape clearance stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int worker = 1;
	const int api = 2;
	const double now = lua_tonumber(L, 3);
	lua_getfield(L, worker, "quarry_route_blocked_at");
	const bool is_stale = lua_isnumber(L, -1) && now - lua_tonumber(L, -1) >= 20.0;
	lua_pop(L, 1);
	if (!is_stale) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, api, "plan_quarry_escape_clearance");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, worker, "village");
	lua_getfield(L, worker, "resident");
	lua_getfield(L, worker, "object");
	if (lua_pcall(L, 3, 0, 0) != 0)
		return lua_error(L);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_start_failure(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker start failure stack");
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && !lua_istable(L, 2)) ||
			(!lua_isnil(L, 3) && !lua_istable(L, 3)) || !lua_isnumber(L, 4) ||
			(lua_toboolean(L, 6) && !lua_istable(L, 6)) || !lua_isnumber(L, 7) ||
			!lua_istable(L, 8) || !lua_isfunction(L, 9) || !lua_isfunction(L, 10)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		return 3;
	}
	const int worker = 1;
	const int resident = 3;
	const int now = 4;
	const int failure = 5;
	const int rejected = 6;
	const double cargo_count = lua_tonumber(L, 7);
	const int api = 8;
	const int postpone = 9;
	const int record_failure = 10;
	if (lua_type(L, failure) == LUA_TSTRING && cargo_count == 0.0 &&
			lua_istable(L, resident)) {
		size_t length = 0;
		const char *text = lua_tolstring(L, failure, &length);
		const std::string_view message(text, length);
		if (message.size() >= 16 && message.substr(0, 16) == "no available job") {
			lua_getfield(L, resident, "carried");
			const bool carry_empty =
					lua_isnil(L, -1) ||
					(lua_type(L, -1) == LUA_TBOOLEAN && !lua_toboolean(L, -1)) ||
					(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
			lua_pop(L, 1);
			lua_getfield(L, api, "plan_idle_gather");
			if (carry_empty && lua_isfunction(L, -1)) {
				lua_getfield(L, worker, "village");
				lua_getfield(L, worker, "resident");
				lua_getfield(L, worker, "object");
				if (lua_pcall(L, 3, 0, 0) != 0)
					return lua_error(L);
			} else {
				lua_pop(L, 1);
			}
		}
	}
	lua_getfield(L, worker, "decision_log_at");
	const double decision_log_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	const bool log_wait = lua_tonumber(L, now) >= decision_log_at;
	if (log_wait) {
		lua_pushnumber(L, lua_tonumber(L, now) + 60.0);
		lua_setfield(L, worker, "decision_log_at");
	}
	bool log_rejection = false;
	if (lua_istable(L, rejected)) {
		lua_getfield(L, worker, "start_rejection_log_at");
		const double rejection_log_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		log_rejection = lua_tonumber(L, now) >= rejection_log_at;
		if (log_rejection) {
			lua_pushnumber(L, lua_tonumber(L, now) + 60.0);
			lua_setfield(L, worker, "start_rejection_log_at");
		}
		lua_pushnil(L);
		const int movement = absolute_index(L, -1);
		if (log_rejection && push_core_function(L, "get_native_mob_task_status")) {
			lua_getfield(L, worker, "object");
			if (lua_pcall(L, 1, 1, 0) != 0)
				return lua_error(L);
			lua_replace(L, movement);
		}
		lua_newtable(L);
		const int failed = absolute_index(L, -1);
		lua_getfield(L, worker, "village");
		lua_setfield(L, failed, "village");
		lua_getfield(L, worker, "resident");
		lua_setfield(L, failed, "resident");
		lua_pushvalue(L, rejected);
		lua_setfield(L, failed, "job");
		lua_pushvalue(L, postpone);
		lua_pushvalue(L, failed);
		lua_pushboolean(L, true);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		const bool record = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (record) {
			lua_pushvalue(L, record_failure);
			lua_pushvalue(L, failed);
			if (lua_pcall(L, 1, 0, 0) != 0)
				return lua_error(L);
		}
		lua_pushboolean(L, log_wait);
		lua_pushboolean(L, log_rejection);
		lua_pushvalue(L, movement);
		return 3;
	}
	lua_pushboolean(L, log_wait);
	lua_pushboolean(L, false);
	lua_pushnil(L);
	return 3;
}

int ModApiFmMob::l_native_mob_worker_recovery_step(lua_State *L)
{
	luaL_checkstack(L, 32, "native worker recovery step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isfunction(L, 4) || !lua_isfunction(L, 5) || !lua_isuserdata(L, 6) ||
			!lua_isfunction(L, 7)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int worker = 1;
	const int api = 2;
	const int now = 3;
	const int postpone = 4;
	const int record_failure = 5;
	const int retry_context = 6;
	const int queue_path_repair = 7;
	lua_getfield(L, worker, "village");
	const int village_id = absolute_index(L, -1);
	lua_getfield(L, worker, "resident");
	const int resident_id = absolute_index(L, -1);
	lua_getfield(L, api, "get");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "worker village get callback is unavailable");
	lua_pushvalue(L, village_id);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	const int saved_village = absolute_index(L, -1);
	if (lua_istable(L, saved_village)) {
		lua_getfield(L, saved_village, "residents");
		if (lua_istable(L, -1)) {
			const int residents = absolute_index(L, -1);
			lua_pushvalue(L, resident_id);
			lua_gettable(L, residents);
			const int saved_resident = absolute_index(L, -1);
			if (lua_istable(L, saved_resident)) {
				lua_getfield(L, saved_resident, "transfer");
				const bool has_transfer = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (has_transfer) {
					lua_getfield(L, api, "resolve_transfer");
					if (lua_isfunction(L, -1)) {
						lua_pushvalue(L, village_id);
						lua_pushvalue(L, resident_id);
						lua_getfield(L, saved_village, "setup_actor");
						if (!lua_toboolean(L, -1)) {
							lua_pop(L, 1);
							lua_pushliteral(L, "");
						}
						if (lua_pcall(L, 3, 0, 0) != 0)
							return lua_error(L);
					} else {
						lua_pop(L, 1);
					}
				}
			}
		}
	}
	lua_getfield(L, api, "recover_embedded_resident");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, worker, "recovery_check_after");
	const double check_after = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (lua_tonumber(L, now) < check_after) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushnumber(L, lua_tonumber(L, now) + 5.0);
	lua_setfield(L, worker, "recovery_check_after");
	lua_pushvalue(L, worker);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	const bool recovered = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!recovered) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, worker, "travel");
	const bool has_travel = lua_istable(L, -1);
	const int travel = absolute_index(L, -1);
	lua_getfield(L, worker, "last_recovery_reason");
	const int recovery_reason = absolute_index(L, -1);
	lua_pushnil(L);
	lua_setfield(L, worker, "last_recovery_reason");
	lua_pushvalue(L, queue_path_repair);
	lua_pushvalue(L, worker);
	lua_pushvalue(L, recovery_reason);
	if (lua_pcall(L, 2, 0, 0) != 0)
		return lua_error(L);
	if (!has_travel) {
		lua_pushboolean(L, true);
		return 1;
	}
	int outcome = 0;
	int retry_delay = 0;
	if (lua_toboolean(L, recovery_reason)) {
		if (!call_core(L, "native_mob_worker_recovery_reason",
					{worker, travel, recovery_reason, now, api, postpone, record_failure,
							retry_context},
					2))
			return lua_error(L);
		outcome = absolute_index(L, -2);
		retry_delay = absolute_index(L, -1);
		const bool released = lua_type(L, outcome) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, outcome)) == "released";
		if (released) {
			lua_pushboolean(L, true);
			lua_pushvalue(L, travel);
			lua_pushvalue(L, recovery_reason);
			lua_pushvalue(L, outcome);
			lua_pushvalue(L, retry_delay);
			lua_pushboolean(L, false);
			lua_pushinteger(L, 0);
			return 7;
		}
	}
	if (!call_core(L, "native_mob_worker_recovery_retry",
				{worker, travel, api, postpone, record_failure}, 2))
		return lua_error(L);
	const int reached_limit = absolute_index(L, -2);
	const int attempts = absolute_index(L, -1);
	lua_pushboolean(L, true);
	lua_pushvalue(L, travel);
	lua_pushvalue(L, recovery_reason);
	if (outcome)
		lua_pushvalue(L, outcome);
	else
		lua_pushnil(L);
	if (retry_delay)
		lua_pushvalue(L, retry_delay);
	else
		lua_pushnil(L);
	lua_pushvalue(L, reached_limit);
	lua_pushvalue(L, attempts);
	return 7;
}

int ModApiFmMob::l_native_mob_worker_job_state_cached(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker job state cache stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING || !lua_isnumber(L, 5) ||
			!lua_isboolean(L, 6) || !lua_isuserdata(L, 7) ||
			lua_type(L, 8) != LUA_TSTRING) {
		return luaL_error(L, "invalid native worker job state cache arguments");
	}
	const int cache = 1;
	const int jobs = 2;
	const int resident = 3;
	const int resident_id = 4;
	const int now = 5;
	const bool include_cargo = lua_toboolean(L, 6) != 0;
	const int retry_context = 7;
	const int village_id = 8;
	lua_getfield(L, cache, "jobs");
	const bool same_jobs = lua_rawequal(L, -1, jobs) != 0;
	lua_pop(L, 1);
	lua_getfield(L, cache, "resident");
	const bool same_resident = lua_rawequal(L, -1, resident) != 0;
	lua_pop(L, 1);
	lua_getfield(L, cache, "result");
	const bool has_result = lua_istable(L, -1);
	const int cached_result = absolute_index(L, -1);
	lua_getfield(L, cache, "has_cargo");
	const bool cached_cargo = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (same_jobs && same_resident && has_result && (!include_cargo || cached_cargo)) {
		lua_pushvalue(L, cached_result);
		return 1;
	}
	lua_pop(L, 1);
	lua_pushnil(L);
	int world_now = absolute_index(L, -1);
	if (push_core_function(L, "get_gametime")) {
		if (lua_pcall(L, 0, 1, 0) != 0) {
			lua_pop(L, 1);
		} else if (lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
				   lua_tonumber(L, -1) >= 0.0) {
			world_now = absolute_index(L, -1);
		} else {
			lua_pop(L, 1);
		}
	}
	if (!call_core(L, "native_mob_worker_job_state",
				{jobs, resident, resident_id, now, world_now, 6, retry_context,
						village_id},
				1))
		return lua_error(L);
	const int result = absolute_index(L, -1);
	if (!lua_istable(L, result))
		return luaL_error(L, "native worker job state returned no result table");
	lua_pushvalue(L, jobs);
	lua_setfield(L, cache, "jobs");
	lua_pushvalue(L, resident);
	lua_setfield(L, cache, "resident");
	lua_pushvalue(L, result);
	lua_setfield(L, cache, "result");
	lua_getfield(L, result, "cargo");
	lua_pushboolean(L, lua_istable(L, -1));
	lua_setfield(L, cache, "has_cargo");
	lua_pop(L, 1);
	lua_pushvalue(L, result);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_preemption_check(lua_State *L)
{
	luaL_checkstack(L, 14, "native worker preemption check stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isfunction(L, 3) ||
			!lua_isnumber(L, 4)) {
		lua_pushboolean(L, false);
		lua_pushnil(L);
		return 2;
	}
	const int worker = 1;
	const int api = 2;
	const int eligible = 3;
	const int now = 4;
	lua_getfield(L, worker, "travel");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		return 2;
	}
	const int travel = absolute_index(L, -1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_native_mob_task_status");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native worker task status callback is unavailable");
	lua_getfield(L, worker, "object");
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	const bool moving = lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "moving";
	lua_pop(L, 1);
	if (!moving) {
		lua_pushboolean(L, false);
		lua_pushnil(L);
		return 2;
	}
	lua_getfield(L, worker, "preempt_check_after");
	const double check_after = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (lua_tonumber(L, now) < check_after) {
		lua_pushboolean(L, false);
		lua_pushnil(L);
		return 2;
	}
	lua_pushnumber(L, lua_tonumber(L, now) + 2.0);
	lua_setfield(L, worker, "preempt_check_after");
	lua_getfield(L, api, "should_preempt");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "worker should_preempt callback is unavailable");
	lua_pushvalue(L, travel);
	lua_pushvalue(L, eligible);
	if (lua_pcall(L, 2, 2, 0) != 0)
		return lua_error(L);
	return 2;
}

int ModApiFmMob::l_native_mob_worker_travel_poll(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker travel poll stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_istable(L, 4) || !lua_isfunction(L, 5) || !lua_isfunction(L, 6) ||
			!lua_isuserdata(L, 7))
		return luaL_error(L, "invalid native worker travel poll arguments");
	const int worker = 1;
	const int travel = 2;
	const int now = 3;
	const int api = 4;
	const int postpone = 5;
	const int record_failure = 6;
	const int retry_context = 7;
	lua_getfield(L, api, "refresh_build_standing");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, travel);
		lua_getfield(L, worker, "object");
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	if (!call_api(L, api, "poll_travel",
				{travel,
						[&]() {
							lua_pushinteger(L, 30);
							return absolute_index(L, -1);
						}()},
				1))
		return luaL_error(L, "worker poll_travel callback is unavailable");
	const int status = absolute_index(L, -1);
	bool unlinked_clearance = false;
	int unlinked_clear_job = 0;
	auto push_action = [&](const char *action) {
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushstring(L, action);
		lua_setfield(L, result, "action");
		lua_pushvalue(L, status);
		lua_setfield(L, result, "status");
		lua_pushboolean(L, unlinked_clearance);
		lua_setfield(L, result, "unlinked_clearance");
		if (unlinked_clear_job) {
			lua_pushvalue(L, unlinked_clear_job);
			lua_setfield(L, result, "clear_job");
		}
		return result;
	};
	const bool arrived = lua_type(L, status) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, status)) == "arrived";
	if (arrived) {
		lua_getfield(L, travel, "arrived_at");
		const bool has_arrival_time = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (!has_arrival_time) {
			lua_pushvalue(L, now);
			lua_setfield(L, travel, "arrived_at");
			lua_pushvalue(L, now);
			lua_setfield(L, worker, "started");
		}
		push_action("arrived");
		return 1;
	}
	if (lua_type(L, status) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, status)) == "blocked") {
		lua_getfield(L, worker, "object");
		const int object = absolute_index(L, -1);
		if (!call_core(L, "native_mob_worker_refresh_blocked_approach",
					{travel, object, api}, 1))
			return lua_error(L);
		const bool refreshed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (refreshed) {
			push_action("refreshed");
			return 1;
		}
	}
	if (!call_core(L, "native_mob_worker_stuck_clearance",
				{worker, travel, status, now, api}, 3))
		return lua_error(L);
	const int clear_job = absolute_index(L, -3);
	const int linked = absolute_index(L, -2);
	const int feet = absolute_index(L, -1);
	const bool has_clear_job = lua_toboolean(L, clear_job) != 0;
	const bool is_linked = lua_toboolean(L, linked) != 0;
	if (has_clear_job && is_linked) {
		if (!call_api(L, api, "end_travel",
					{travel,
							[&]() {
								lua_pushboolean(L, false);
								return absolute_index(L, -1);
							}()},
					1))
			return luaL_error(L, "worker end_travel callback is unavailable");
		const bool ended = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (ended) {
			lua_pushnil(L);
			lua_setfield(L, worker, "travel");
			lua_pushnil(L);
			lua_setfield(L, worker, "stranded_since");
			lua_pushnil(L);
			lua_setfield(L, worker, "stranded_pos");
			const int result = push_action("cleared");
			lua_pushvalue(L, clear_job);
			lua_setfield(L, result, "clear_job");
			lua_pushvalue(L, feet);
			lua_setfield(L, result, "feet");
			return 1;
		}
	}
	if (has_clear_job && !is_linked) {
		unlinked_clearance = true;
		unlinked_clear_job = clear_job;
	}
	if (lua_type(L, status) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, status)) == "blocked") {
		lua_getfield(L, travel, "waypoints");
		const bool has_waypoints = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (has_waypoints) {
			if (!call_core(L, "native_mob_worker_quarry_blocked_route",
						{worker, travel, now}, 0))
				return lua_error(L);
			push_action("quarry_blocked");
			return 1;
		}
	}
	if (!call_core(L, "native_mob_worker_fail_travel",
				{worker, travel, now, api, postpone, record_failure, retry_context,
						status},
				5))
		return lua_error(L);
	const int failed = absolute_index(L, -5);
	if (!lua_toboolean(L, failed)) {
		push_action("keep");
		return 1;
	}
	const int released = absolute_index(L, -4);
	const int release_error = absolute_index(L, -3);
	const int route_failures = absolute_index(L, -2);
	const int route_delay = absolute_index(L, -1);
	lua_pushnil(L);
	lua_setfield(L, worker, "travel");
	const int result = push_action("failed");
	lua_pushvalue(L, released);
	lua_setfield(L, result, "released");
	lua_pushvalue(L, release_error);
	lua_setfield(L, result, "release_error");
	lua_pushvalue(L, route_failures);
	lua_setfield(L, result, "route_failures");
	lua_pushvalue(L, route_delay);
	lua_setfield(L, result, "route_delay");
	return 1;
}
