// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

int ModApiFmMob::l_native_mob_register_resident_recovery_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_resident_recovery_api_step, 1);
	lua_setfield(L, 1, "recover_embedded_resident");
	return 0;
}

int ModApiFmMob::l_native_mob_resident_recovery_api_step(lua_State *L)
{
	lua_pushcfunction(L, l_native_mob_resident_recovery_step);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_us_time");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "microsecond clock is unavailable for resident recovery");
	lua_call(L, 0, 1);
	lua_pushnumber(L, lua_tonumber(L, -1) / 1000000.0);
	lua_remove(L, -2);
	lua_call(L, 3, LUA_MULTRET);
	return lua_gettop(L) - 1;
}
