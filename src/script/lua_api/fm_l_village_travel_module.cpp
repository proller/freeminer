// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

namespace
{
using namespace FmVillageLua;

int registerTravelModule(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int deps = 1;
	if (!hasCoreFunction(L, "native_mob_register_travel_api")) {
		lua_pushnil(L);
		lua_pushliteral(L, "native travel API is unavailable");
		return 2;
	}
	lua_getfield(L, deps, "api");
	const int api = absoluteIndex(L, -1);
	lua_getfield(L, deps, "load");
	const int load = absoluteIndex(L, -1);
	lua_getfield(L, deps, "expire");
	const int expire = absoluteIndex(L, -1);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "native_mob_register_travel_api");
	lua_pushvalue(L, api);
	lua_pushvalue(L, load);
	lua_pushvalue(L, expire);
	lua_call(L, 3, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pushnil(L);
		lua_pushliteral(L, "native travel API registration failed");
		return 2;
	}
	const int travel = absoluteIndex(L, -1);
	lua_createtable(L, 0, 1);
	const int result = absoluteIndex(L, -1);
	lua_pushvalue(L, travel);
	lua_setfield(L, result, "travel_by_object");
	lua_pushvalue(L, result);
	return 1;
}

} // namespace

int ModApiFmMob::l_native_village_register_travel_module_api(lua_State *L)
{
	return registerTravelModule(L);
}
