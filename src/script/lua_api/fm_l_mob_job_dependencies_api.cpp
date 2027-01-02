// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>

namespace
{

void pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
}

void pushApiFunction(lua_State *L, const char *name)
{
	lua_getfield(L, lua_upvalueindex(1), name);
}

void pushBooleanPair(lua_State *L, bool ok, const char *reason)
{
	lua_pushboolean(L, ok);
	if (reason)
		lua_pushstring(L, reason);
	else
		lua_pushnil(L);
}

bool pushWorldTime(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_gametime");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	if (lua_pcall(L, 0, 1, 0) != 0) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
					   std::isfinite(lua_tonumber(L, -1)) && lua_tonumber(L, -1) >= 0;
	if (!valid) {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	return valid;
}

void pushRepairReplacement(lua_State *L, int replacements, lua_Integer index, int job,
		int dependencies, bool clear_retry)
{
	lua_createtable(L, 0, 3);
	lua_pushvalue(L, job);
	lua_setfield(L, -2, "job");
	if (dependencies) {
		lua_pushvalue(L, dependencies);
		lua_setfield(L, -2, "depends_on");
	}
	lua_pushboolean(L, clear_retry);
	lua_setfield(L, -2, "clear_retry");
	lua_rawseti(L, replacements, index);
}

void setFieldFromTable(
		lua_State *L, int table, const char *source, int destination, const char *target)
{
	lua_getfield(L, table, source);
	lua_setfield(L, destination, target);
}

bool truthyField(lua_State *L, int table, const char *field)
{
	lua_getfield(L, table, field);
	const bool result = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return result;
}

} // namespace

int ModApiFmMob::l_native_mob_register_job_dependencies_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_job_dependencies_satisfied");
	lua_remove(L, -2);
	lua_setfield(L, 1, "job_dependencies_satisfied");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_job_dependency_retry_ready");
	lua_remove(L, -2);
	lua_setfield(L, 1, "job_dependency_retry_ready");
	const struct
	{
		const char *name;
		lua_CFunction function;
	} methods[] = {{"repair_job_dependencies", l_native_mob_job_dependencies_repair},
			{"add_job_prerequisite", l_native_mob_job_dependencies_add},
			{"resolve_completed_prerequisite", l_native_mob_job_dependencies_resolve},
			{"restore_prerequisite_changes", l_native_mob_job_dependencies_restore},
			{"retire_job_prerequisite", l_native_mob_job_dependencies_retire},
			{"link_existing_job_prerequisite", l_native_mob_job_dependencies_link},
			{"unlink_existing_job_prerequisite", l_native_mob_job_dependencies_unlink},
			{"inherited_job_priorities", l_native_mob_job_dependencies_priorities},
			{"defer_failed_prerequisite", l_native_mob_job_dependencies_defer}};
	for (const auto &method : methods) {
		lua_pushvalue(L, 1);
		lua_pushcclosure(L, method.function, 1);
		lua_setfield(L, 1, method.name);
	}
	return 0;
}

int ModApiFmMob::l_native_mob_job_dependencies_repair(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int base = lua_gettop(L);
	lua_getfield(L, 1, "jobs");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village job queue");
		return 2;
	}
	const int jobs = lua_gettop(L);
	const size_t job_count = lua_objlen(L, jobs);
	pushCoreFunction(L, "native_mob_repair_job_dependencies");
	lua_pushvalue(L, jobs);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "native job dependency repair failed");
		return 2;
	}
	const int repairs = lua_gettop(L);
	if (lua_objlen(L, repairs) != job_count) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "native job dependency repair failed");
		return 2;
	}
	lua_newtable(L);
	const int replacements = lua_gettop(L);
	lua_Integer replacement_count = 0;
	bool changed = false;
	for (size_t index = 1; index <= job_count; ++index) {
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		const int job = lua_gettop(L);
		lua_rawgeti(L, repairs, static_cast<lua_Integer>(index));
		const int repair = lua_gettop(L);
		if (!lua_istable(L, job) || !lua_istable(L, repair)) {
			lua_settop(L, base);
			lua_pushnil(L);
			lua_pushliteral(L, "invalid native job dependency repair result");
			return 2;
		}
		lua_getfield(L, repair, "id");
		lua_getfield(L, job, "id");
		const bool same_id = lua_rawequal(L, -1, -2) != 0;
		lua_pop(L, 2);
		lua_getfield(L, repair, "changed");
		const bool changed_type = lua_isboolean(L, -1);
		const bool changed_value = changed_type && lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, repair, "depends_on");
		const int dependencies = lua_gettop(L);
		bool valid_repair = same_id && changed_type && lua_istable(L, dependencies);
		if (valid_repair) {
			for (size_t dep = 1, count = lua_objlen(L, dependencies); dep <= count;
					++dep) {
				lua_rawgeti(L, dependencies, static_cast<lua_Integer>(dep));
				const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
								   std::isfinite(lua_tonumber(L, -1)) &&
								   std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
				lua_pop(L, 1);
				if (!valid) {
					valid_repair = false;
					break;
				}
			}
		}
		if (!valid_repair) {
			lua_settop(L, base);
			lua_pushnil(L);
			lua_pushliteral(L, "invalid native job dependency repair result");
			return 2;
		}
		lua_getfield(L, job, "depends_on");
		const bool has_dependencies = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (has_dependencies && changed_value) {
			pushRepairReplacement(
					L, replacements, ++replacement_count, job, dependencies, false);
			changed = true;
		}
		lua_getfield(L, job, "dependency_retry_at");
		const bool has_retry = !lua_isnil(L, -1);
		const bool retry_number = lua_type(L, -1) == LUA_TNUMBER;
		const double retry_at = retry_number ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_getfield(L, job, "dependency_retry_clock");
		const bool missing_clock = lua_isnil(L, -1);
		lua_pop(L, 1);
		if (has_retry && missing_clock && retry_number && pushWorldTime(L)) {
			const double now = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (retry_at > now + 300.0) {
				pushRepairReplacement(L, replacements, ++replacement_count, job, 0, true);
				changed = true;
			}
		} else if (has_retry && missing_clock && retry_number) {
			lua_pop(L, 1);
		}
		lua_pop(L, 3);
	}
	if (!changed) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		return 2;
	}
	for (lua_Integer index = 1; index <= replacement_count; ++index) {
		lua_rawgeti(L, replacements, index);
		const int replacement = lua_gettop(L);
		lua_getfield(L, replacement, "job");
		const int job = lua_gettop(L);
		lua_getfield(L, job, "depends_on");
		lua_setfield(L, replacement, "previous");
		if (truthyField(L, replacement, "clear_retry")) {
			lua_getfield(L, job, "dependency_retry_at");
			lua_setfield(L, replacement, "previous_retry");
			lua_pushnil(L);
			lua_setfield(L, job, "dependency_retry_at");
		} else {
			lua_getfield(L, replacement, "depends_on");
			lua_setfield(L, job, "depends_on");
		}
		lua_pop(L, 2);
	}
	pushApiFunction(L, "_save");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		for (lua_Integer index = 1; index <= replacement_count; ++index) {
			lua_rawgeti(L, replacements, index);
			const int replacement = lua_gettop(L);
			lua_getfield(L, replacement, "job");
			const int job = lua_gettop(L);
			if (truthyField(L, replacement, "clear_retry")) {
				setFieldFromTable(
						L, replacement, "previous_retry", job, "dependency_retry_at");
			} else {
				setFieldFromTable(L, replacement, "previous", job, "depends_on");
			}
			lua_pop(L, 2);
		}
		lua_settop(L, replacements);
		lua_pushnil(L);
		lua_pushliteral(L, "could not save repaired job dependencies");
		return 2;
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	lua_pushboolean(L, true);
	return 2;
}

int ModApiFmMob::l_native_mob_job_dependencies_add(lua_State *L)
{
	const int base = lua_gettop(L);
	pushCoreFunction(L, "native_village_store_add_job_prerequisite");
	for (int index = 1; index <= 4; ++index)
		lua_pushvalue(L, index);
	if (lua_pcall(L, 4, 2, 0) != 0) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "native village storage failed");
		return 2;
	}
	const int stored_id = lua_gettop(L) - 1;
	const int error = lua_gettop(L);
	if (lua_type(L, stored_id) == LUA_TNUMBER) {
		lua_pushvalue(L, stored_id);
		lua_settop(L, base + 1);
		return 1;
	}
	lua_pushnil(L);
	if (lua_isnil(L, error) || !lua_toboolean(L, error))
		lua_pushliteral(L, "could not add prerequisite");
	else
		lua_pushvalue(L, error);
	return 2;
}

int ModApiFmMob::l_native_mob_job_dependencies_resolve(lua_State *L)
{
	const int base = lua_gettop(L);
	pushCoreFunction(L, "native_mob_resolve_completed_prerequisite");
	lua_getfield(L, 1, "jobs");
	lua_pushvalue(L, 2);
	lua_call(L, 2, LUA_MULTRET);
	return lua_gettop(L) - base;
}

int ModApiFmMob::l_native_mob_job_dependencies_restore(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const size_t count = lua_objlen(L, 1);
	for (size_t index = 1; index <= count; ++index) {
		lua_rawgeti(L, 1, static_cast<lua_Integer>(index));
		const int change = lua_gettop(L);
		lua_getfield(L, change, "job");
		const int job = lua_gettop(L);
		lua_getfield(L, change, "previous");
		lua_setfield(L, job, "depends_on");
		lua_pop(L, 2);
	}
	return 0;
}

int ModApiFmMob::l_native_mob_job_dependencies_retire(lua_State *L)
{
	pushCoreFunction(L, "native_village_store_retire_job_prerequisite");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const bool retired = lua_isboolean(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_pushboolean(L, retired);
	return 1;
}

int ModApiFmMob::l_native_mob_job_dependencies_link(lua_State *L)
{
	pushCoreFunction(L, "native_village_store_link_job_prerequisite");
	for (int index = 1; index <= 3; ++index)
		lua_pushvalue(L, index);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_pop(L, 1);
		pushBooleanPair(L, false, "native village storage failed");
		return 2;
	}
	if (lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		return 1;
	}
	pushBooleanPair(L, false, "invalid prerequisite");
	return 2;
}

int ModApiFmMob::l_native_mob_job_dependencies_unlink(lua_State *L)
{
	pushCoreFunction(L, "native_village_store_unlink_job_prerequisite");
	for (int index = 1; index <= 3; ++index)
		lua_pushvalue(L, index);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_pop(L, 1);
		pushBooleanPair(L, false, "native village storage failed");
		return 2;
	}
	if (lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		return 1;
	}
	pushBooleanPair(L, false, "invalid prerequisite");
	return 2;
}

int ModApiFmMob::l_native_mob_job_dependencies_priorities(lua_State *L)
{
	pushCoreFunction(L, "native_mob_inherited_job_priorities");
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
		return luaL_error(L, "native job priority propagation failed");
	return 1;
}

int ModApiFmMob::l_native_mob_job_dependencies_defer(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int base = lua_gettop(L);
	lua_createtable(L, 0, 4);
	const int previous = lua_gettop(L);
	for (const char *field : {"failure_count", "dependency_retry_at",
				 "dependency_retry_clock", "dependency_failure_count"}) {
		lua_getfield(L, 2, field);
		lua_setfield(L, previous, field);
	}
	double delay = 120.0;
	if (base >= 3 && lua_isnumber(L, 3))
		delay = lua_tonumber(L, 3);
	pushWorldTime(L);
	const int world_time = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_us_time");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	if (lua_pcall(L, 0, 1, 0) != 0) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushnumber(L, lua_tonumber(L, -1) / 1000000.0);
	lua_remove(L, -2);
	const int monotonic_time = lua_gettop(L);
	pushCoreFunction(L, "native_mob_defer_failed_prerequisite");
	lua_getfield(L, 1, "jobs");
	lua_pushvalue(L, 2);
	lua_pushnumber(L, delay);
	lua_pushvalue(L, world_time);
	lua_pushvalue(L, monotonic_time);
	if (lua_pcall(L, 5, 2, 0) != 0) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const bool scheduled = lua_isboolean(L, -2) && lua_toboolean(L, -2);
	if (!scheduled) {
		const int reason = lua_gettop(L);
		lua_pushboolean(L, false);
		lua_pushvalue(L, reason);
		return 2;
	}
	pushApiFunction(L, "_save");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		return 1;
	}
	lua_settop(L, previous);
	for (const char *field : {"failure_count", "dependency_retry_at",
				 "dependency_retry_clock", "dependency_failure_count"})
		setFieldFromTable(L, previous, field, 2, field);
	lua_pushboolean(L, true);
	lua_pushliteral(L, "could not save prerequisite retry");
	return 2;
}
