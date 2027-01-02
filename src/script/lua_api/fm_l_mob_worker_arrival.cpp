// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_worker_common.h"

int ModApiFmMob::l_native_mob_worker_start_travel(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker start travel stack");
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && !lua_istable(L, 2)) ||
			(!lua_isnil(L, 3) && !lua_istable(L, 3)) || !lua_istable(L, 4) ||
			!lua_isnumber(L, 5) || !lua_isnumber(L, 6) || !lua_isboolean(L, 7) ||
			!lua_isfunction(L, 8) || (!lua_isnil(L, 9) && !lua_isfunction(L, 9)) ||
			!lua_isfunction(L, 10) || !lua_isfunction(L, 11))
		return luaL_error(L, "invalid native worker start travel arguments");
	const int worker = 1;
	const int village = 2;
	const int resident = 3;
	const int api = 4;
	const int now = 5;
	const int cargo_count = 6;
	const int material_needed = 7;
	const int eligible = 8;
	const int brain = 9;
	const int postpone = 10;
	const int record_failure = 11;
	lua_getfield(L, worker, "village");
	const int village_id = absolute_index(L, -1);
	lua_getfield(L, worker, "resident");
	const int resident_id = absolute_index(L, -1);
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	lua_pushinteger(L, 30);
	const int radius = absolute_index(L, -1);
	lua_pushinteger(L, 1);
	const int budget = absolute_index(L, -1);
	const int before_travel = lua_gettop(L);
	if (!call_api(L, api, "start_travel",
				{village_id, resident_id, object, radius, budget, eligible, brain}, 3)) {
		if (lua_gettop(L) > before_travel)
			return lua_error(L);
		return luaL_error(L, "worker start_travel callback is unavailable");
	}
	const int travel = absolute_index(L, -3);
	const int failure = absolute_index(L, -2);
	const int rejected = absolute_index(L, -1);
	lua_newtable(L);
	const int result = absolute_index(L, -1);
	if (lua_istable(L, travel)) {
		lua_pushvalue(L, travel);
		lua_setfield(L, worker, "travel");
		lua_getfield(L, travel, "job");
		lua_getfield(L, -1, "managed_adapter");
		const bool quarry_escape =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == "quarry_escape";
		lua_pop(L, 2);
		if (!quarry_escape) {
			lua_pushnil(L);
			lua_setfield(L, worker, "quarry_route_blocked_at");
			lua_pushnil(L);
			lua_setfield(L, worker, "quarry_route_blocked_pos");
		}
		lua_pushvalue(L, now);
		lua_setfield(L, worker, "started");
		lua_pushliteral(L, "started");
		lua_setfield(L, result, "action");
		lua_pushvalue(L, travel);
		lua_setfield(L, result, "travel");
		return 1;
	}
	int quarry_log = 0;
	int quarry_age = 0;
	int quarry_position = 0;
	if (lua_type(L, failure) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, failure)) == "quarry route unavailable") {
		if (!call_core(L, "native_mob_worker_quarry_route_unavailable",
					{worker, object, now}, 3))
			return lua_error(L);
		quarry_log = absolute_index(L, -3);
		quarry_age = absolute_index(L, -2);
		quarry_position = absolute_index(L, -1);
	} else {
		lua_pushboolean(L, false);
		quarry_log = absolute_index(L, -1);
		lua_pushnil(L);
		quarry_age = absolute_index(L, -1);
		lua_pushnil(L);
		quarry_position = absolute_index(L, -1);
	}
	lua_pushboolean(L, true);
	const int force_queue = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_inventory_delivery",
				{worker, village, resident, api, now, cargo_count, material_needed,
						force_queue},
				0))
		return lua_error(L);
	if (!call_core(L, "native_mob_worker_start_failure",
				{worker, village, resident, now, failure, rejected, cargo_count, api,
						postpone, record_failure},
				3))
		return lua_error(L);
	const int log_wait = absolute_index(L, -3);
	const int log_rejection = absolute_index(L, -2);
	const int movement = absolute_index(L, -1);
	lua_pushliteral(L, "failed");
	lua_setfield(L, result, "action");
	lua_pushvalue(L, failure);
	lua_setfield(L, result, "failure");
	lua_pushvalue(L, rejected);
	lua_setfield(L, result, "rejected");
	lua_pushvalue(L, log_wait);
	lua_setfield(L, result, "log_wait");
	lua_pushvalue(L, log_rejection);
	lua_setfield(L, result, "log_rejection");
	lua_pushvalue(L, movement);
	lua_setfield(L, result, "movement");
	lua_pushvalue(L, quarry_log);
	lua_setfield(L, result, "quarry_log");
	lua_pushvalue(L, quarry_age);
	lua_setfield(L, result, "quarry_age");
	lua_pushvalue(L, quarry_position);
	lua_setfield(L, result, "quarry_position");
	lua_pushvalue(L, result);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_prepare_job_start(lua_State *L)
{
	luaL_checkstack(L, 32, "native worker prepare job start stack");
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && !lua_istable(L, 2)) ||
			(!lua_isnil(L, 3) && !lua_istable(L, 3)) || !lua_istable(L, 4) ||
			!lua_isnumber(L, 5) || !lua_istable(L, 6) || !lua_istable(L, 7) ||
			!lua_isuserdata(L, 8) || !lua_istable(L, 9) || !lua_istable(L, 10) ||
			!lua_isfunction(L, 11))
		return luaL_error(L, "invalid native worker prepare job start arguments");
	const int worker = 1;
	const int village = 2;
	const int resident = 3;
	const int api = 4;
	const int now = 5;
	const int state_cache = 6;
	const int cargo_cache = 7;
	const int retry_context = 8;
	const int brains = 9;
	const int job_models = 10;
	const int eligible = 11;
	if (!call_api(L, api, "resident_inventory_pending_delivery_count",
				{village, resident}, 1))
		return luaL_error(L, "worker pending delivery count callback is unavailable");
	const int cargo_count = absolute_index(L, -1);
	if (!lua_isnumber(L, cargo_count))
		return luaL_error(L, "worker pending delivery count is malformed");
	lua_pushboolean(L, false);
	int material_needed = absolute_index(L, -1);
	if (lua_tonumber(L, cargo_count) > 0) {
		if (lua_istable(L, village))
			lua_getfield(L, village, "jobs");
		else
			lua_pushnil(L);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		const int jobs = absolute_index(L, -1);
		lua_getfield(L, worker, "resident");
		const int resident_id = absolute_index(L, -1);
		lua_getfield(L, worker, "village");
		const int village_id = absolute_index(L, -1);
		lua_pushboolean(L, false);
		const int include_cargo = absolute_index(L, -1);
		if (!call_core(L, "native_mob_worker_job_state_cached",
					{state_cache, jobs, resident, resident_id, now, include_cargo,
							retry_context, village_id},
					1))
			return lua_error(L);
		const int job_state = absolute_index(L, -1);
		if (!lua_istable(L, job_state))
			return luaL_error(L, "native worker build state is unavailable");
		lua_getfield(L, job_state, "dependencies");
		const int dependencies = absolute_index(L, -1);
		lua_getfield(L, job_state, "build_jobs");
		const int build_jobs = absolute_index(L, -1);
		lua_getfield(L, job_state, "build_items");
		const int build_items = absolute_index(L, -1);
		if (!lua_istable(L, dependencies) || !lua_istable(L, build_jobs) ||
				!lua_istable(L, build_items))
			return luaL_error(L, "native worker build state is malformed");
		if (!call_api(
					L, api, "resident_inventory_item_counts", {resident, build_items}, 1))
			return luaL_error(L, "native resident inventory counts are unavailable");
		const int item_counts = absolute_index(L, -1);
		if (!lua_istable(L, item_counts))
			return luaL_error(L, "native resident inventory counts are malformed");
		if (!call_core(L, "native_mob_worker_has_needed_build_material",
					{jobs, dependencies, build_jobs, item_counts, resident_id, eligible},
					2))
			return lua_error(L);
		material_needed = absolute_index(L, -2);
		const int material_error = absolute_index(L, -1);
		if (lua_type(L, material_needed) != LUA_TBOOLEAN) {
			const char *message = lua_tostring(L, material_error);
			return luaL_error(
					L, "%s", message ? message : "native build material selector failed");
		}
	}
	lua_pushboolean(L, false);
	const int force_queue = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_inventory_delivery",
				{worker, village, resident, api, now, cargo_count, material_needed,
						force_queue},
				0))
		return lua_error(L);
	if (!call_core(L, "native_mob_worker_quarry_escape_clearance", {worker, api, now}, 0))
		return lua_error(L);
	if (!call_core(L, "native_mob_worker_village_brain",
				{worker, village, resident, api, brains, job_models, cargo_count,
						cargo_cache},
				6))
		return lua_error(L);
	const int mandatory = absolute_index(L, -6);
	const int neural_brain = absolute_index(L, -5);
	const int brain_ok = absolute_index(L, -4);
	const int activity = absolute_index(L, -3);
	const int proposal = absolute_index(L, -2);
	const int continue_selection = absolute_index(L, -1);
	lua_newtable(L);
	const int result = absolute_index(L, -1);
	auto copy_field = [&](const char *field, int value) {
		lua_pushvalue(L, value);
		lua_setfield(L, result, field);
	};
	copy_field("mandatory", mandatory);
	copy_field("neural_job_brain", neural_brain);
	copy_field("brain_ok", brain_ok);
	copy_field("activity", activity);
	copy_field("proposal", proposal);
	copy_field("continue_job_selection", continue_selection);
	lua_pushvalue(L, cargo_count);
	lua_setfield(L, result, "cargo_count");
	lua_pushvalue(L, material_needed);
	lua_setfield(L, result, "material_needed");
	return 1;
}

int ModApiFmMob::l_native_mob_worker_arrival_step(lua_State *L)
{
	luaL_checkstack(L, 36, "native worker arrival step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_isfunction(L, 5) || !lua_isnumber(L, 6) ||
			!lua_isfunction(L, 7) || !lua_isfunction(L, 8) || !lua_istable(L, 9))
		return luaL_error(L, "invalid native worker arrival step arguments");
	const int worker = 1;
	const int travel = 2;
	const int api = 3;
	const int handlers = 4;
	const int copy_function = 5;
	const int now = 6;
	const int postpone = 7;
	const int record_failure = 8;
	const int cargo_cache = 9;
	if (!push_core_function(L, "native_mob_execution_step"))
		return luaL_error(L, "native worker execution step is unavailable");
	lua_pop(L, 1);
	lua_pushnil(L);
	int execution_receipt = absolute_index(L, -1);
	lua_getfield(L, travel, "village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, travel, "resident");
	const int resident = absolute_index(L, -1);
	lua_getfield(L, travel, "job");
	lua_getfield(L, -1, "id");
	lua_remove(L, -2);
	const int job_id = absolute_index(L, -1);
	lua_getfield(L, travel, "token");
	const int token = absolute_index(L, -1);
	lua_pushliteral(L, "arrived");
	const int status = absolute_index(L, -1);
	if (!call_core(L, "native_mob_execution_step",
				{village, resident, job_id, token, now, status}, 2))
		return luaL_error(L, "native worker execution step failed");
	const int action = absolute_index(L, -2);
	const int next_receipt = absolute_index(L, -1);
	const bool has_action = !lua_isnil(L, action);
	const bool action_is_work = lua_type(L, action) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, action)) == "work";
	if (has_action && !action_is_work) {
		if (!call_function(L, postpone,
					{travel,
							[&]() {
								lua_pushboolean(L, true);
								return absolute_index(L, -1);
							}()},
					1))
			return lua_error(L);
		const bool should_record = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!call_api(L, api, "end_travel",
					{travel,
							[&]() {
								lua_pushboolean(L, false);
								return absolute_index(L, -1);
							}()},
					1))
			return luaL_error(L, "worker end_travel callback is unavailable");
		const bool released = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (released && should_record && !call_function(L, record_failure, {travel}, 0))
			return lua_error(L);
		lua_pushnil(L);
		lua_setfield(L, worker, "travel");
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushliteral(L, "released");
		lua_setfield(L, result, "action");
		return 1;
	}
	if (action_is_work)
		execution_receipt = next_receipt;
	else
		execution_receipt = absolute_index(L, execution_receipt);
	lua_getfield(L, cargo_cache, "checked");
	const bool checked = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushboolean(L, checked);
	const int cargo_checked = absolute_index(L, -1);
	lua_getfield(L, cargo_cache, "needed");
	const bool needed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushboolean(L, needed);
	const int cargo_needed = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_arrival_preempt",
				{worker, travel, api, cargo_checked, cargo_needed}, 2))
		return lua_error(L);
	const int preempt_kind = absolute_index(L, -2);
	const int preempt_reason = absolute_index(L, -1);
	if (lua_toboolean(L, preempt_kind)) {
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushliteral(L, "preempted");
		lua_setfield(L, result, "action");
		lua_pushvalue(L, preempt_kind);
		lua_setfield(L, result, "preempt_kind");
		lua_pushvalue(L, preempt_reason);
		lua_setfield(L, result, "preempt_reason");
		return 1;
	}
	if (!call_core(L, "native_mob_worker_validate_target",
				{worker, travel, api, postpone, record_failure}, 1))
		return lua_error(L);
	if (lua_toboolean(L, -1)) {
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushliteral(L, "target_invalid");
		lua_setfield(L, result, "action");
		return 1;
	}
	if (!call_core(L, "native_mob_worker_execute_handler",
				{worker, travel, handlers, copy_function, api, execution_receipt, now},
				3))
		return lua_error(L);
	const int handler_ok = absolute_index(L, -3);
	const int handler_result = absolute_index(L, -2);
	const int execution_result = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_finish_arrived",
				{worker, travel, handler_ok, handler_result, execution_receipt,
						execution_result, api, postpone, record_failure},
				4))
		return lua_error(L);
	const int execution_wait = absolute_index(L, -4);
	const int reconciled = absolute_index(L, -3);
	const int completion_error = absolute_index(L, -2);
	const int release_error = absolute_index(L, -1);
	lua_newtable(L);
	const int result = absolute_index(L, -1);
	const char *action_name = lua_toboolean(L, execution_wait) ? "wait"
							  : lua_toboolean(L, reconciled)   ? "reconciled"
															   : "finished";
	lua_pushstring(L, action_name);
	lua_setfield(L, result, "action");
	lua_pushvalue(L, handler_ok);
	lua_setfield(L, result, "handler_ok");
	lua_pushvalue(L, handler_result);
	lua_setfield(L, result, "handler_result");
	lua_pushvalue(L, completion_error);
	lua_setfield(L, result, "completion_error");
	lua_pushvalue(L, release_error);
	lua_setfield(L, result, "release_error");
	return 1;
}

int ModApiFmMob::l_native_mob_worker_movement_step(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker movement step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_istable(L, 4) || !lua_isfunction(L, 5) || !lua_isfunction(L, 6) ||
			!lua_isuserdata(L, 7) || !lua_istable(L, 8) || !lua_isfunction(L, 9) ||
			!lua_istable(L, 10))
		return luaL_error(L, "invalid native worker movement step arguments");
	const int worker = 1;
	const int travel = 2;
	const int now = 3;
	const int api = 4;
	const int postpone = 5;
	const int record_failure = 6;
	const int retry_context = 7;
	const int handlers = 8;
	const int copy_function = 9;
	const int cargo_cache = 10;
	if (!call_core(L, "native_mob_worker_travel_poll",
				{worker, travel, now, api, postpone, record_failure, retry_context}, 1))
		return lua_error(L);
	const int poll = absolute_index(L, -1);
	if (!lua_istable(L, poll))
		return luaL_error(L, "native worker travel poll is malformed");
	lua_getfield(L, poll, "action");
	const bool arrived = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "arrived";
	lua_pop(L, 1);
	int arrival = 0;
	if (arrived) {
		if (!call_core(L, "native_mob_worker_arrival_step",
					{worker, travel, api, handlers, copy_function, now, postpone,
							record_failure, cargo_cache},
					1))
			return lua_error(L);
		arrival = absolute_index(L, -1);
		if (!lua_istable(L, arrival))
			return luaL_error(L, "native worker arrival step is malformed");
	}
	lua_newtable(L);
	const int result = absolute_index(L, -1);
	lua_pushvalue(L, poll);
	lua_setfield(L, result, "poll");
	lua_pushvalue(L, travel);
	lua_setfield(L, result, "travel");
	if (arrived) {
		lua_pushvalue(L, arrival);
		lua_setfield(L, result, "arrival");
	}
	return 1;
}

int ModApiFmMob::l_native_mob_worker_runtime_step(lua_State *L)
{
	luaL_checkstack(L, 36, "native worker runtime step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isfunction(L, 4) || !lua_isfunction(L, 5) || !lua_isfunction(L, 6) ||
			!lua_isfunction(L, 7) || !lua_isfunction(L, 8) || !lua_isuserdata(L, 9) ||
			!lua_isfunction(L, 10) || !lua_istable(L, 11) || !lua_istable(L, 12) ||
			!lua_istable(L, 13)) {
		std::string message = "invalid native worker runtime step arguments top=" +
							  std::to_string(lua_gettop(L));
		for (int i = 1; i <= 13; ++i) {
			const char *name = lua_typename(L, lua_type(L, i));
			message += " " + std::to_string(i) + "=" + (name ? name : "none");
		}
		return luaL_error(L, "%s", message.c_str());
	}
	const int worker = 1;
	const int api = 2;
	const int now = 3;
	const int position = 4;
	const int same_position = 5;
	const int copy_function = 6;
	const int postpone = 7;
	const int record_failure = 8;
	const int retry_context = 9;
	const int queue_path_repair = 10;
	const int handlers = 11;
	const int brains = 12;
	const int job_models = 13;
	if (!call_core(L, "native_mob_worker_preflight",
				{worker, api, now, position, same_position, copy_function, postpone,
						record_failure, retry_context, queue_path_repair},
				1))
		return lua_error(L);
	const int preflight = absolute_index(L, -1);
	if (!lua_istable(L, preflight))
		return luaL_error(L, "native worker preflight is malformed");
	lua_newtable(L);
	const int result = absolute_index(L, -1);
	auto finish = [&]() {
		log_native_worker_runtime_result(L, worker, result);
		lua_pushvalue(L, result);
		return 1;
	};
	lua_pushvalue(L, preflight);
	lua_setfield(L, result, "preflight");
	lua_getfield(L, preflight, "action");
	const bool continue_step = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "continue";
	lua_pop(L, 1);
	if (!continue_step)
		return finish();
	lua_newtable(L);
	const int cargo_cache = absolute_index(L, -1);
	lua_newtable(L);
	const int state_cache = absolute_index(L, -1);
	lua_newtable(L);
	const int build_cache = absolute_index(L, -1);
	lua_newtable(L);
	const int gather_cache = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_job_state_callback",
				{state_cache, worker, now, retry_context}, 1))
		return lua_error(L);
	const int state_callback = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_eligibility_callback",
				{worker, api, state_cache, retry_context, now, cargo_cache, handlers,
						build_cache, gather_cache},
				1))
		return lua_error(L);
	const int eligible = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_cargo_guard",
				{worker, api, state_callback, eligible, now}, 5))
		return lua_error(L);
	const int repair_event = absolute_index(L, -5);
	const int repair_value = absolute_index(L, -4);
	const int cargo_event = absolute_index(L, -3);
	const int carried = absolute_index(L, -2);
	const int cargo_reason = absolute_index(L, -1);
	lua_newtable(L);
	const int cargo = absolute_index(L, -1);
	auto set_cargo = [&](const char *name, int value) {
		lua_pushvalue(L, value);
		lua_setfield(L, cargo, name);
	};
	set_cargo("repair_event", repair_event);
	set_cargo("repair_value", repair_value);
	set_cargo("event", cargo_event);
	set_cargo("carried", carried);
	set_cargo("reason", cargo_reason);
	lua_setfield(L, result, "cargo");
	if (!call_core(L, "native_mob_worker_preemption_step",
				{worker, api, eligible, now, retry_context}, 1))
		return lua_error(L);
	const bool preempted = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushboolean(L, preempted);
	lua_setfield(L, result, "preempted");
	if (preempted) {
		return finish();
	}
	lua_getfield(L, worker, "travel");
	const bool traveling = !lua_isnil(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!traveling) {
		if (!call_core(L, "native_mob_worker_idle_start",
					{worker, api, now, state_cache, cargo_cache, retry_context, brains,
							job_models, eligible, postpone, record_failure},
					1))
			return lua_error(L);
		const int idle = absolute_index(L, -1);
		lua_pushvalue(L, idle);
		lua_setfield(L, result, "idle");
		lua_getfield(L, idle, "action");
		const bool brain_skip = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "brain_skip";
		lua_pop(L, 1);
		if (brain_skip) {
			return finish();
		}
		lua_getfield(L, idle, "start_result");
		const int start_result = absolute_index(L, -1);
		lua_getfield(L, start_result, "action");
		const bool started = lua_type(L, -1) == LUA_TSTRING &&
							 std::string_view(lua_tostring(L, -1)) == "started";
		lua_pop(L, 1);
		if (!started) {
			return finish();
		}
	}
	lua_getfield(L, worker, "travel");
	const int travel = absolute_index(L, -1);
	if (!lua_istable(L, travel))
		return luaL_error(L, "native worker runtime step has no travel state");
	if (!call_core(L, "native_mob_worker_movement_step",
				{worker, travel, now, api, postpone, record_failure, retry_context,
						handlers, copy_function, cargo_cache},
				1))
		return lua_error(L);
	lua_setfield(L, result, "movement");
	return finish();
}

int ModApiFmMob::l_native_mob_worker_eligibility_callback(lua_State *L)
{
	luaL_checkstack(L, 12, "native worker eligibility callback setup stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isuserdata(L, 4) || !lua_isnumber(L, 5) || !lua_istable(L, 6) ||
			!lua_istable(L, 7) || !lua_istable(L, 8) || !lua_istable(L, 9))
		return luaL_error(L, "invalid native worker eligibility callback arguments");
	for (int index = 1; index <= 9; ++index)
		lua_pushvalue(L, index);
	lua_pushcclosure(L, native_worker_eligibility_dispatch, 9);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_job_state_callback(lua_State *L)
{
	luaL_checkstack(L, 8, "native worker job state callback setup stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isuserdata(L, 4))
		return luaL_error(L, "invalid native worker job state callback setup arguments");
	for (int index = 1; index <= 4; ++index)
		lua_pushvalue(L, index);
	lua_pushcclosure(L, native_worker_job_state_dispatch, 4);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_cargo_guard(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker cargo guard stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isfunction(L, 3) ||
			!lua_isfunction(L, 4) || !lua_isnumber(L, 5))
		return luaL_error(L, "invalid native worker cargo guard arguments");
	const int worker = 1;
	const int api = 2;
	const int state_callback = 3;
	const int eligible = 4;
	const int now = 5;
	lua_getfield(L, worker, "travel");
	const bool traveling = !lua_isnil(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, worker, "cargo_delivery_retry_at");
	const double retry_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (traveling || lua_tonumber(L, now) < retry_at) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, api, "get");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "worker village lookup callback is unavailable");
	lua_getfield(L, worker, "village");
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, worker, "resident");
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		lua_pushnil(L);
		return 1;
	}
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool transferring = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	const bool has_cargo =
			lua_type(L, -1) == LUA_TSTRING && lua_tostring(L, -1)[0] != '\0';
	lua_pop(L, 1);
	if (transferring || !has_cargo) {
		lua_pop(L, 2);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, village, "jobs");
	if (!lua_istable(L, -1))
		lua_newtable(L);
	const int jobs = absolute_index(L, -1);
	lua_pushvalue(L, state_callback);
	lua_pushvalue(L, jobs);
	lua_pushvalue(L, resident);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 3, 6, 0) != 0)
		return lua_error(L);
	const int state = absolute_index(L, -6);
	const int cargo_state = absolute_index(L, -5);
	const int cargo_jobs = absolute_index(L, -2);
	if (!lua_istable(L, state) || !lua_istable(L, cargo_state) ||
			!lua_istable(L, cargo_jobs))
		return luaL_error(L, "native worker cargo state is unavailable");
	lua_getfield(L, worker, "resident");
	const int resident_id = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_has_usable_cargo_job",
				{jobs, state, cargo_state, cargo_jobs, resident_id, eligible}, 2))
		return lua_error(L);
	const int selector_ok = absolute_index(L, -2);
	const int selector_error = absolute_index(L, -1);
	if (lua_isnil(L, selector_ok)) {
		lua_pushvalue(L, selector_error);
		return lua_error(L);
	}
	const int usable = selector_ok;
	if (!lua_isboolean(L, usable))
		return luaL_error(L, "native cargo job selector failed");
	if (!call_core(L, "native_mob_worker_carried_cargo",
				{worker, village, resident, now, usable, api}, 5))
		return lua_error(L);
	return 5;
}

int ModApiFmMob::l_native_mob_worker_preemption_step(lua_State *L)
{
	luaL_checkstack(L, 12, "native worker preemption step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isfunction(L, 3) ||
			!lua_isnumber(L, 4) || !lua_isuserdata(L, 5))
		return luaL_error(L, "invalid native worker preemption step arguments");
	const int worker = 1;
	const int api = 2;
	const int eligible = 3;
	const int now = 4;
	const int retry_context = 5;
	lua_getfield(L, worker, "travel");
	const int travel = absolute_index(L, -1);
	if (!call_core(
				L, "native_mob_worker_preemption_check", {worker, api, eligible, now}, 2))
		return lua_error(L);
	const bool preempt = lua_toboolean(L, -2) != 0;
	const int reason = absolute_index(L, -1);
	if (preempt && !call_core(L, "native_mob_worker_preempt_cleanup",
						   {worker, travel, reason, api, retry_context, now}, 1))
		return lua_error(L);
	if (preempt)
		lua_pop(L, 3);
	else
		lua_pop(L, 2);
	lua_pushboolean(L, preempt);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_idle_start(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker idle start stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_isuserdata(L, 6) ||
			!lua_istable(L, 7) || !lua_istable(L, 8) || !lua_isfunction(L, 9) ||
			!lua_isfunction(L, 10) || !lua_isfunction(L, 11))
		return luaL_error(L, "invalid native worker idle start arguments");
	const int worker = 1;
	const int api = 2;
	const int now = 3;
	const int state_cache = 4;
	const int cargo_cache = 5;
	const int retry_context = 6;
	const int brains = 7;
	const int job_models = 8;
	const int eligible = 9;
	const int postpone = 10;
	const int record_failure = 11;
	lua_getfield(L, worker, "village");
	const int village_id = absolute_index(L, -1);
	if (!call_api(L, api, "get", {village_id}, 1))
		return luaL_error(L, "worker village lookup callback is unavailable");
	const int village = absolute_index(L, -1);
	if (lua_istable(L, village)) {
		lua_getfield(L, village, "residents");
		if (lua_istable(L, -1)) {
			lua_getfield(L, worker, "resident");
			lua_gettable(L, -2);
			lua_remove(L, -2);
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	} else {
		lua_pushnil(L);
	}
	const int resident = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_prepare_job_start",
				{worker, village, resident, api, now, state_cache, cargo_cache,
						retry_context, brains, job_models, eligible},
				1))
		return lua_error(L);
	const int preparation = absolute_index(L, -1);
	if (!lua_istable(L, preparation))
		return luaL_error(L, "native worker job preparation is malformed");
	lua_getfield(L, preparation, "cargo_count");
	const int cargo_count = absolute_index(L, -1);
	lua_getfield(L, preparation, "material_needed");
	const int material_needed = absolute_index(L, -1);
	lua_getfield(L, preparation, "brain_ok");
	const int brain_ok = absolute_index(L, -1);
	lua_getfield(L, preparation, "continue_job_selection");
	const bool skip_selection =
			lua_toboolean(L, brain_ok) && lua_isboolean(L, -1) && !lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!lua_isnumber(L, cargo_count) || !lua_isboolean(L, material_needed))
		return luaL_error(L, "native worker job preparation is malformed");
	int start_result = 0;
	if (!skip_selection) {
		lua_getfield(L, preparation, "neural_job_brain");
		const int brain = absolute_index(L, -1);
		if (!call_core(L, "native_mob_worker_start_travel",
					{worker, village, resident, api, now, cargo_count, material_needed,
							eligible, brain, postpone, record_failure},
					1))
			return lua_error(L);
		start_result = absolute_index(L, -1);
		if (!lua_istable(L, start_result))
			return luaL_error(L, "native worker start travel result is malformed");
	}
	lua_newtable(L);
	const int result = absolute_index(L, -1);
	lua_pushvalue(L, village);
	lua_setfield(L, result, "village");
	lua_pushvalue(L, resident);
	lua_setfield(L, result, "resident");
	lua_pushvalue(L, preparation);
	lua_setfield(L, result, "preparation");
	if (skip_selection) {
		lua_pushliteral(L, "brain_skip");
		lua_setfield(L, result, "action");
	} else {
		lua_pushliteral(L, "start");
		lua_setfield(L, result, "action");
		lua_pushvalue(L, start_result);
		lua_setfield(L, result, "start_result");
	}
	return 1;
}

int ModApiFmMob::l_native_mob_worker_preflight(lua_State *L)
{
	luaL_checkstack(L, 36, "native worker preflight stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isfunction(L, 4) || !lua_isfunction(L, 5) || !lua_isfunction(L, 6) ||
			!lua_isfunction(L, 7) || !lua_isfunction(L, 8) || !lua_isuserdata(L, 9) ||
			!lua_isfunction(L, 10))
		return luaL_error(L, "invalid native worker preflight arguments");
	const int worker = 1;
	const int api = 2;
	const int now = 3;
	const int position = 4;
	const int same_position = 5;
	const int copy_function = 6;
	const int postpone = 7;
	const int record_failure = 8;
	const int retry_context = 9;
	const int queue_path_repair = 10;
	const double game_time = current_game_time(L);
	lua_pushnumber(L, game_time);
	const int game_time_index = absolute_index(L, -1);
	if (!call_core(L, "native_village_survival_worker_step",
				{worker, api, now, game_time_index}, 1))
		return lua_error(L);
	const int survival_step = absolute_index(L, -1);
	if (!lua_istable(L, survival_step))
		return luaL_error(L, "native survival worker step returned invalid state");
	log_native_survival_result(L, worker, survival_step);
	lua_getfield(L, survival_step, "handled");
	const bool survival_handled = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (survival_handled) {
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushliteral(L, "handled");
		lua_setfield(L, result, "action");
		return 1;
	}
	lua_pop(L, 2);
	if (!call_core(L, "native_mob_worker_gallery_retreat_step",
				{worker, api, now, position, same_position, copy_function}, 2))
		return lua_error(L);
	const int gallery_active = absolute_index(L, -2);
	const int invalid_gallery = absolute_index(L, -1);
	const bool gallery_handled = lua_toboolean(L, gallery_active) != 0;
	if (gallery_handled) {
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushliteral(L, "handled");
		lua_setfield(L, result, "action");
		lua_pushvalue(L, invalid_gallery);
		lua_setfield(L, result, "invalid_gallery_retreat");
		return 1;
	}
	if (!call_core(L, "native_mob_worker_recovery_step",
				{worker, api, now, postpone, record_failure, retry_context,
						queue_path_repair},
				7))
		return lua_error(L);
	const int recovery_stop = absolute_index(L, -7);
	const int recovered_travel = absolute_index(L, -6);
	const int recovery_reason = absolute_index(L, -5);
	const int recovery_outcome = absolute_index(L, -4);
	const int retry_delay = absolute_index(L, -3);
	const int reached_limit = absolute_index(L, -2);
	const int recovery_attempts = absolute_index(L, -1);
	const bool stop_for_recovery = lua_toboolean(L, recovery_stop) != 0;
	if (stop_for_recovery) {
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushliteral(L, "recovery");
		lua_setfield(L, result, "action");
		auto copy_field = [&](const char *field, int value) {
			lua_pushvalue(L, value);
			lua_setfield(L, result, field);
		};
		copy_field("recovered_travel", recovered_travel);
		copy_field("recovery_reason", recovery_reason);
		copy_field("recovery_outcome", recovery_outcome);
		copy_field("retry_delay", retry_delay);
		copy_field("reached_limit", reached_limit);
		copy_field("recovery_attempts", recovery_attempts);
		copy_field("invalid_gallery_retreat", invalid_gallery);
		return 1;
	}
	const int before_defense_state = lua_gettop(L);
	push_defense_runtime_state(L);
	const int defense_state = absolute_index(L, -1);
	lua_getfield(L, defense_state, "sightings");
	const int sightings = absolute_index(L, -1);
	lua_getfield(L, defense_state, "attacks");
	const int attacks = absolute_index(L, -1);
	lua_getfield(L, defense_state, "alarm_save_warnings");
	const int alarm_warnings = absolute_index(L, -1);
	const int before_defense = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_defense_step);
	lua_pushvalue(L, worker);
	lua_pushvalue(L, sightings);
	lua_pushvalue(L, attacks);
	lua_pushvalue(L, alarm_warnings);
	lua_pushvalue(L, now);
	if (lua_pcall(L, 5, 3, 0) != 0)
		return lua_error(L);
	const bool defense_handled = lua_toboolean(L, before_defense + 1) != 0;
	const bool alarm_warning = lua_toboolean(L, before_defense + 2) != 0;
	const bool clear_warning = lua_toboolean(L, before_defense + 3) != 0;
	lua_settop(L, before_defense_state);
	if (alarm_warning)
		log_defense_storage_warning(L, worker, false);
	if (clear_warning)
		log_defense_storage_warning(L, worker, true);
	if (defense_handled) {
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushliteral(L, "handled");
		lua_setfield(L, result, "action");
		lua_pushvalue(L, invalid_gallery);
		lua_setfield(L, result, "invalid_gallery_retreat");
		return 1;
	}
	lua_getfield(L, worker, "pause_until");
	const bool paused = lua_tonumber(L, -1) > lua_tonumber(L, now);
	lua_pop(L, 1);
	if (paused) {
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushliteral(L, "handled");
		lua_setfield(L, result, "action");
		lua_pushvalue(L, invalid_gallery);
		lua_setfield(L, result, "invalid_gallery_retreat");
		return 1;
	}
	push_guard_patrol_states(L);
	const int patrol_states = absolute_index(L, -1);
	lua_pushcfunction(L, l_native_mob_guard_patrol_step);
	lua_pushvalue(L, worker);
	lua_pushvalue(L, api);
	lua_pushvalue(L, patrol_states);
	lua_pushvalue(L, now);
	if (lua_pcall(L, 4, 1, 0) != 0)
		return lua_error(L);
	const bool patrol_handled = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (patrol_handled) {
		lua_newtable(L);
		const int result = absolute_index(L, -1);
		lua_pushliteral(L, "handled");
		lua_setfield(L, result, "action");
		lua_pushvalue(L, invalid_gallery);
		lua_setfield(L, result, "invalid_gallery_retreat");
		return 1;
	}
	lua_newtable(L);
	const int result = absolute_index(L, -1);
	lua_pushliteral(L, "continue");
	lua_setfield(L, result, "action");
	lua_pushvalue(L, invalid_gallery);
	lua_setfield(L, result, "invalid_gallery_retreat");
	return 1;
}
