// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

namespace
{
void pushApiMethod(lua_State *L, int api, const char *name)
{
	lua_getfield(L, api, name);
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_auto_search_context(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);  // Village API.
	luaL_checktype(L, 2, LUA_TSTRING); // Search actor.
	luaL_checknumber(L, 3);			   // Minimum village spacing.
	luaL_checktype(L, 4, LUA_TTABLE);  // Indexed village centers.

	lua_newtable(L);
	const int result = lua_gettop(L);
	// Near-village lookup uses the shared center index and spacing policy.
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 3);
	lua_pushcclosure(L, l_native_village_auto_search_near, 2);
	lua_setfield(L, result, "near_village");

	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_auto_search_find_site, 1);
	lua_pushvalue(L, -1);
	lua_setfield(L, 1, "_find_site");
	lua_setfield(L, result, "find_site");

	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_village_auto_search_site_clear, 1);
	lua_setfield(L, result, "site_clear");

	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_auto_search_woodlot, 1);
	lua_pushvalue(L, -1);
	lua_setfield(L, 1, "find_auto_woodlot");
	lua_setfield(L, result, "find_woodlot");

	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_auto_search_quarry, 1);
	lua_pushvalue(L, -1);
	lua_setfield(L, 1, "find_auto_quarry");
	lua_setfield(L, result, "find_quarry");
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_search_near(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_auto_near);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_call(L, 3, LUA_MULTRET);
	return lua_gettop(L) - 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_search_find_site(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_find_site);
	for (int index = 1; index <= 3; ++index)
		lua_pushvalue(L, index);
	lua_getfield(L, lua_upvalueindex(1), "is_stable_build_support");
	lua_pushvalue(L, 4);
	lua_call(L, 5, LUA_MULTRET);
	return lua_gettop(L) - 4;
}

int ModApiFmVillagePlanning::l_native_village_auto_search_site_clear(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_auto_site_clear);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 2, LUA_MULTRET);
	return lua_gettop(L) - 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_search_woodlot(lua_State *L)
{
	lua_settop(L, 5);
	const int base = lua_gettop(L);
	lua_pushcfunction(L, l_native_village_auto_woodlot);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_toboolean(L, 3))
		lua_pushvalue(L, 3);
	else
		lua_pushliteral(L, "");
	lua_pushboolean(L, lua_type(L, 4) == LUA_TBOOLEAN && lua_toboolean(L, 4));
	lua_pushvalue(L, 5);
	pushApiMethod(L, lua_upvalueindex(1), "find_standing");
	pushApiMethod(L, lua_upvalueindex(1), "find_reachable_candidate");
	lua_call(L, 7, LUA_MULTRET);
	return lua_gettop(L) - base;
}

int ModApiFmVillagePlanning::l_native_village_auto_search_quarry(lua_State *L)
{
	lua_settop(L, 3);
	const int base = lua_gettop(L);
	lua_pushcfunction(L, l_native_village_auto_quarry);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_us_time");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "microsecond clock is unavailable for quarry survey");
	lua_call(L, 0, 1);
	lua_pushnumber(L, lua_tonumber(L, -1) / 1000000.0);
	lua_remove(L, -2);
	pushApiMethod(L, lua_upvalueindex(1), "find_standing");
	pushApiMethod(L, lua_upvalueindex(1), "find_reachable_standing");
	pushApiMethod(L, lua_upvalueindex(1), "find_reachable_candidate");
	lua_call(L, 7, LUA_MULTRET);
	return lua_gettop(L) - base;
}
