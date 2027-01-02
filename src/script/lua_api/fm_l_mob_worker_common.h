#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace
{
int absolute_index(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

bool call_core(lua_State *L, const char *name, std::initializer_list<int> arguments,
		int result_count);
bool push_core_function(lua_State *L, const char *name);

bool call_function(lua_State *L, int function, std::initializer_list<int> arguments,
		int result_count)
{
	function = absolute_index(L, function);
	lua_pushvalue(L, function);
	for (int argument : arguments)
		lua_pushvalue(L, absolute_index(L, argument));
	return lua_pcall(L, static_cast<int>(arguments.size()), result_count, 0) == 0;
}

void push_weak_key_table(lua_State *L)
{
	lua_newtable(L);
	lua_newtable(L);
	lua_pushliteral(L, "k");
	lua_setfield(L, -2, "__mode");
	lua_setmetatable(L, -2);
}

void push_defense_runtime_state(lua_State *L)
{
	constexpr const char *registry_key = "freeminer_native_defense_runtime_state";
	lua_getfield(L, LUA_REGISTRYINDEX, registry_key);
	if (lua_istable(L, -1))
		return;
	lua_pop(L, 1);
	lua_newtable(L);
	lua_newtable(L);
	lua_setfield(L, -2, "sightings");
	push_weak_key_table(L);
	lua_setfield(L, -2, "attacks");
	lua_newtable(L);
	lua_setfield(L, -2, "alarm_save_warnings");
	lua_pushvalue(L, -1);
	lua_setfield(L, LUA_REGISTRYINDEX, registry_key);
}

std::string worker_step_field_text(lua_State *L, int table, const char *field)
{
	table = absolute_index(L, table);
	if (!lua_istable(L, table))
		return "nil";
	lua_getfield(L, table, field);
	const char *text = lua_tostring(L, -1);
	const std::string value = text ? text : "nil";
	lua_pop(L, 1);
	return value;
}

void log_worker_step_event(lua_State *L, const char *level, const std::string &message)
{
	const int base = lua_gettop(L);
	lua_pushstring(L, level);
	lua_pushlstring(L, message.data(), message.size());
	call_core(L, "log", {base + 1, base + 2}, 0);
	lua_settop(L, base);
}

bool worker_step_field_bool(lua_State *L, int table, const char *field)
{
	table = absolute_index(L, table);
	if (!lua_istable(L, table))
		return false;
	lua_getfield(L, table, field);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

int worker_step_table_field(lua_State *L, int table, const char *field)
{
	table = absolute_index(L, table);
	lua_getfield(L, table, field);
	if (lua_istable(L, -1))
		return absolute_index(L, -1);
	lua_pop(L, 1);
	return 0;
}

void log_native_worker_runtime_result(lua_State *L, int worker, int result)
{
	const int base = lua_gettop(L);
	worker = absolute_index(L, worker);
	result = absolute_index(L, result);
	const std::string village = worker_step_field_text(L, worker, "village");
	const std::string resident = worker_step_field_text(L, worker, "resident");
	const int preflight = worker_step_table_field(L, result, "preflight");
	if (preflight) {
		if (worker_step_field_bool(L, preflight, "invalid_gallery_retreat"))
			log_worker_step_event(L, "warning",
					"[fm_villagers] invalid gallery retreat retained resident=" +
							resident);
		const std::string action = worker_step_field_text(L, preflight, "action");
		if (action == "recovery") {
			const int recovered =
					worker_step_table_field(L, preflight, "recovered_travel");
			const int job = recovered ? worker_step_table_field(L, recovered, "job") : 0;
			if (worker_step_field_text(L, preflight, "recovery_outcome") == "released") {
				log_worker_step_event(L, "action",
						"[fm_villagers] event=job_recovery_release village=" +
								worker_step_field_text(L, recovered, "village") +
								" resident=" +
								worker_step_field_text(L, recovered, "resident") +
								" job=" + worker_step_field_text(L, job, "id") +
								" kind=" + worker_step_field_text(L, job, "kind") +
								" reason=" +
								worker_step_field_text(L, preflight, "recovery_reason") +
								" retry_seconds=" +
								worker_step_field_text(L, preflight, "retry_delay"));
			} else if (worker_step_field_bool(L, preflight, "reached_limit")) {
				log_worker_step_event(L, "action",
						"[fm_villagers] event=job_recovery_release village=" +
								worker_step_field_text(L, recovered, "village") +
								" resident=" +
								worker_step_field_text(L, recovered, "resident") +
								" job=" + worker_step_field_text(L, job, "id") +
								" kind=" + worker_step_field_text(L, job, "kind") +
								" attempts=" +
								worker_step_field_text(
										L, preflight, "recovery_attempts"));
			}
		}
	}
	const int cargo = worker_step_table_field(L, result, "cargo");
	if (cargo) {
		const std::string repair = worker_step_field_text(L, cargo, "repair_event");
		const std::string repair_value = worker_step_field_text(L, cargo, "repair_value");
		if (repair == "failed")
			log_worker_step_event(L, "error",
					"[fm_villagers] stockpile access repair failed village=" + village +
							" resident=" + resident + ": " + repair_value);
		else if (repair == "planned")
			log_worker_step_event(L, "action",
					"[fm_villagers] event=stockpile_access_repair_planned village=" +
							village + " resident=" + resident + " job=" + repair_value);
		else if (repair == "unavailable")
			log_worker_step_event(L, "action",
					"[fm_villagers] event=stockpile_access_repair_unavailable village=" +
							village + " resident=" + resident +
							" reason=" + repair_value);
		const std::string event = worker_step_field_text(L, cargo, "event");
		const std::string carried = worker_step_field_text(L, cargo, "carried");
		const std::string reason = worker_step_field_text(L, cargo, "reason");
		if (event == "cargo_stowed_for_work")
			log_worker_step_event(L, "action",
					"[fm_villagers] event=cargo_stowed_for_work village=" + village +
							" resident=" + resident + " carried=" + carried +
							" reason=" + reason);
		else if (event == "cargo_inventory_delivery_upgrade_failed")
			log_worker_step_event(L, "warning",
					"[fm_villagers] event=cargo_inventory_delivery_upgrade_failed village=" +
							village + " resident=" + resident + " reason=" + reason);
		else if (event == "cargo_delivery_blocked")
			log_worker_step_event(L, "action",
					"[fm_villagers] event=cargo_delivery_blocked village=" + village +
							" resident=" + resident + " carried=" + carried +
							" reason=" + reason);
	}
	const int idle = worker_step_table_field(L, result, "idle");
	if (idle) {
		const int preparation = worker_step_table_field(L, idle, "preparation");
		if (preparation && worker_step_field_bool(L, preparation, "brain_ok") &&
				worker_step_field_text(L, preparation, "proposal") != "nil")
			log_worker_step_event(L, "action",
					"[fm_villagers] event=brain_activity village=" + village +
							" resident=" + resident + " selected=" +
							worker_step_field_text(L, preparation, "activity") +
							" proposed=" +
							worker_step_field_text(L, preparation, "proposal"));
		const int start = worker_step_table_field(L, idle, "start_result");
		if (start && worker_step_field_text(L, start, "action") == "failed")
			log_worker_step_event(L, "action",
					"[fm_villagers] event=job_start_failed village=" + village +
							" resident=" + resident +
							" reason=" + worker_step_field_text(L, start, "failure"));
	}
	const int movement = worker_step_table_field(L, result, "movement");
	if (movement) {
		const int poll = worker_step_table_field(L, movement, "poll");
		const int travel = worker_step_table_field(L, movement, "travel");
		const int job = travel ? worker_step_table_field(L, travel, "job") : 0;
		if (poll && worker_step_field_bool(L, poll, "unlinked_clearance"))
			log_worker_step_event(L, "action",
					"[fm_villagers] event=stuck_path_cut_unlinked village=" + village +
							" resident=" + resident +
							" failed_job=" + worker_step_field_text(L, job, "id") +
							" clear_job=" + worker_step_field_text(L, poll, "clear_job"));
		if (poll && worker_step_field_text(L, poll, "action") == "failed")
			log_worker_step_event(L, "action",
					"[fm_villagers] event=job_travel_failed village=" + village +
							" resident=" + resident +
							" job=" + worker_step_field_text(L, job, "id") +
							" kind=" + worker_step_field_text(L, job, "kind") +
							" status=" + worker_step_field_text(L, poll, "status") +
							" released=" + worker_step_field_text(L, poll, "released") +
							" retry_seconds=" +
							worker_step_field_text(L, poll, "route_delay"));
		const int arrival = worker_step_table_field(L, movement, "arrival");
		if (arrival && worker_step_field_text(L, arrival, "action") == "preempted")
			log_worker_step_event(L, "action",
					"[fm_villagers] event=job_preempted village=" + village +
							" resident=" + resident +
							" job=" + worker_step_field_text(L, job, "id") + " kind=" +
							worker_step_field_text(L, arrival, "preempt_kind") +
							" reason=" +
							worker_step_field_text(L, arrival, "preempt_reason"));
		const std::string arrival_action =
				arrival ? worker_step_field_text(L, arrival, "action") : "";
		if (arrival &&
				(arrival_action == "finished" || arrival_action == "wait" ||
						arrival_action == "reconciled") &&
				!worker_step_field_bool(L, arrival, "handler_ok"))
			log_worker_step_event(L, "error",
					"[freeminer_villagers] job handler failed village=" + village +
							" resident=" + resident +
							" job=" + worker_step_field_text(L, job, "id") +
							" kind=" + worker_step_field_text(L, job, "kind") + ": " +
							worker_step_field_text(L, arrival, "handler_result"));
		if (arrival &&
				(arrival_action == "target_invalid" || arrival_action == "released"))
			log_worker_step_event(L, "action",
					"[fm_villagers] event=job_arrival_" + arrival_action +
							" village=" + village + " resident=" + resident +
							" job=" + worker_step_field_text(L, job, "id") +
							" kind=" + worker_step_field_text(L, job, "kind"));
		if (arrival && worker_step_field_text(L, arrival, "action") == "reconciled")
			log_worker_step_event(L, "warning",
					"[fm_villagers] event=worker_completion_reconciled village=" +
							village + " resident=" + resident + " job=" +
							worker_step_field_text(L, job, "id") + " completion_error=" +
							worker_step_field_text(L, arrival, "completion_error") +
							" release_error=" +
							worker_step_field_text(L, arrival, "release_error"));
	}
	lua_settop(L, base);
}

void log_native_survival_result(lua_State *L, int worker, int step)
{
	worker = absolute_index(L, worker);
	step = absolute_index(L, step);
	const std::string village = worker_step_field_text(L, worker, "village");
	const std::string resident = worker_step_field_text(L, worker, "resident");
	lua_getfield(L, step, "forage_done");
	const bool forage_done = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (forage_done) {
		const std::string event = worker_step_field_text(L, step, "forage_event");
		const std::string reason = worker_step_field_text(L, step, "forage_reason");
		if (event == "failed") {
			log_worker_step_event(L, "warning",
					"[fm_villagers] survival forage fallback failed village=" + village +
							" resident=" + resident + ": " + reason);
		} else if (event == "planned") {
			log_worker_step_event(L, "action",
					"[fm_villagers] event=survival_forage_fallback village=" + village +
							" resident=" + resident + " result=planned");
		} else if (event == "unavailable") {
			log_worker_step_event(L, "action",
					"[fm_villagers] event=survival_forage_fallback village=" + village +
							" resident=" + resident +
							" result=unavailable reason=" + reason);
		}
	}
	lua_getfield(L, step, "decision_error_log");
	const bool decision_error = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (decision_error)
		log_worker_step_event(L, "warning",
				"[fm_villagers] native survival decision failed: " +
						worker_step_field_text(L, step, "decision_error"));
	const std::string interrupt_action =
			worker_step_field_text(L, step, "interrupt_action");
	if (interrupt_action != "nil")
		log_worker_step_event(L, "action",
				"[fm_villagers] event=survival_interrupt village=" + village +
						" resident=" + resident + " action=" + interrupt_action +
						" reason=" + worker_step_field_text(L, step, "interrupt_reason"));
}

double current_game_time(lua_State *L)
{
	const int base = lua_gettop(L);
	if (push_core_function(L, "get_gametime")) {
		if (lua_pcall(L, 0, 1, 0) == 0 && lua_isnumber(L, -1)) {
			const double value = lua_tonumber(L, -1);
			lua_settop(L, base);
			return value;
		}
		lua_settop(L, base);
	}
	lua_getglobal(L, "os");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "time");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1) && lua_pcall(L, 0, 1, 0) == 0 && lua_isnumber(L, -1)) {
			const double value = lua_tonumber(L, -1);
			lua_settop(L, base);
			return value;
		}
	}
	lua_settop(L, base);
	return 0.0;
}

void log_defense_storage_warning(lua_State *L, int worker, bool clear_warning)
{
	const int base = lua_gettop(L);
	worker = absolute_index(L, worker);
	lua_getfield(L, worker, "village");
	const char *village = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "?";
	lua_pushliteral(L, "error");
	lua_pushfstring(L,
			clear_warning
					? "[freeminer_villagers] could not clear village alarm for %s"
					: "[freeminer_villagers] could not persist village alarm for %s",
			village);
	if (!call_core(L, "log", {base + 2, base + 3}, 0))
		lua_settop(L, base);
	else
		lua_settop(L, base);
}

void push_guard_patrol_states(lua_State *L)
{
	constexpr const char *registry_key = "freeminer_native_guard_patrol_states";
	lua_getfield(L, LUA_REGISTRYINDEX, registry_key);
	if (lua_istable(L, -1))
		return;
	lua_pop(L, 1);
	lua_newtable(L);
	lua_newtable(L);
	lua_pushliteral(L, "k");
	lua_setfield(L, -2, "__mode");
	lua_setmetatable(L, -2);
	lua_pushvalue(L, -1);
	lua_setfield(L, LUA_REGISTRYINDEX, registry_key);
}

bool push_core_function(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}

bool call_core(lua_State *L, const char *name, std::initializer_list<int> arguments,
		int result_count)
{
	if (!push_core_function(L, name)) {
		lua_pushstring(L, "native worker retry API missing");
		return false;
	}
	for (int argument : arguments)
		lua_pushvalue(L, absolute_index(L, argument));
	return lua_pcall(L, static_cast<int>(arguments.size()), result_count, 0) == 0;
}

bool call_api(lua_State *L, int api, const char *name,
		std::initializer_list<int> arguments, int result_count)
{
	api = absolute_index(L, api);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	for (int argument : arguments)
		lua_pushvalue(L, absolute_index(L, argument));
	return lua_pcall(L, static_cast<int>(arguments.size()), result_count, 0) == 0;
}

bool push_retry_deadline(lua_State *L, int context, int key, int now)
{
	if (!call_core(L, "native_village_retry_get", {context, key, now}, 1))
		return false;
	return true;
}

bool push_retry_key(lua_State *L, int village, int job, int resident, bool with_resident)
{
	if (with_resident)
		return call_core(L, "native_village_retry_key", {village, job, resident}, 1);
	return call_core(L, "native_village_retry_key", {village, job}, 1);
}

int quarry_cargo_return_needed(lua_State *L, int worker, int api, int cache)
{
	worker = absolute_index(L, worker);
	api = absolute_index(L, api);
	cache = absolute_index(L, cache);
	lua_getfield(L, cache, "checked");
	const bool checked = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (checked) {
		lua_getfield(L, cache, "needed");
		const bool needed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return needed ? 1 : 0;
	}
	bool needed = false;
	lua_getfield(L, api, "quarry_cargo_return_needed");
	if (lua_isfunction(L, -1)) {
		lua_getfield(L, worker, "village");
		lua_getfield(L, worker, "resident");
		lua_getfield(L, worker, "object");
		if (lua_pcall(L, 3, 1, 0) != 0)
			return -1;
		needed = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_pushboolean(L, true);
	lua_setfield(L, cache, "checked");
	lua_pushboolean(L, needed);
	lua_setfield(L, cache, "needed");
	return needed ? 1 : 0;
}

int native_worker_eligibility_dispatch(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker eligibility callback stack");
	if (!lua_istable(L, 1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid worker job");
		return 2;
	}
	const int worker = lua_upvalueindex(1);
	const int api = lua_upvalueindex(2);
	const int state_cache = lua_upvalueindex(3);
	const int retry_context = lua_upvalueindex(4);
	const int now = lua_upvalueindex(5);
	const int cargo_cache = lua_upvalueindex(6);
	const int handlers = lua_upvalueindex(7);
	const int build_cache = lua_upvalueindex(8);
	const int gather_cache = lua_upvalueindex(9);
	lua_getfield(L, state_cache, "result");
	if (lua_istable(L, -1))
		lua_getfield(L, -1, "retry");
	else
		lua_pushnil(L);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int retry_state = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_eligibility_gate",
				{1, worker, api, retry_state, retry_context, now, cargo_cache, handlers,
						build_cache, gather_cache},
				2))
		return lua_error(L);
	return 2;
}

int native_worker_job_state_dispatch(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker job state callback stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isboolean(L, 3))
		return luaL_error(L, "invalid native worker job state callback arguments");
	const int jobs = 1;
	const int resident = 2;
	const int include_cargo = 3;
	const int cache = lua_upvalueindex(1);
	const int worker = lua_upvalueindex(2);
	const int now = lua_upvalueindex(3);
	const int retry_context = lua_upvalueindex(4);
	lua_getfield(L, worker, "resident");
	const int resident_id = absolute_index(L, -1);
	lua_getfield(L, worker, "village");
	const int village_id = absolute_index(L, -1);
	if (!call_core(L, "native_mob_worker_job_state_cached",
				{cache, jobs, resident, resident_id, now, include_cargo, retry_context,
						village_id},
				1))
		return lua_error(L);
	const int result = absolute_index(L, -1);
	if (!lua_istable(L, result))
		return luaL_error(L, "native worker job state returned no result table");
	const std::size_t job_count = lua_objlen(L, jobs);
	for (const char *field :
			{"dependencies", "build_items", "build_jobs", "cargo_jobs", "retry"}) {
		lua_getfield(L, result, field);
		const bool is_table = lua_istable(L, -1);
		lua_pop(L, 1);
		if (!is_table)
			return luaL_error(L, "native worker job state is malformed");
	}
	lua_getfield(L, result, "dependencies");
	const bool dependencies_match = lua_objlen(L, -1) == job_count;
	lua_pop(L, 1);
	if (!dependencies_match)
		return luaL_error(L, "native worker dependency state is malformed");
	if (lua_toboolean(L, include_cargo)) {
		lua_getfield(L, result, "cargo");
		const bool cargo_matches = lua_istable(L, -1) && lua_objlen(L, -1) == job_count;
		lua_pop(L, 1);
		if (!cargo_matches)
			return luaL_error(L, "native worker cargo state is malformed");
	}
	int fields[6] = {};
	const char *names[] = {
			"dependencies", "cargo", "build_items", "build_jobs", "cargo_jobs", "retry"};
	for (int index = 0; index < 6; ++index) {
		lua_getfield(L, result, names[index]);
		fields[index] = absolute_index(L, -1);
	}
	for (int field : fields)
		lua_pushvalue(L, field);
	return 6;
}

int initialize_gallery_retreat(lua_State *L, int worker, int api, int position_fn,
		int same_position_fn, int copy_fn)
{
	const int base = lua_gettop(L);
	worker = absolute_index(L, worker);
	api = absolute_index(L, api);
	position_fn = absolute_index(L, position_fn);
	same_position_fn = absolute_index(L, same_position_fn);
	copy_fn = absolute_index(L, copy_fn);
	lua_getfield(L, worker, "gallery_retreat");
	const bool already_initialized = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (already_initialized)
		return 0;
	lua_getfield(L, api, "gallery_plan_return_position");
	if (!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return 0;
	}
	const int return_position_fn = lua_gettop(L);
	lua_getfield(L, api, "get");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return 0;
	}
	const int get_fn = lua_gettop(L);
	lua_getfield(L, worker, "village");
	const int village = lua_gettop(L);
	if (!call_function(L, get_fn, {village}, 1))
		return -1;
	const int saved_village = lua_gettop(L);
	if (!lua_istable(L, saved_village)) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, saved_village, "residents");
	const int residents = lua_gettop(L);
	if (!lua_istable(L, residents)) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, worker, "resident");
	lua_gettable(L, residents);
	const int resident = lua_gettop(L);
	if (!lua_istable(L, resident)) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, resident, "gallery_retreat");
	const int saved = lua_gettop(L);
	if (!lua_istable(L, saved)) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, saved, "plan");
	const int plan = lua_gettop(L);
	lua_getfield(L, saved, "plan_id");
	const int plan_id = lua_gettop(L);
	if (!lua_istable(L, plan) || lua_type(L, plan_id) != LUA_TSTRING) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, plan, "id");
	const bool plan_id_matches = lua_rawequal(L, -1, plan_id) != 0;
	lua_pop(L, 1);
	if (!plan_id_matches) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, saved, "target");
	const int saved_target = lua_gettop(L);
	if (!call_function(L, position_fn, {saved_target}, 1))
		return -1;
	const int target = lua_gettop(L);
	lua_getfield(L, saved, "standing");
	const int saved_standing = lua_gettop(L);
	if (!call_function(L, position_fn, {saved_standing}, 1))
		return -1;
	const int standing = lua_gettop(L);
	lua_pushnil(L);
	const int expected = lua_gettop(L);
	if (!call_function(L, return_position_fn, {saved_village, plan}, 1))
		return -1;
	lua_replace(L, expected);
	bool valid = false;
	if (lua_toboolean(L, target) && lua_toboolean(L, standing) &&
			lua_toboolean(L, expected)) {
		if (!call_function(L, same_position_fn, {target, expected}, 1))
			return -1;
		valid = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	if (!call_function(L, copy_fn, {plan}, 1))
		return -1;
	const int plan_copy = lua_gettop(L);
	lua_newtable(L);
	const int retreat = lua_gettop(L);
	lua_pushvalue(L, target);
	lua_setfield(L, retreat, "target");
	lua_pushvalue(L, standing);
	lua_setfield(L, retreat, "standing");
	lua_pushvalue(L, plan_copy);
	lua_setfield(L, retreat, "plan");
	lua_pushvalue(L, plan_id);
	lua_setfield(L, retreat, "plan_id");
	if (valid) {
		lua_pushnumber(L, 0);
		lua_setfield(L, retreat, "retry_at");
	} else {
		lua_pushboolean(L, true);
		lua_setfield(L, retreat, "blocked");
	}
	lua_setfield(L, worker, "gallery_retreat");
	lua_settop(L, base);
	return valid ? 1 : 2;
}

bool push_object_position(lua_State *L, int object)
{
	object = absolute_index(L, object);
	lua_getfield(L, object, "get_pos");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	return lua_istable(L, -1);
}

bool push_village(lua_State *L, int api, int worker)
{
	api = absolute_index(L, api);
	worker = absolute_index(L, worker);
	lua_getfield(L, api, "get");
	lua_getfield(L, worker, "village");
	lua_call(L, 1, 1);
	return lua_istable(L, -1);
}

bool object_near_target(lua_State *L, int api, int object, int target)
{
	api = absolute_index(L, api);
	object = absolute_index(L, object);
	target = absolute_index(L, target);
	if (!push_object_position(L, object)) {
		lua_pop(L, 1);
		return false;
	}
	const int position = absolute_index(L, -1);
	lua_getfield(L, api, "near");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, position);
		lua_pushvalue(L, target);
		lua_pushnumber(L, 1.6);
		lua_call(L, 3, 1);
		const bool near = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		return near;
	}
	lua_pop(L, 1);
	double delta[3] = {};
	const char *fields[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, position, fields[i]);
		const bool position_number = lua_isnumber(L, -1);
		const double position_value = position_number ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_getfield(L, target, fields[i]);
		const bool target_number = lua_isnumber(L, -1);
		const double target_value = target_number ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (!position_number || !target_number) {
			lua_pop(L, 1);
			return false;
		}
		delta[i] = position_value - target_value;
	}
	const bool near =
			delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2] <= 2.56;
	lua_pop(L, 1);
	return near;
}

bool movement_status(lua_State *L, int object, const char *expected)
{
	object = absolute_index(L, object);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_native_mob_task_status");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const char *status = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : nullptr;
	const bool matches = status && std::string_view(status) == expected;
	lua_pop(L, 1);
	return matches;
}

bool set_movement_target(lua_State *L, int object, int target, bool clear)
{
	object = absolute_index(L, object);
	if (!clear)
		target = absolute_index(L, target);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "set_native_mob_task_target");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	if (clear)
		lua_pushnil(L);
	else {
		lua_pushvalue(L, target);
		lua_pushnumber(L, 1.0);
	}
	if (lua_pcall(L, clear ? 2 : 3, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool accepted = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return accepted;
}

bool return_path_valid(lua_State *L, int api, int village, int retreat, int object)
{
	api = absolute_index(L, api);
	village = absolute_index(L, village);
	retreat = absolute_index(L, retreat);
	object = absolute_index(L, object);
	if (!push_object_position(L, object)) {
		lua_pop(L, 1);
		return false;
	}
	const int position = absolute_index(L, -1);
	lua_getfield(L, api, "gallery_plan_return_path_valid");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		return false;
	}
	lua_pushvalue(L, village);
	lua_getfield(L, retreat, "plan");
	lua_getfield(L, retreat, "standing");
	lua_pushvalue(L, position);
	lua_call(L, 4, 1);
	const bool valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	return valid;
}

bool safe_target(lua_State *L, int api, int target)
{
	api = absolute_index(L, api);
	target = absolute_index(L, target);
	lua_getfield(L, api, "is_safe_node_position");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, target);
	lua_call(L, 1, 1);
	const bool safe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return safe;
}
} // namespace
