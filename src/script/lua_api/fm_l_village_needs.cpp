// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_needs_common.h"

int ModApiFmVillagePlanning::l_native_village_survival_decision(lua_State *L)
{
	auto **ref = static_cast<ObjectRef **>(luaL_testudata(L, 1, ObjectRef::className));
	auto *mob =
			ref && *ref ? dynamic_cast<FmMobSAO *>(ObjectRef::getobject(*ref)) : nullptr;
	if (!mob || mob->isGone())
		return invalid(L, "object must be a live native mob ObjectRef");
	if (!lua_isnoneornil(L, 2) && !lua_istable(L, 2))
		return invalid(L, "survival facts must be a table or nil");
	const int facts_table = lua_isnoneornil(L, 2) ? 0 : 2;

	const auto &definition = mob->getDefinition();
	fm_village_needs::SurvivalSnapshot snapshot;
	snapshot.hp = mob->getHP();
	snapshot.hp_max = mob->getMaxHP();
	snapshot.hunger = mob->getHunger();
	snapshot.hunger_max = definition.hunger_max;
	snapshot.hunger_drain = definition.hunger_drain;
	snapshot.food_seek_fraction = definition.food_seek_fraction;
	snapshot.native_forage = !definition.food_items.empty() ||
							 !definition.food_nodes.empty() ||
							 !definition.food_nodes_top_only.empty();
	snapshot.last_heat = mob->getLastHeat();
	snapshot.cold_below = definition.cold_below;
	snapshot.hot_above = definition.hot_above;
	snapshot.cold_damage_rate = definition.cold_damage_rate;
	snapshot.hot_damage_rate = definition.hot_damage_rate;
	snapshot.contact_rate = mob->getLastNodeContactRate();
	snapshot.seeking_air = mob->isSeekingAir();

	fm_village_needs::SurvivalFacts facts;
	if (facts_table &&
			(!read_boolean(L, facts_table, "threat", false, false, &facts.threat) ||
					!read_boolean(L, facts_table, "transfer_pending", false, false,
							&facts.transfer_pending) ||
					!read_boolean(L, facts_table, "can_interrupt", true, false,
							&facts.can_interrupt) ||
					!read_boolean(L, facts_table, "carried_meal", false, false,
							&facts.carried_meal) ||
					!read_boolean(L, facts_table, "stock_meal", false, false,
							&facts.stock_meal) ||
					!read_boolean(L, facts_table, "forage_available", false, false,
							&facts.forage_available) ||
					!read_boolean(L, facts_table, "shelter_available", false, false,
							&facts.shelter_available) ||
					!read_string(L, facts_table, "previous_action", "", false,
							&facts.previous_action) ||
					!read_number(L, facts_table, "thermal_margin", 2.0, false,
							&facts.thermal_margin)))
		return invalid(L, "invalid survival fact types");

	const auto decision = fm_village_needs::decide_survival(snapshot, facts);
	if (!decision)
		return invalid(L, "invalid or out-of-range native mob survival snapshot");
	push_survival_decision(L, *decision);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_apply_survival_decision(lua_State *L)
{
	luaL_checkstack(L, 24, "native survival decision application stack");
	if (!lua_istable(L, 1) || !lua_isuserdata(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_istable(L, 6) ||
			!lua_isnumber(L, 7) || !lua_istable(L, 8))
		return luaL_error(L, "invalid native survival decision application arguments");
	const int worker = 1;
	const int object = 2;
	const int village = 3;
	const int resident = 4;
	const int info = 5;
	const int decision = 6;
	const int now = 7;
	const int api = 8;
	lua_getfield(L, decision, "action");
	if (lua_type(L, -1) != LUA_TSTRING)
		return luaL_error(L, "native survival decision action is malformed");
	const std::string action(lua_tostring(L, -1));
	lua_pop(L, 1);
	if (action == "work") {
		lua_getfield(L, worker, "travel");
		const bool cancel_task = !lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!clear_survival(L, worker, object, cancel_task))
			return luaL_error(L, "native mob survival task cancellation failed");
		lua_pushboolean(L, false);
		return 1;
	}
	if (action == "wait" ||
			(action != "flee" && action != "eat_carried" && action != "seek_meal" &&
					action != "forage" && action != "seek_shelter")) {
		if (!clear_survival(L, worker, object, false))
			return luaL_error(L, "native mob survival handoff failed");
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, worker, "survival_action");
	const bool changed = lua_type(L, -1) != LUA_TSTRING ||
						 std::string_view(lua_tostring(L, -1)) != action;
	const bool had_previous_action = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	if (changed) {
		if (had_previous_action) {
			lua_pushnil(L);
			const int target = absolute_index(L, -1);
			if (!call_core(L, "set_native_mob_task_target", {object, target}, 0))
				return lua_error(L);
			lua_pop(L, 1);
		} else {
			if (!call_core(L, "native_mob_worker_interrupt", {worker, api}, 1))
				return lua_error(L);
			lua_pop(L, 1);
		}
		lua_pushlstring(L, action.data(), action.size());
		lua_setfield(L, worker, "survival_action");
		lua_getfield(L, decision, "reason");
		lua_setfield(L, worker, "survival_reason");
		lua_pushnil(L);
		lua_setfield(L, worker, "survival_route_retry");
		lua_pushvalue(L, now);
		lua_setfield(L, worker, "survival_started_at");
		lua_getfield(L, info, "hunger");
		lua_setfield(L, worker, "survival_last_hunger");
	}
	lua_getfield(L, decision, "reason");
	const bool needs_air = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "needs_air";
	lua_pop(L, 1);
	if (needs_air) {
		lua_pushboolean(L, true);
		return 1;
	}
	if (action == "eat_carried") {
		lua_getfield(L, worker, "village");
		const int village_id = absolute_index(L, -1);
		lua_getfield(L, worker, "resident");
		const int resident_id = absolute_index(L, -1);
		const bool consume_call = call_core(L, "native_village_consume_survival_meal",
				{api, village_id, resident_id, now}, 1);
		if (!consume_call)
			return lua_error(L);
		const bool consumed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (consumed) {
			if (!clear_survival(L, worker, object, false))
				return luaL_error(L, "native carried meal survival cleanup failed");
		} else {
			lua_getfield(L, api, "_load");
			if (!lua_isfunction(L, -1))
				return luaL_error(L, "native survival village lookup is unavailable");
			lua_getfield(L, worker, "village");
			if (lua_pcall(L, 1, 1, 0) != 0)
				return lua_error(L);
			const int current_village = absolute_index(L, -1);
			const int current_resident = [&]() {
				if (lua_istable(L, current_village)) {
					lua_getfield(L, current_village, "residents");
					if (lua_istable(L, -1)) {
						lua_getfield(L, worker, "resident");
						lua_gettable(L, -2);
						lua_remove(L, -2);
						return absolute_index(L, -1);
					}
					lua_pop(L, 1);
				}
				lua_pushnil(L);
				return absolute_index(L, -1);
			}();
			if (!lua_istable(L, current_resident)) {
				lua_pushnumber(L, lua_tonumber(L, now) + 5.0);
				lua_setfield(L, worker, "survival_carried_retry_at");
				if (!clear_survival(L, worker, object, false))
					return luaL_error(L, "native carried meal survival cleanup failed");
			} else {
				lua_getfield(L, current_resident, "survival_meal");
				const bool pending = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!pending) {
					lua_pushnumber(L, lua_tonumber(L, now) + 5.0);
					lua_setfield(L, worker, "survival_carried_retry_at");
					if (!clear_survival(L, worker, object, false))
						return luaL_error(
								L, "native carried meal survival cleanup failed");
				}
			}
		}
		lua_pushboolean(L, true);
		return 1;
	}
	if (action == "seek_meal") {
		lua_getfield(L, worker, "village");
		const int village_id = absolute_index(L, -1);
		lua_getfield(L, worker, "resident");
		const int resident_id = absolute_index(L, -1);
		lua_getfield(L, api, "consume_household_food");
		bool consumed = false;
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, village_id);
			lua_pushvalue(L, resident_id);
			if (lua_pcall(L, 2, 1, 0) != 0)
				return lua_error(L);
			consumed = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		if (!consumed) {
			lua_pushnumber(L, lua_tonumber(L, now) + 5.0);
			lua_setfield(L, worker, "survival_stock_retry_at");
			lua_pushnil(L);
			lua_setfield(L, worker, "survival_stock_check");
		}
		if (!clear_survival(L, worker, object, false))
			return luaL_error(L, "native household meal survival cleanup failed");
		lua_pushboolean(L, true);
		return 1;
	}
	if (action == "forage") {
		lua_pushboolean(L, true);
		return 1;
	}
	const int shelter_base = lua_gettop(L);
	lua_pushcfunction(L, l_native_village_survival_shelter_step);
	for (int argument : {worker, village, resident, info, now, api, info})
		lua_pushvalue(L, argument);
	if (lua_pcall(L, 7, 2, 0) != 0)
		return lua_error(L);
	const bool handled = lua_toboolean(L, -2) != 0;
	const bool no_shelter = lua_toboolean(L, -1) != 0;
	lua_settop(L, shelter_base);
	if (no_shelter) {
		lua_getfield(L, village, "id");
		const char *village_id = lua_tostring(L, -1);
		lua_getfield(L, worker, "resident");
		const char *resident_id = lua_tostring(L, -1);
		lua_pushliteral(L, "warning");
		lua_pushfstring(L,
				"[fm_villagers] no reachable safe survival shelter village=%s resident=%s",
				village_id ? village_id : "?", resident_id ? resident_id : "?");
		const int level = absolute_index(L, -2);
		const int message = absolute_index(L, -1);
		call_core(L, "log", {level, message}, 0);
		lua_settop(L, shelter_base);
	}
	lua_pushboolean(L, handled);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_survival_shelter_step(lua_State *L)
{
	luaL_checkstack(L, 32, "native survival shelter step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_isnumber(L, 5) || !lua_istable(L, 6) ||
			!lua_istable(L, 7))
		return luaL_error(L, "invalid native survival shelter step arguments");
	const int worker = 1;
	const int village = 2;
	const int resident = 3;
	const int now = 5;
	const int api = 6;
	const int climate_info = 7;
	const int filter = push_survival_climate_filter(L, climate_info);
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	const double current_time = lua_tonumber(L, now);
	std::string status;
	if (call_core(L, "get_native_mob_task_status", {object}, 1)) {
		if (lua_type(L, -1) == LUA_TSTRING)
			status = lua_tostring(L, -1);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, worker, "survival_route_retry");
	const double retry_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (current_time < retry_at && (status == "moving" || status == "arrived")) {
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_pushnumber(L, current_time + (status == "blocked" ? 5.0 : 2.0));
	lua_setfield(L, worker, "survival_route_retry");
	auto same_position = [&](int first, int second) {
		first = absolute_index(L, first);
		second = absolute_index(L, second);
		if (!lua_istable(L, first) || !lua_istable(L, second))
			return false;
		lua_getfield(L, api, "near");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, first);
			lua_pushvalue(L, second);
			lua_pushnumber(L, 0.01);
			if (lua_pcall(L, 3, 1, 0) != 0)
				return lua_error(L) != 0;
			const bool result = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return result;
		}
		lua_pop(L, 1);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, first, axis);
			lua_getfield(L, second, axis);
			const bool equal = lua_type(L, -2) == LUA_TNUMBER &&
							   lua_type(L, -1) == LUA_TNUMBER &&
							   lua_tonumber(L, -2) == lua_tonumber(L, -1);
			lua_pop(L, 2);
			if (!equal)
				return false;
		}
		return true;
	};
	auto admit_target = [&](int target) {
		target = absolute_index(L, target);
		if (!lua_istable(L, target))
			return false;
		lua_getfield(L, worker, "survival_shelter_candidate");
		const int previous = absolute_index(L, -1);
		const bool already_moving = same_position(previous, target) &&
									(status == "moving" || status == "arrived");
		lua_pop(L, 1);
		if (already_moving)
			return true;
		lua_pushnumber(L, 0.5);
		const int reach = absolute_index(L, -1);
		if (!call_core(L, "set_native_mob_task_target", {object, target, reach}, 1))
			return lua_error(L) != 0;
		const bool accepted = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		if (!accepted)
			return false;
		lua_getfield(L, api, "_copy");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, target);
			if (lua_pcall(L, 1, 1, 0) != 0)
				return lua_error(L) != 0;
		} else {
			lua_pop(L, 1);
			lua_pushvalue(L, target);
		}
		lua_setfield(L, worker, "survival_shelter_candidate");
		return true;
	};
	if (!call_core(L, "native_mob_find_village_shelter",
				{village, worker, resident, filter}, 1))
		return lua_error(L);
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "stand");
		const int stand = absolute_index(L, -1);
		if (admit_target(stand)) {
			lua_pushboolean(L, true);
			lua_pushboolean(L, false);
			return 2;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_getfield(L, object, "get_pos");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
	} else {
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
	}
	const int from = absolute_index(L, -1);
	if (lua_istable(L, from)) {
		lua_createtable(L, 0, 3);
		const int work = absolute_index(L, -1);
		bool valid_position = true;
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, from, axis);
			if (lua_type(L, -1) != LUA_TNUMBER) {
				lua_pop(L, 1);
				valid_position = false;
				break;
			}
			const double rounded = std::floor(lua_tonumber(L, -1) + 0.5);
			lua_pop(L, 1);
			lua_pushnumber(L, rounded);
			lua_setfield(L, work, axis);
		}
		if (valid_position) {
			lua_getfield(L, village, "setup_actor");
			if (!lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				lua_pushliteral(L, "");
			}
			const int actor = absolute_index(L, -1);
			lua_pushvalue(L, filter);
			lua_pushvalue(L, village);
			lua_pushvalue(L, api);
			lua_pushcclosure(L, survival_standing_accept, 3);
			const int accept = absolute_index(L, -1);
			lua_pushinteger(L, 2);
			const int max_down = absolute_index(L, -1);
			lua_pushinteger(L, 4);
			const int radius = absolute_index(L, -1);
			lua_getfield(L, api, "find_standing_candidates");
			const bool has_candidates = lua_isfunction(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, api, "find_reachable_candidate");
			const bool has_reachable = lua_isfunction(L, -1);
			lua_pop(L, 1);
			if (has_candidates && has_reachable) {
				if (!call_api(L, api, "find_standing_candidates",
							{work, actor, max_down, accept, radius}, 1))
					return lua_error(L);
				if (lua_istable(L, -1)) {
					const int candidates = absolute_index(L, -1);
					lua_pushinteger(L, 1);
					const int max_jump = absolute_index(L, -1);
					lua_pushinteger(L, 2);
					const int max_drop = absolute_index(L, -1);
					if (!call_api(L, api, "find_reachable_candidate",
								{from, candidates, max_jump, max_drop}, 1))
						return lua_error(L);
					{
						const int target = absolute_index(L, -1);
						if (admit_target(target)) {
							lua_pushboolean(L, true);
							lua_pushboolean(L, false);
							return 2;
						}
						lua_pop(L, 1);
					}
				}
			}
		}
	}
	lua_pushnil(L);
	const int no_target = absolute_index(L, -1);
	if (!call_core(L, "set_native_mob_task_target", {object, no_target}, 0))
		return lua_error(L);
	lua_pushnumber(L, current_time + 5.0);
	lua_setfield(L, worker, "survival_route_retry");
	lua_getfield(L, worker, "survival_shelter_log_at");
	const double log_after = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	const bool should_log = current_time >= log_after;
	if (should_log) {
		lua_pushnumber(L, current_time + 60.0);
		lua_setfield(L, worker, "survival_shelter_log_at");
	}
	lua_pushboolean(L, true);
	lua_pushboolean(L, should_log);
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_survival_forage_progress(lua_State *L)
{
	luaL_checkstack(L, 14, "native survival forage progress stack");
	if (!lua_istable(L, 1) || !lua_isuserdata(L, 2) || !lua_istable(L, 3) ||
			!lua_isnumber(L, 4) || !lua_istable(L, 5))
		return luaL_error(L, "invalid native survival forage progress arguments");
	const int worker = 1;
	const int object = 2;
	const int info = 3;
	const int now = 4;
	const int api = 5;
	lua_getfield(L, worker, "survival_action");
	const bool foraging = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "forage";
	lua_pop(L, 1);
	if (!foraging) {
		lua_pushboolean(L, false);
		return 1;
	}
	const double current_time = lua_tonumber(L, now);
	lua_getfield(L, info, "hunger");
	const bool hunger_number = lua_type(L, -1) == LUA_TNUMBER;
	const double hunger = hunger_number ? lua_tonumber(L, -1) : 0.0;
	lua_getfield(L, worker, "survival_last_hunger");
	const double previous_hunger = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : hunger;
	lua_pop(L, 1);
	if (hunger_number && hunger > previous_hunger + 0.001) {
		lua_pushvalue(L, now);
		lua_setfield(L, worker, "survival_started_at");
	}
	lua_pushvalue(L, -1);
	lua_setfield(L, worker, "survival_last_hunger");
	lua_pop(L, 1);
	lua_getfield(L, worker, "survival_started_at");
	const double started_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : current_time;
	lua_pop(L, 1);
	if (current_time - started_at < 10.0) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!clear_survival(L, worker, object, true))
		return luaL_error(L, "native survival forage cancellation failed");
	lua_pushnumber(L, current_time + 60.0);
	lua_setfield(L, worker, "survival_forage_retry_at");
	lua_getfield(L, api, "plan_auto_forage");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, worker, "village");
	if (lua_pcall(L, 1, 2, 0) != 0) {
		const int error = absolute_index(L, -1);
		lua_pushboolean(L, true);
		lua_pushliteral(L, "failed");
		lua_pushvalue(L, error);
		return 3;
	}
	const int planned = absolute_index(L, -2);
	const int reason = absolute_index(L, -1);
	lua_pushboolean(L, true);
	if (lua_toboolean(L, planned)) {
		lua_pushliteral(L, "planned");
		lua_pushnil(L);
	} else if (lua_toboolean(L, reason)) {
		lua_pushliteral(L, "unavailable");
		lua_pushvalue(L, reason);
	} else {
		lua_pushnil(L);
		lua_pushnil(L);
	}
	return 3;
}

int ModApiFmVillagePlanning::l_native_village_survival_stock_meal(lua_State *L)
{
	luaL_checkstack(L, 24, "native survival stock meal check stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isuserdata(L, 4) || !lua_isnumber(L, 5) || !lua_isnumber(L, 6) ||
			!lua_istable(L, 7))
		return luaL_error(L, "invalid native survival stock meal arguments");
	const int worker = 1;
	const int village = 2;
	const int resident = 3;
	const int object = 4;
	const int now = 5;
	const int game_time = 6;
	const int api = 7;
	lua_getfield(L, resident, "next_meal");
	const bool meal_due =
			!lua_isnumber(L, -1) || lua_tonumber(L, -1) <= lua_tonumber(L, game_time);
	lua_pop(L, 1);
	lua_getfield(L, worker, "survival_stock_retry_at");
	const bool retry_ready =
			!lua_isnumber(L, -1) || lua_tonumber(L, now) >= lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!meal_due || !retry_ready) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, worker, "survival_stock_check");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, worker, "survival_stock_check");
	}
	const int cache = absolute_index(L, -1);
	lua_getfield(L, cache, "retry_at");
	if (lua_isnumber(L, -1) && lua_tonumber(L, now) < lua_tonumber(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, cache, "available");
		const bool available = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		lua_pushboolean(L, available);
		return 1;
	}
	lua_pushnumber(L, lua_tonumber(L, now) + 1.0);
	lua_setfield(L, cache, "retry_at");
	lua_pushboolean(L, false);
	lua_setfield(L, cache, "available");
	lua_getfield(L, api, "get_stockpile");
	const bool has_slots = lua_isfunction(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, api, "get_stockpile_slot_locks");
	const bool has_locks = lua_isfunction(L, -1);
	lua_pop(L, 1);
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "can_feed_native_mob");
	const bool can_feed_exists = lua_isfunction(L, -1);
	lua_pop(L, 2);
	if (!has_slots || !has_locks || !can_feed_exists) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, village, "id");
	const int village_id = absolute_index(L, -1);
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absolute_index(L, -1);
	if (!call_api(L, api, "get_stockpile", {village_id, actor}, 1))
		return lua_error(L);
	const int slots = absolute_index(L, -1);
	if (!lua_istable(L, slots)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!call_api(L, api, "get_stockpile_slot_locks", {village_id, actor}, 1))
		return lua_error(L);
	const int locks = absolute_index(L, -1);
	if (!lua_istable(L, locks)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const std::size_t count = lua_objlen(L, slots);
	for (std::size_t index = 1; index <= count; ++index) {
		lua_rawgeti(L, slots, static_cast<int>(index));
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		const int serialized_stack = absolute_index(L, -1);
		lua_rawgeti(L, locks, static_cast<int>(index));
		const bool locked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (locked) {
			lua_pop(L, 1);
			continue;
		}
		lua_getglobal(L, "ItemStack");
		if (!lua_isfunction(L, -1))
			return luaL_error(L, "ItemStack constructor is unavailable");
		lua_pushvalue(L, serialized_stack);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const int meal = absolute_index(L, -1);
		lua_getfield(L, meal, "is_empty");
		if (!lua_isfunction(L, -1))
			return luaL_error(L, "ItemStack:is_empty is unavailable");
		lua_pushvalue(L, meal);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const bool empty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (empty) {
			lua_pop(L, 2);
			continue;
		}
		lua_getfield(L, meal, "set_count");
		if (!lua_isfunction(L, -1))
			return luaL_error(L, "ItemStack:set_count is unavailable");
		lua_pushvalue(L, meal);
		lua_pushinteger(L, 1);
		if (lua_pcall(L, 2, 0, 0) != 0)
			return lua_error(L);
		if (!call_core(L, "can_feed_native_mob", {object, meal}, 1))
			return lua_error(L);
		const bool available = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (available) {
			lua_pushboolean(L, true);
			lua_setfield(L, cache, "available");
			lua_pushboolean(L, true);
			return 1;
		}
		lua_pop(L, 2);
	}
	lua_pushboolean(L, false);
	return 1;
}
