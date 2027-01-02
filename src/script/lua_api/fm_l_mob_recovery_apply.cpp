// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_recovery_common.h"

int ModApiFmMob::l_native_mob_resident_recovery_apply(lua_State *L)
{
	luaL_checkstack(L, 24, "resident recovery apply stack");
	if (!lua_istable(L, 1) || !lua_isuserdata(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_isnumber(L, 5) || !lua_istable(L, 6) ||
			!lua_istable(L, 7) || !lua_istable(L, 8) || !lua_isnumber(L, 9) ||
			!lua_isboolean(L, 10) || (!lua_isboolean(L, 11) && !lua_isnil(L, 11)) ||
			!lua_isboolean(L, 12) || !lua_isboolean(L, 13) || !lua_isboolean(L, 14) ||
			!lua_isboolean(L, 15) || !lua_istable(L, 19)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int worker = absolute_index(L, 1);
	const int object = absolute_index(L, 2);
	const int current_pos = absolute_index(L, 3);
	const int center = absolute_index(L, 4);
	const double foot_y = lua_tonumber(L, 5);
	const int box = absolute_index(L, 6);
	const int recovery_targets = absolute_index(L, 7);
	const int target = absolute_index(L, 8);
	const double now = lua_tonumber(L, 9);
	const bool embedded = lua_toboolean(L, 10) != 0;
	const bool actual_trapped = lua_toboolean(L, 11) != 0;
	const bool planned_quarry_tread = lua_toboolean(L, 12) != 0;
	const bool failed_drop_waiting = lua_toboolean(L, 13) != 0;
	const bool stalled_pit = lua_toboolean(L, 14) != 0;
	const bool quarry_route_stalled = lua_toboolean(L, 15) != 0;
	const int last_failure = absolute_index(L, 16);
	const int task = absolute_index(L, 17);
	const bool route_checked = !lua_isnil(L, 18);
	const int api = absolute_index(L, 19);
	double position_x = 0.0, position_y = 0.0, position_z = 0.0;
	double center_x = 0.0, center_y = 0.0, center_z = 0.0;
	double target_x = 0.0, target_y = 0.0, target_z = 0.0;
	if (!std::isfinite(now) ||
			!position(L, current_pos, position_x, position_y, position_z) ||
			!position(L, center, center_x, center_y, center_z) ||
			!position(L, target, target_x, target_y, target_z)) {
		lua_pushboolean(L, false);
		return 1;
	}

	if ((actual_trapped && !planned_quarry_tread) || failed_drop_waiting || stalled_pit) {
		push_position(L, center_x, foot_y, center_z);
		lua_setfield(L, worker, "last_recovery_hole");
	}
	const int clear_task_base = lua_gettop(L);
	lua_pushnil(L);
	const int no_target = absolute_index(L, -1);
	call_core(L, "set_native_mob_task_target", {object, no_target}, 1);
	lua_settop(L, clear_task_base);
	lua_getfield(L, object, "set_pos");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "resident object has no set_pos method");
	lua_pushvalue(L, object);
	lua_pushvalue(L, target);
	if (lua_pcall(L, 2, 0, 0) != 0)
		return lua_error(L);

	lua_getfield(L, worker, "recovery_origin");
	const bool has_recovery_origin = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (!has_recovery_origin) {
		push_position(L, position_x, position_y, position_z);
		lua_setfield(L, worker, "recovery_origin");
	}
	std::size_t target_count = lua_objlen(L, recovery_targets);
	lua_createtable(L, 0, 4);
	lua_pushnumber(L, target_x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, target_y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, target_z);
	lua_setfield(L, -2, "z");
	lua_pushnumber(L, now);
	lua_setfield(L, -2, "at");
	lua_rawseti(L, recovery_targets, static_cast<int>(target_count + 1));
	++target_count;
	while (target_count > 16) {
		for (std::size_t i = 1; i < target_count; ++i) {
			lua_rawgeti(L, recovery_targets, static_cast<int>(i + 1));
			lua_rawseti(L, recovery_targets, static_cast<int>(i));
		}
		lua_pushnil(L);
		lua_rawseti(L, recovery_targets, static_cast<int>(target_count));
		--target_count;
	}
	for (const char *field : {"stranded_since", "stranded_pos", "unreachable_drop_job",
				 "unreachable_drop_since", "quarry_route_blocked_at",
				 "quarry_route_blocked_pos"}) {
		lua_pushnil(L);
		lua_setfield(L, worker, field);
	}
	std::string recovery_reason =
			embedded								 ? "embedded"
			: actual_trapped && planned_quarry_tread ? "quarry_tread_stalled"
			: actual_trapped || failed_drop_waiting || stalled_pit ? "one_node_hole"
			: quarry_route_stalled ? "quarry_route_stalled"
								   : "stuck_position";
	lua_pushlstring(L, recovery_reason.data(), recovery_reason.size());
	lua_setfield(L, worker, "last_recovery_reason");

	bool clearance_released = false;
	std::string failed_clear_job;
	std::string failed_travel_job;
	double landed_feet_y = 0.0;
	lua_rawgeti(L, box, 2);
	const double box_bottom = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	landed_feet_y = std::floor(target_y + box_bottom + 0.501);
	lua_getfield(L, worker, "travel");
	if (lua_istable(L, -1)) {
		const int travel = absolute_index(L, -1);
		const int travel_stack_base = lua_gettop(L);
		lua_getfield(L, api, "plan_stuck_path_cut");
		if (lua_isfunction(L, -1)) {
			const int plan = absolute_index(L, -1);
			push_position(L, std::floor(target_x + 0.5), landed_feet_y,
					std::floor(target_z + 0.5));
			const int landed_feet = absolute_index(L, -1);
			lua_pushvalue(L, plan);
			lua_pushvalue(L, worker);
			lua_pushvalue(L, landed_feet);
			if (lua_pcall(L, 2, 1, 0) != 0)
				return lua_error(L);
			const int cut_job = absolute_index(L, -1);
			if (lua_toboolean(L, cut_job)) {
				failed_clear_job = display_value(L, cut_job);
				lua_getfield(L, api, "link_stuck_path_clearance");
				if (lua_isfunction(L, -1)) {
					lua_pushvalue(L, -1);
					lua_pushvalue(L, worker);
					lua_pushvalue(L, cut_job);
					if (lua_pcall(L, 2, 1, 0) != 0)
						return lua_error(L);
					const bool linked = lua_isboolean(L, -1) && lua_toboolean(L, -1);
					lua_pop(L, 2);
					if (linked) {
						lua_getfield(L, api, "end_travel");
						if (lua_isfunction(L, -1)) {
							lua_pushvalue(L, -1);
							lua_pushvalue(L, travel);
							lua_pushboolean(L, false);
							if (lua_pcall(L, 2, 1, 0) != 0)
								return lua_error(L);
							clearance_released = lua_toboolean(L, -1) != 0;
							lua_pop(L, 2);
						} else {
							lua_pop(L, 1);
						}
					}
				}
				if (clearance_released) {
					lua_getfield(L, travel, "job");
					if (lua_istable(L, -1))
						lua_getfield(L, -1, "id");
					else
						lua_pushnil(L);
					failed_travel_job = display_value(L, -1);
					lua_pushnil(L);
					lua_setfield(L, worker, "travel");
					lua_pushnil(L);
					lua_setfield(L, worker, "last_recovery_reason");
				}
			}
		}
		lua_settop(L, travel_stack_base);
		lua_pop(L, 1);
	}
	if (clearance_released) {
		std::ostringstream cut_message;
		cut_message << "[fm_villagers] event=stuck_path_cut_after_recovery village="
					<< field_text(L, worker, "village")
					<< " resident=" << field_text(L, worker, "resident")
					<< " failed_job=" << failed_travel_job
					<< " clear_job=" << failed_clear_job
					<< " stand=" << std::floor(target_x + 0.5) << "," << landed_feet_y
					<< "," << std::floor(target_z + 0.5);
		log_recovery_event(L, "action", cut_message.str());
	}
	std::ostringstream message;
	message << "[fm_villagers] event=resident_recovered village="
			<< field_text(L, worker, "village")
			<< " resident=" << field_text(L, worker, "resident")
			<< " reason=" << (clearance_released ? "nil" : recovery_reason)
			<< " from=" << position_x << "," << position_y << "," << position_z
			<< " to=" << target_x << "," << target_y << "," << target_z
			<< " last_failure=" << display_value(L, last_failure)
			<< " task=" << display_value(L, task)
			<< " route_checked=" << (route_checked ? "true" : "false");
	lua_getfield(L, worker, "travel");
	message << " active_travel=" << (lua_toboolean(L, -1) ? "true" : "false");
	lua_pop(L, 1);
	log_recovery_event(L, "action", message.str());
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_one_node_hole(lua_State *L)
{
	luaL_checkstack(L, 32, "native resident one-node hole stack");
	const int base = lua_gettop(L);
	auto finish = [&](int raised_sides) {
		lua_settop(L, base);
		lua_pushboolean(L, raised_sides == 4);
		lua_pushinteger(L, raised_sides);
		return 2;
	};
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING)
		return finish(0);
	const int api = 1;
	const int center = 2;
	const int actor = 4;
	double center_x = 0.0, center_y = 0.0, center_z = 0.0;
	if (!position(L, center, center_x, center_y, center_z))
		return finish(0);
	const double foot_y = lua_tonumber(L, 3);
	if (!std::isfinite(foot_y) || std::floor(foot_y) != foot_y || foot_y < -32765.0 ||
			foot_y > 32763.0)
		return finish(0);
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "registered_nodes");
	if (!lua_istable(L, -1))
		return finish(0);
	const int definitions = absolute_index(L, -1);
	auto push_node = [&](int position_index) {
		const int before = lua_gettop(L);
		if (!call_core(L, "get_node_or_nil", {position_index}, 1)) {
			if (lua_gettop(L) > before)
				lua_pop(L, 1);
			return LUA_NOREF;
		}
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return LUA_NOREF;
		}
		return luaL_ref(L, LUA_REGISTRYINDEX);
	};
	auto push_definition = [&](int node_ref) {
		if (node_ref == LUA_NOREF)
			return LUA_NOREF;
		lua_rawgeti(L, LUA_REGISTRYINDEX, node_ref);
		const int node = absolute_index(L, -1);
		int definition = LUA_NOREF;
		if (node_definition(L, definitions, node, definition)) {
			const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
			lua_pop(L, 1);
			return ref;
		}
		lua_pop(L, 1);
		return LUA_NOREF;
	};
	auto node_is = [&](int node_ref, const char *name) {
		if (node_ref == LUA_NOREF)
			return false;
		lua_rawgeti(L, LUA_REGISTRYINDEX, node_ref);
		const bool match = node_name(L, -1) == name;
		lua_pop(L, 1);
		return match;
	};
	auto stable_support = [&](int node_ref, int definition_ref, int position_index) {
		if (node_ref == LUA_NOREF || definition_ref == LUA_NOREF)
			return false;
		lua_rawgeti(L, LUA_REGISTRYINDEX, node_ref);
		const int node = absolute_index(L, -1);
		lua_rawgeti(L, LUA_REGISTRYINDEX, definition_ref);
		const int definition = absolute_index(L, -1);
		const bool walkable = node_boolean(L, definition, "walkable");
		const int before = lua_gettop(L);
		const bool call_ok = walkable && call_api(L, api, "is_stable_build_support",
												 {node, definition, position_index}, 1);
		const bool stable = call_ok && lua_toboolean(L, -1) != 0;
		if (call_ok)
			lua_pop(L, 1);
		else if (walkable && lua_gettop(L) > before)
			lua_pop(L, 1);
		lua_pop(L, 2);
		return stable;
	};
	auto protected_at = [&](int position_index) {
		const int before = lua_gettop(L);
		if (!call_core(L, "is_protected", {position_index, actor}, 1)) {
			if (lua_gettop(L) > before)
				lua_pop(L, 1);
			return true;
		}
		const bool protected_actor = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_pushliteral(L, "");
		const int empty_actor = absolute_index(L, -1);
		const int empty_before_call = lua_gettop(L);
		if (!call_core(L, "is_protected", {position_index, empty_actor}, 1)) {
			if (lua_gettop(L) > empty_before_call)
				lua_pop(L, 1);
			lua_pop(L, 1);
			return true;
		}
		const bool protected_empty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		return protected_actor || protected_empty;
	};
	push_position(L, center_x, foot_y - 1.0, center_z);
	const int current_floor = absolute_index(L, -1);
	if (!call_api(L, api, "is_safe_node_position", {current_floor}, 1))
		return finish(0);
	const bool current_floor_safe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!current_floor_safe)
		return finish(0);
	const int current_node = push_node(current_floor);
	const int current_definition = push_definition(current_node);
	const bool current_stable =
			stable_support(current_node, current_definition, current_floor);
	if (current_node != LUA_NOREF)
		luaL_unref(L, LUA_REGISTRYINDEX, current_node);
	if (current_definition != LUA_NOREF)
		luaL_unref(L, LUA_REGISTRYINDEX, current_definition);
	if (!current_stable)
		return finish(0);
	int raised_sides = 0;
	const int directions[][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	for (const auto &direction : directions) {
		push_position(L, center_x + direction[0], foot_y, center_z + direction[1]);
		const int support_pos = absolute_index(L, -1);
		push_position(L, center_x + direction[0], foot_y + 1.0, center_z + direction[1]);
		const int feet_pos = absolute_index(L, -1);
		push_position(L, center_x + direction[0], foot_y + 2.0, center_z + direction[1]);
		const int head_pos = absolute_index(L, -1);
		bool positions_safe = true;
		for (int check : {support_pos, feet_pos, head_pos}) {
			const int before = lua_gettop(L);
			if (!call_api(L, api, "is_safe_node_position", {check}, 1)) {
				if (lua_gettop(L) > before)
					lua_pop(L, 1);
				positions_safe = false;
				break;
			}
			positions_safe = lua_toboolean(L, -1) != 0 && positions_safe;
			lua_pop(L, 1);
		}
		if (!positions_safe) {
			lua_pop(L, 3);
			continue;
		}
		const int support_ref = push_node(support_pos);
		const int feet_ref = push_node(feet_pos);
		const int head_ref = push_node(head_pos);
		const int support_def = push_definition(support_ref);
		double support_damage = 0.0;
		if (support_def != LUA_NOREF) {
			lua_rawgeti(L, LUA_REGISTRYINDEX, support_def);
			support_damage = node_number(L, -1, "damage_per_second");
			lua_pop(L, 1);
		}
		const bool eligible = support_ref != LUA_NOREF && feet_ref != LUA_NOREF &&
							  head_ref != LUA_NOREF && support_def != LUA_NOREF &&
							  !node_is(support_ref, "ignore") &&
							  !node_is(feet_ref, "ignore") &&
							  !node_is(head_ref, "ignore") && support_damage <= 0.0 &&
							  stable_support(support_ref, support_def, support_pos) &&
							  node_is(feet_ref, "air") && node_is(head_ref, "air") &&
							  !protected_at(support_pos) && !protected_at(feet_pos) &&
							  !protected_at(head_pos);
		if (eligible)
			++raised_sides;
		for (int ref : {support_ref, feet_ref, head_ref, support_def}) {
			if (ref != LUA_NOREF)
				luaL_unref(L, LUA_REGISTRYINDEX, ref);
		}
		lua_pop(L, 3);
	}
	return finish(raised_sides);
}

int ModApiFmMob::l_native_mob_resident_recovery_step(lua_State *L)
{
	luaL_checkstack(L, 64, "native resident recovery step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!std::isfinite(lua_tonumber(L, 3)))
		return luaL_error(L, "invalid native resident recovery step arguments");
	const int worker = absolute_index(L, 1);
	const int api = absolute_index(L, 2);
	const int now = absolute_index(L, 3);
	auto invoke = [&](lua_CFunction function, std::initializer_list<int> arguments,
						  int results) {
		lua_pushcfunction(L, function);
		for (int argument : arguments)
			lua_pushvalue(L, absolute_index(L, argument));
		return lua_pcall(L, static_cast<int>(arguments.size()), results, 0) == 0;
	};
	auto done = [&](bool recovered) {
		lua_settop(L, 3);
		lua_pushboolean(L, recovered);
		return 1;
	};
	if (!invoke(l_native_mob_resident_recovery_context, {worker, api, now}, 1))
		return lua_error(L);
	const int context = absolute_index(L, -1);
	if (!lua_istable(L, context))
		return done(false);
	auto field = [&](int table, const char *name) {
		lua_getfield(L, table, name);
		return absolute_index(L, -1);
	};
	const int object = field(context, "object");
	const int pos = field(context, "position");
	const int center = field(context, "center");
	const int village = field(context, "village");
	const int box = field(context, "box");
	const int actor = field(context, "actor");
	const int recovery_targets = field(context, "recovery_targets");
	const int observation = field(context, "observation");
	if (!lua_istable(L, observation) || !lua_istable(L, recovery_targets))
		return done(false);
	const int embedded_ref = field(observation, "embedded");
	const bool embedded = lua_toboolean(L, embedded_ref) != 0;
	const int foot_y = field(observation, "foot_y");
	const int observed_trapped = field(observation, "trapped");
	const int raised_sides = field(observation, "raised_sides");
	const int last_failure = field(observation, "last_failure");
	const int task = field(observation, "task");
	bool actual_trapped = !embedded && lua_toboolean(L, observed_trapped) != 0;
	bool trapped = actual_trapped;
	bool shallow_pit = !embedded && lua_tonumber(L, raised_sides) >= 3.0;
	bool planned_quarry_tread = false;
	bool quarry_route_stalled = false;
	bool failed_drop_waiting = false;
	bool stalled_pit = false;
	if (!embedded) {
		int call_base = lua_gettop(L);
		lua_pushboolean(L, actual_trapped);
		const int actual_trapped_ref = absolute_index(L, -1);
		if (!invoke(l_native_mob_resident_recovery_quarry_route_state,
					{worker, now, pos, actual_trapped_ref, raised_sides, task}, 1))
			return lua_error(L);
		quarry_route_stalled = lua_toboolean(L, -1) != 0;
		lua_settop(L, call_base);

		call_base = lua_gettop(L);
		lua_pushboolean(L, trapped);
		const int trapped_ref = absolute_index(L, -1);
		lua_pushboolean(L, shallow_pit);
		const int shallow_ref = absolute_index(L, -1);
		lua_pushboolean(L, quarry_route_stalled);
		const int route_stalled_ref = absolute_index(L, -1);
		if (!invoke(l_native_mob_resident_recovery_quarry_tread_state,
					{api, village, worker, center, now, trapped_ref, shallow_ref,
							route_stalled_ref},
					3))
			return lua_error(L);
		planned_quarry_tread = lua_toboolean(L, -3) != 0;
		trapped = lua_toboolean(L, -2) != 0;
		shallow_pit = lua_toboolean(L, -1) != 0;
		lua_settop(L, call_base);

		call_base = lua_gettop(L);
		lua_pushboolean(L, trapped);
		const int current_trapped_ref = absolute_index(L, -1);
		lua_pushboolean(L, shallow_pit);
		const int current_shallow_ref = absolute_index(L, -1);
		lua_pushboolean(L, quarry_route_stalled);
		const int current_route_ref = absolute_index(L, -1);
		if (!invoke(l_native_mob_resident_recovery_quarry_escape,
					{worker, object, center, current_trapped_ref, current_shallow_ref,
							current_route_ref, api},
					1))
			return lua_error(L);
		const bool escape_queued = lua_toboolean(L, -1) != 0;
		lua_settop(L, call_base);
		if (escape_queued)
			return done(false);

		if (!invoke(l_native_mob_resident_recovery_drop_state, {worker, now, task, pos},
					1))
			return lua_error(L);
		failed_drop_waiting = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, worker, "travel");
		const bool has_travel = lua_istable(L, -1);
		lua_pop(L, 1);
		const bool arrived = lua_type(L, task) == LUA_TSTRING &&
							 std::strcmp(lua_tostring(L, task), "arrived") == 0;
		const bool movement_task = has_travel && !lua_isnil(L, task) && !arrived;

		call_base = lua_gettop(L);
		lua_pushboolean(L, trapped);
		const int current_trapped = absolute_index(L, -1);
		lua_pushboolean(L, failed_drop_waiting);
		const int drop_waiting = absolute_index(L, -1);
		lua_pushboolean(L, shallow_pit);
		const int current_shallow = absolute_index(L, -1);
		lua_pushboolean(L, movement_task);
		const int moving = absolute_index(L, -1);
		if (!invoke(l_native_mob_resident_recovery_stuck_gate,
					{worker, pos, now, task, current_trapped, drop_waiting,
							current_shallow, moving},
					2))
			return lua_error(L);
		const bool should_recover = lua_toboolean(L, -2) != 0;
		stalled_pit = lua_toboolean(L, -1) != 0;
		lua_settop(L, call_base);
		if (!should_recover)
			return done(false);

		if (!invoke(l_native_mob_resident_recovery_path_clearance,
					{worker, center, foot_y, api}, 1))
			return lua_error(L);
		const bool clearance_queued = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (clearance_queued)
			return done(false);
	}
	lua_pushboolean(L, embedded);
	const int embedded_arg = absolute_index(L, -1);
	lua_pushboolean(L, trapped);
	const int trapped_arg = absolute_index(L, -1);
	if (!invoke(l_native_mob_resident_recovery_find_landing,
				{api, village, worker, center, foot_y, object, box, actor,
						recovery_targets, embedded_arg, now, trapped_arg, pos},
				4))
		return lua_error(L);
	const int target = absolute_index(L, -4);
	const int preferred_landing = absolute_index(L, -3);
	if (!lua_istable(L, target))
		return done(false);
	lua_pushboolean(L, embedded);
	const int embedded_apply = absolute_index(L, -1);
	if (embedded)
		lua_pushnil(L);
	else
		lua_pushboolean(L, actual_trapped);
	const int actual_trapped_apply = absolute_index(L, -1);
	lua_pushboolean(L, planned_quarry_tread);
	const int planned_tread_apply = absolute_index(L, -1);
	lua_pushboolean(L, failed_drop_waiting);
	const int drop_waiting_apply = absolute_index(L, -1);
	lua_pushboolean(L, stalled_pit);
	const int stalled_pit_apply = absolute_index(L, -1);
	lua_pushboolean(L, quarry_route_stalled);
	const int route_stalled_apply = absolute_index(L, -1);
	if (!invoke(l_native_mob_resident_recovery_apply,
				{worker, object, pos, center, foot_y, box, recovery_targets, target, now,
						embedded_apply, actual_trapped_apply, planned_tread_apply,
						drop_waiting_apply, stalled_pit_apply, route_stalled_apply,
						last_failure, task, preferred_landing, api},
				1))
		return lua_error(L);
	return 1;
}
