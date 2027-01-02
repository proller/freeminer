// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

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

int setJobRouteFailures(lua_State *L, lua_Integer job_id, lua_Number failures)
{
	pushCoreFunction(L, "native_village_store_set_job_fields");
	lua_pushvalue(L, 1);
	lua_pushinteger(L, job_id);
	lua_createtable(L, 0, 1);
	lua_pushnumber(L, failures);
	lua_setfield(L, -2, "route_failures");
	lua_call(L, 3, 1);
	return lua_toboolean(L, -1) != 0;
}
} // namespace

int ModApiFmVillagePlanning::l_native_village_register_auto_forage_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_auto_forage_note_failure, 1);
	lua_setfield(L, 1, "note_auto_forage_failure");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_auto_forage_mark_job, 1);
	lua_setfield(L, 1, "mark_auto_forage_job");
	return 0;
}

int ModApiFmVillagePlanning::l_native_village_auto_forage_note_failure(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TNUMBER ||
			lua_type(L, 3) != LUA_TNUMBER) {
		lua_pushboolean(L, false);
		return 1;
	}
	const lua_Number id_number = lua_tonumber(L, 2);
	const lua_Number requested = lua_tonumber(L, 3);
	if (!std::isfinite(id_number) || std::floor(id_number) != id_number ||
			id_number < 1 ||
			id_number >
					static_cast<lua_Number>(std::numeric_limits<lua_Integer>::max()) ||
			!std::isfinite(requested)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const lua_Integer job_id = static_cast<lua_Integer>(id_number);
	const int base = lua_gettop(L);
	pushCoreFunction(L, "native_village_store_job_fields");
	lua_pushvalue(L, 1);
	lua_pushinteger(L, job_id);
	lua_createtable(L, 0, 5);
	for (const char *field :
			{"area_id", "kind", "harvest_phase", "resident", "route_failures"}) {
		lua_pushstring(L, field);
		lua_rawseti(L, -2, lua_objlen(L, -2) + 1);
	}
	lua_call(L, 3, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		return 1;
	}
	const int job = lua_gettop(L);
	lua_getfield(L, job, "area_id");
	const bool area_matches = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "auto_forage";
	lua_pop(L, 1);
	lua_getfield(L, job, "kind");
	const bool gather = lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "gather";
	lua_pop(L, 1);
	lua_getfield(L, job, "harvest_phase");
	const bool harvesting = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (!area_matches || !gather || harvesting) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, job, "resident");
	if (lua_type(L, -1) == LUA_TSTRING) {
		pushApiFunction(L, "get_resident_job");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
		} else {
			lua_pushvalue(L, 1);
			lua_pushvalue(L, -2);
			lua_call(L, 2, 1);
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "id");
				const bool leased = lua_type(L, -1) == LUA_TNUMBER &&
									lua_tonumber(L, -1) == id_number;
				lua_pop(L, 2);
				if (leased) {
					lua_settop(L, base);
					lua_pushboolean(L, false);
					return 1;
				}
			} else {
				lua_pop(L, 1);
			}
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, job, "route_failures");
	const lua_Number old_failures = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	const lua_Number failures =
			std::max(old_failures, std::min<lua_Number>(3, requested));
	const bool saved = setJobRouteFailures(L, job_id, failures);
	lua_settop(L, base);
	lua_pushboolean(L, saved);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_forage_mark_job(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TNUMBER ||
			!std::isfinite(lua_tonumber(L, 2)) ||
			std::floor(lua_tonumber(L, 2)) != lua_tonumber(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (lua_tonumber(L, 2) < 1 ||
			lua_tonumber(L, 2) >
					static_cast<lua_Number>(std::numeric_limits<lua_Integer>::max())) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	pushCoreFunction(L, "native_village_store_job_fields");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_createtable(L, 0, 2);
	for (const char *field : {"area_id", "route_failures"}) {
		lua_pushstring(L, field);
		lua_rawseti(L, -2, lua_objlen(L, -2) + 1);
	}
	lua_call(L, 3, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "area_id");
	const bool matches = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "auto_forage";
	lua_settop(L, base);
	lua_pushboolean(L, matches && setJobRouteFailures(L, lua_tointeger(L, 2), 0));
	return 1;
}
