// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <initializer_list>
#include <string_view>

namespace
{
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

bool invoke_core(lua_State *L, const char *name, int argument_count, int result_count)
{
	if (!push_core_function(L, name))
		return false;
	lua_insert(L, lua_gettop(L) - argument_count);
	return lua_pcall(L, argument_count, result_count, 0) == 0;
}

bool cached_callback_result(lua_State *L, int api, int cache, int job_id,
		const char *callback, std::initializer_list<int> arguments,
		bool require_boolean_true = false)
{
	lua_pushvalue(L, job_id);
	lua_gettable(L, cache);
	if (lua_type(L, -1) == LUA_TBOOLEAN) {
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	}
	lua_pop(L, 1);
	lua_getfield(L, api, callback);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return true;
	}
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	if (lua_pcall(L, static_cast<int>(arguments.size()), 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool result = require_boolean_true ? (lua_type(L, -1) == LUA_TBOOLEAN &&
													   lua_toboolean(L, -1) != 0)
											 : (lua_toboolean(L, -1) != 0);
	lua_pop(L, 1);
	lua_pushvalue(L, job_id);
	lua_pushboolean(L, result);
	lua_settable(L, cache);
	return result;
}

void push_rejection(lua_State *L, const char *reason)
{
	lua_pushboolean(L, false);
	lua_pushstring(L, reason);
}
} // namespace

int ModApiFmMob::l_native_village_worker_job_prerequisites(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker job prerequisites stack");
	if (!lua_istable(L, 1) || !lua_isuserdata(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			lua_type(L, 4) != LUA_TSTRING || !lua_istable(L, 5) || !lua_istable(L, 6) ||
			!lua_istable(L, 7) || !lua_istable(L, 8) || !lua_isboolean(L, 9)) {
		push_rejection(L, "invalid worker job prerequisites");
		return 2;
	}
	const int job = 1;
	const int object = 2;
	const int village = 3;
	const int resident = 4;
	const int handlers = 5;
	const int api = 6;
	const int build_cache = 7;
	const int gather_cache = 8;
	const bool retry_blocked = lua_toboolean(L, 9) != 0;
	lua_getfield(L, job, "kind");
	const bool is_replant = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "replant";
	lua_pop(L, 1);
	if (is_replant) {
		lua_getfield(L, job, "seed_before");
		const bool has_seed_before = !lua_isnil(L, -1) && lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, job, "plant_phase");
		const bool has_plant_phase = !lua_isnil(L, -1) && lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, job, "work_pos");
		const int work_pos = lua_gettop(L);
		lua_getfield(L, job, "expected");
		const int expected = lua_gettop(L);
		if (!has_seed_before && !has_plant_phase && !lua_isnil(L, work_pos) &&
				lua_istable(L, expected)) {
			lua_getfield(L, expected, "name");
			const int expected_name = lua_gettop(L);
			lua_pushvalue(L, work_pos);
			if (!invoke_core(L, "get_node_or_nil", 1, 1))
				return lua_error(L);
			const int node = lua_gettop(L);
			bool matches = false;
			if (lua_istable(L, node)) {
				lua_getfield(L, node, "name");
				matches = lua_rawequal(L, -1, expected_name);
				lua_pop(L, 1);
				lua_getfield(L, node, "param2");
				if (!lua_toboolean(L, -1)) {
					lua_pop(L, 1);
					lua_pushinteger(L, 0);
				}
				const int actual_param2 = lua_gettop(L);
				lua_getfield(L, expected, "param2");
				if (!lua_toboolean(L, -1)) {
					lua_pop(L, 1);
					lua_pushinteger(L, 0);
				}
				matches = matches && lua_equal(L, actual_param2, -1);
				lua_pop(L, 2);
			}
			lua_pop(L, 1);
			lua_pop(L, 1);
			if (!matches) {
				lua_getfield(L, api, "is_replant_site_planted");
				if (!lua_isfunction(L, -1)) {
					lua_pop(L, 1);
					push_rejection(L, "planting target changed");
					return 2;
				}
				lua_pushvalue(L, village);
				lua_pushvalue(L, job);
				if (lua_pcall(L, 2, 1, 0) != 0)
					return lua_error(L);
				const bool site_planted = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!site_planted) {
					push_rejection(L, "planting target changed");
					return 2;
				}
			}
		}
		lua_pop(L, 2);
	}
	if (retry_blocked) {
		push_rejection(L, "retry delay");
		return 2;
	}
	lua_getfield(L, job, "kind");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		push_rejection(L, "no job handler");
		return 2;
	}
	const int kind = lua_gettop(L);
	lua_getfield(L, job, "id");
	const int job_id = lua_gettop(L);
	if (lua_isnil(L, job_id)) {
		push_rejection(L, "no job handler");
		return 2;
	}
	if (std::string_view(lua_tostring(L, kind)) == "build") {
		const bool available = cached_callback_result(L, api, build_cache, job_id,
				"build_material_available", {job, village, resident});
		if (!available) {
			push_rejection(L, "build material unavailable");
			return 2;
		}
	}
	lua_pushvalue(L, kind);
	lua_gettable(L, handlers);
	const bool has_handler = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!has_handler) {
		push_rejection(L, "no job handler");
		return 2;
	}
	lua_getfield(L, api, "can_worker_gather");
	const bool can_check_gathering = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (can_check_gathering) {
		const bool can_gather = cached_callback_result(L, api, gather_cache, job_id,
				"can_worker_gather", {job, object, village, resident}, true);
		if (!can_gather) {
			push_rejection(L, "worker tool cannot dig target");
			return 2;
		}
	}
	lua_pushboolean(L, true);
	return 1;
}
