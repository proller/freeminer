// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

namespace
{
void pushDependency(lua_State *L, const char *name)
{
	lua_getfield(L, lua_upvalueindex(1), name);
}

void pushSchedulerTime(lua_State *L, int supplied)
{
	if (lua_type(L, supplied) == LUA_TNUMBER) {
		lua_pushvalue(L, supplied);
		return;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_us_time");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		luaL_error(L, "microsecond clock is unavailable for worker runtime");
	lua_call(L, 0, 1);
	const lua_Number value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_pushnumber(L, value / 1000000.0);
}
} // namespace

int ModApiFmMob::l_native_mob_worker_runtime_context(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_worker_runtime_context_step, 1);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_runtime_context_step(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker runtime context stack");
	lua_pushcfunction(L, l_native_mob_worker_runtime_step);
	lua_pushvalue(L, 1);
	pushDependency(L, "api");
	pushSchedulerTime(L, 2);
	const char *dependencies[] = {"position", "same_position", "copy", "postpone",
			"record_postponed_failure", "retry_context", "queue_path_hole_repair",
			"job_handlers", "village_brain", "village_brain_job_models"};
	for (const char *name : dependencies)
		pushDependency(L, name);
	lua_call(L, 13, 1);
	lua_pop(L, 1);
	return 0;
}
