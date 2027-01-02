// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

void pushClaimDependency(lua_State *L, const char *name)
{
	lua_getfield(L, lua_upvalueindex(2), name);
}

void pushNativeFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
}

int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

std::vector<int> pinArguments(lua_State *L, std::initializer_list<int> arguments)
{
	std::vector<int> result;
	result.reserve(arguments.size());
	for (int argument : arguments)
		result.push_back(absoluteIndex(L, argument));
	return result;
}

bool callField(lua_State *L, int table, const char *field,
		std::initializer_list<int> arguments, int results)
{
	const std::vector<int> pinned = pinArguments(L, arguments);
	table = absoluteIndex(L, table);
	lua_getfield(L, table, field);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	for (int argument : pinned)
		lua_pushvalue(L, argument);
	lua_call(L, static_cast<int>(pinned.size()), results);
	return true;
}

bool callClaimDependency(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	return callField(L, lua_upvalueindex(2), name, arguments, results);
}

bool callClaimApi(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	return callField(L, lua_upvalueindex(1), name, arguments, results);
}

int completionFailure(lua_State *L, const char *message)
{
	lua_pushboolean(L, false);
	lua_pushstring(L, message);
	return 2;
}

bool sameField(lua_State *L, int table, const char *field, int value)
{
	table = absoluteIndex(L, table);
	value = absoluteIndex(L, value);
	lua_getfield(L, table, field);
	const bool equal = lua_rawequal(L, -1, value);
	lua_pop(L, 1);
	return equal;
}

std::string fieldString(lua_State *L, int table, const char *field)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, field);
	std::size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	std::string result = value ? std::string(value, length) : std::string();
	lua_pop(L, 1);
	return result;
}

void releaseCompletionLease(lua_State *L, int active, lua_Number now)
{
	active = absoluteIndex(L, active);
	pushNativeFunction(L, "native_mob_release_lease");
	for (int index : {1, active, 2, 3, 4})
		lua_pushvalue(L, index);
	lua_pushnumber(L, now);
	lua_call(L, 6, 0);
	lua_pushvalue(L, 3);
	lua_pushnil(L);
	lua_settable(L, active);
}

void removeJobAt(lua_State *L, int jobs, int index)
{
	jobs = absoluteIndex(L, jobs);
	const int count = static_cast<int>(lua_objlen(L, jobs));
	for (int current = index; current < count; ++current) {
		lua_rawgeti(L, jobs, current + 1);
		lua_rawseti(L, jobs, current);
	}
	lua_pushnil(L);
	lua_rawseti(L, jobs, count);
}

void restoreJobAt(lua_State *L, int jobs, int index, int job)
{
	jobs = absoluteIndex(L, jobs);
	job = absoluteIndex(L, job);
	const int count = static_cast<int>(lua_objlen(L, jobs));
	for (int current = count; current >= index; --current) {
		lua_rawgeti(L, jobs, current);
		lua_rawseti(L, jobs, current + 1);
	}
	lua_pushvalue(L, job);
	lua_rawseti(L, jobs, index);
}

} // namespace

int ModApiFmMob::l_native_mob_register_job_claim_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_mob_job_claim_api_claim, 2);
	lua_setfield(L, 1, "claim");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_mob_job_claim_api_should_preempt, 2);
	lua_setfield(L, 1, "should_preempt");
	const std::pair<const char *, lua_CFunction> registrations[] = {
			{"complete", l_native_mob_job_claim_api_complete},
			{"release", l_native_mob_job_claim_api_release},
			{"has_job_lease", l_native_mob_job_claim_api_has_lease},
			{"is_resident_busy", l_native_mob_job_claim_api_is_resident_busy},
			{"get_resident_job", l_native_mob_job_claim_api_get_resident_job},
			{"renew", l_native_mob_job_claim_api_renew},
	};
	for (const auto &registration : registrations) {
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushcclosure(L, registration.second, 2);
		lua_setfield(L, 1, registration.first);
	}
	return 0;
}

int ModApiFmMob::l_native_mob_job_claim_api_claim(lua_State *L)
{
	const int base = lua_gettop(L);
	pushNativeFunction(L, "native_mob_villager_claim");
	for (int i = 1; i <= 5; ++i)
		lua_pushvalue(L, i);
	lua_pushboolean(L, lua_isboolean(L, 6) && lua_toboolean(L, 6));
	for (int i = 7; i <= 8; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, lua_upvalueindex(1));
	for (const char *name :
			{"load", "expire", "position", "copy", "save", "cargo_available_for_job",
					"cached_ground_route_costs", "cancel_route_queries_for_owner"})
		pushClaimDependency(L, name);
	lua_call(L, 17, LUA_MULTRET);
	return lua_gettop(L) - base;
}

int ModApiFmMob::l_native_mob_job_claim_api_should_preempt(lua_State *L)
{
	const int base = lua_gettop(L);
	pushNativeFunction(L, "native_mob_villager_should_preempt");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, lua_upvalueindex(1));
	for (const char *name :
			{"load", "expire", "job_preempt_priority_delta", "cargo_available_for_job",
					"cached_ground_route_costs", "cancel_route_queries_for_owner"})
		pushClaimDependency(L, name);
	lua_call(L, 9, LUA_MULTRET);
	return lua_gettop(L) - base;
}

int ModApiFmMob::l_native_mob_job_claim_api_complete(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 4) != LUA_TNUMBER)
		return completionFailure(L, "invalid job completion request");
	if (callClaimDependency(L, "valid_id", {1}, 1)) {
		const bool valid_id = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!valid_id)
			return completionFailure(L, "invalid village id");
	}
	if (!callClaimDependency(L, "load", {1}, 2))
		return completionFailure(L, "village storage unavailable");
	const int village = absoluteIndex(L, -2);
	const int load_error = absoluteIndex(L, -1);
	if (!lua_istable(L, village)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, load_error);
		return 2;
	}
	if (!callClaimDependency(L, "expire", {1}, 2))
		return completionFailure(L, "village lease manager unavailable");
	const int active = absoluteIndex(L, -2);
	const lua_Number now = lua_tonumber(L, -1);
	if (!lua_istable(L, active))
		return completionFailure(L, "lease not held");
	lua_pushvalue(L, 3);
	lua_gettable(L, active);
	const int lease = absoluteIndex(L, -1);
	if (!lua_istable(L, lease) || !sameField(L, lease, "resident", 2) ||
			!sameField(L, lease, "token", 4))
		return completionFailure(L, "lease not held");
	lua_getfield(L, village, "jobs");
	const int jobs = absoluteIndex(L, -1);
	if (!lua_istable(L, jobs)) {
		releaseCompletionLease(L, active, now);
		return completionFailure(L, "job no longer exists");
	}
	int job = 0;
	int job_index = 0;
	for (int index = 1; index <= static_cast<int>(lua_objlen(L, jobs)); ++index) {
		lua_rawgeti(L, jobs, index);
		if (lua_istable(L, -1) && sameField(L, -1, "id", 3)) {
			job = absoluteIndex(L, -1);
			job_index = index;
			break;
		}
		lua_pop(L, 1);
	}
	if (!job) {
		releaseCompletionLease(L, active, now);
		return completionFailure(L, "job no longer exists");
	}
	const std::string kind = fieldString(L, job, "kind");
	lua_getfield(L, job, "plant_phase");
	const bool has_plant_phase = lua_toboolean(L, -1) != 0;
	const bool prepared_crop = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "prepared";
	lua_pop(L, 1);
	if ((kind == "plant_wheat" && has_plant_phase) ||
			(kind == "plant_crop" && prepared_crop))
		return completionFailure(L, "planting requires reconciliation");
	if (callClaimApi(L, "_on_village_job_completed", {village, job, 2}, 1)) {
		const bool handed_off = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!handed_off)
			return completionFailure(L, "completion handoff pending");
	}
	int producer = 0;
	if (kind == "deliver") {
		lua_getfield(L, job, "source_job_id");
		const bool source_id = lua_type(L, -1) == LUA_TNUMBER;
		const int source_key = absoluteIndex(L, -1);
		if (source_id) {
			for (int index = 1; index <= static_cast<int>(lua_objlen(L, jobs)); ++index) {
				lua_rawgeti(L, jobs, index);
				const int candidate = absoluteIndex(L, -1);
				const std::string source_kind =
						lua_istable(L, candidate) ? fieldString(L, candidate, "kind")
												  : std::string();
				if (lua_istable(L, candidate) &&
						(source_kind == "process" || source_kind == "cook") &&
						sameField(L, candidate, "id", source_key) &&
						sameField(L, candidate, "delivery_job_id", 3) &&
						sameField(L, candidate, "resident", 2)) {
					lua_pushvalue(L, candidate);
					lua_remove(L, candidate);
					lua_remove(L, source_key);
					producer = source_key;
					break;
				}
				lua_pop(L, 1);
			}
			if (!producer)
				return completionFailure(L, "production delivery source unavailable");
		} else {
			lua_pop(L, 1);
		}
	}
	int previous_delivery_complete = 0;
	if (producer) {
		lua_getfield(L, producer, "delivery_complete");
		previous_delivery_complete = absoluteIndex(L, -1);
		lua_pushboolean(L, true);
		lua_setfield(L, producer, "delivery_complete");
	}
	if (!callClaimApi(L, "_apply_goal_job_result", {village, job}, 1))
		lua_pushnil(L);
	const int goal_change = absoluteIndex(L, -1);
	if (!callClaimApi(L, "resolve_completed_prerequisite", {village, 3}, 1))
		lua_pushnil(L);
	const int dependency_changes = absoluteIndex(L, -1);
	removeJobAt(L, jobs, job_index);
	const bool save_called = callClaimDependency(L, "save", {village}, 1);
	const bool saved = save_called && lua_toboolean(L, -1) != 0;
	if (save_called)
		lua_pop(L, 1);
	if (!saved) {
		restoreJobAt(L, jobs, job_index, job);
		if (producer) {
			lua_pushvalue(L, previous_delivery_complete);
			lua_setfield(L, producer, "delivery_complete");
		}
		if (lua_toboolean(L, dependency_changes))
			callClaimApi(L, "restore_prerequisite_changes", {dependency_changes}, 0);
		if (lua_toboolean(L, goal_change))
			callClaimApi(L, "_restore_goal_job_result", {goal_change}, 0);
		return completionFailure(L, "village storage unavailable");
	}
	if (producer)
		lua_pop(L, 1);
	else if (lua_gettop(L) > 4)
		lua_pop(L, 1);
	lua_getfield(L, job, "source_guid");
	const int source_guid = absoluteIndex(L, -1);
	callClaimApi(L, "_untrack_harvest_drop", {source_guid}, 0);
	callClaimApi(L, "_release_stock_reservation", {1, 2, 3, 4}, 0);
	releaseCompletionLease(L, active, now);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_job_claim_api_release(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 4) != LUA_TNUMBER)
		return completionFailure(L, "invalid lease identifiers");
	if (callClaimDependency(L, "valid_id", {1}, 1)) {
		const bool valid_id = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!valid_id)
			return completionFailure(L, "invalid village id");
	}
	if (!callClaimDependency(L, "expire", {1}, 2))
		return completionFailure(L, "village lease manager unavailable");
	const int active = absoluteIndex(L, -2);
	const lua_Number now = lua_tonumber(L, -1);
	if (!lua_istable(L, active))
		return completionFailure(L, "lease not held");
	lua_pushvalue(L, 3);
	lua_gettable(L, active);
	const int lease = absoluteIndex(L, -1);
	if (!lua_istable(L, lease) || !sameField(L, lease, "resident", 2) ||
			!sameField(L, lease, "token", 4))
		return completionFailure(L, "lease not held");
	callClaimApi(L, "_release_stock_reservation", {1, 2, 3, 4}, 0);
	releaseCompletionLease(L, active, now);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_job_claim_api_has_lease(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 4) != LUA_TNUMBER) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (callClaimDependency(L, "valid_id", {1}, 1)) {
		const bool valid_id = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!valid_id) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	if (!callClaimDependency(L, "expire", {1}, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int active = absoluteIndex(L, -2);
	lua_pushvalue(L, 3);
	lua_gettable(L, active);
	const bool held = lua_istable(L, -1) && sameField(L, -1, "resident", 2) &&
					  sameField(L, -1, "token", 4);
	lua_pushboolean(L, held);
	return 1;
}

int ModApiFmMob::l_native_mob_job_claim_api_is_resident_busy(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushboolean(L, true);
		return 1;
	}
	if (callClaimDependency(L, "valid_id", {1}, 1)) {
		const bool valid_village = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!valid_village) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	if (callClaimDependency(L, "valid_id", {2}, 1)) {
		const bool valid_resident = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!valid_resident) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	if (!callClaimDependency(L, "expire", {1}, 2)) {
		lua_pushboolean(L, true);
		return 1;
	}
	const int active = absoluteIndex(L, -2);
	if (!lua_istable(L, active)) {
		lua_pushboolean(L, true);
		return 1;
	}
	bool busy = false;
	lua_pushnil(L);
	while (lua_next(L, active) != 0) {
		if (lua_istable(L, -1) && sameField(L, -1, "resident", 2)) {
			busy = true;
			lua_pop(L, 2);
			break;
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, busy);
	return 1;
}

int ModApiFmMob::l_native_mob_job_claim_api_get_resident_job(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	if (callClaimDependency(L, "valid_id", {2}, 1)) {
		const bool valid_resident = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!valid_resident) {
			lua_pushnil(L);
			return 1;
		}
	}
	if (!callClaimDependency(L, "load", {1}, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const int village = absoluteIndex(L, -2);
	if (!lua_istable(L, village)) {
		lua_pushnil(L);
		return 1;
	}
	if (!callClaimDependency(L, "expire", {1}, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const int active = absoluteIndex(L, -2);
	if (!lua_istable(L, active)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, village, "jobs");
	const int jobs = absoluteIndex(L, -1);
	if (!lua_istable(L, jobs)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushnil(L);
	while (lua_next(L, active) != 0) {
		const int job_id = absoluteIndex(L, -2);
		const int lease = absoluteIndex(L, -1);
		if (lua_istable(L, lease) && sameField(L, lease, "resident", 2)) {
			for (int index = 1; index <= static_cast<int>(lua_objlen(L, jobs)); ++index) {
				lua_rawgeti(L, jobs, index);
				if (lua_istable(L, -1) && sameField(L, -1, "id", job_id)) {
					if (callClaimDependency(L, "copy", {-1}, 1))
						return 1;
					return 0;
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_job_claim_api_renew(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 4) != LUA_TNUMBER)
		return completionFailure(L, "invalid lease identifiers");
	if (lua_type(L, 5) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 5)) ||
			lua_tonumber(L, 5) < 1 || lua_tonumber(L, 5) > 300)
		return completionFailure(L, "invalid lease duration");
	if (callClaimDependency(L, "valid_id", {1}, 1)) {
		const bool valid_id = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!valid_id)
			return completionFailure(L, "invalid village id");
	}
	if (!callClaimDependency(L, "expire", {1}, 2))
		return completionFailure(L, "village lease manager unavailable");
	const int active = absoluteIndex(L, -2);
	const lua_Number now = lua_tonumber(L, -1);
	if (!lua_istable(L, active))
		return completionFailure(L, "lease not held");
	lua_pushvalue(L, 3);
	lua_gettable(L, active);
	const int lease = absoluteIndex(L, -1);
	if (!lua_istable(L, lease) || !sameField(L, lease, "resident", 2) ||
			!sameField(L, lease, "token", 4))
		return completionFailure(L, "lease not held");
	pushNativeFunction(L, "native_mob_renew_lease");
	for (int index : {1, active, 2, 3, 4, 5})
		lua_pushvalue(L, index);
	lua_pushnumber(L, now);
	lua_call(L, 7, 2);
	if (!lua_isnil(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushvalue(L, -2);
		return 2;
	}
	if (lua_type(L, -2) != LUA_TNUMBER)
		return completionFailure(L, "native lease renewal failed");
	lua_pushvalue(L, -2);
	lua_setfield(L, lease, "expires");
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_register_travel_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	lua_newtable(L);
	pushNativeFunction(L, "native_mob_villager_travel_context");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 2);
	if (!lua_isfunction(L, 5))
		return luaL_error(L, "native villager travel context binding is unavailable");
	lua_call(L, 3, 1);
	const int travel_api = lua_gettop(L);
	lua_getfield(L, travel_api, "poll");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native villager travel poll binding is unavailable");
	lua_setfield(L, 1, "poll_travel");
	lua_getfield(L, travel_api, "end_travel");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native villager travel completion binding is unavailable");
	lua_setfield(L, 1, "end_travel");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_register_travel_sweep");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native villager travel sweep binding is unavailable");
	lua_pushvalue(L, 4);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1))
		return luaL_error(L, "could not register native villager travel maintenance");
	lua_pop(L, 1);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 3);
	lua_pushcclosure(L, l_native_mob_travel_api_start, 3);
	lua_setfield(L, 1, "start_travel");
	lua_pushvalue(L, 4);
	return 1;
}

int ModApiFmMob::l_native_mob_travel_api_start(lua_State *L)
{
	const int base = lua_gettop(L);
	pushNativeFunction(L, "native_mob_villager_start_travel");
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_pushvalue(L, lua_upvalueindex(1));
	for (int i = 1; i <= 7; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, lua_upvalueindex(3));
	lua_call(L, 10, LUA_MULTRET);
	return lua_gettop(L) - base;
}
