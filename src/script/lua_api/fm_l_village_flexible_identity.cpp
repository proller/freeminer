// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

namespace
{
using namespace FmVillageLua;

int concreteTemplateIdentity(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	callCore(L, "native_village_concrete_template_identity", {1, 2}, 1);
	return 1;
}

} // namespace

int ModApiFmMob::l_native_village_register_flexible_identity_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushcfunction(L, concreteTemplateIdentity);
	lua_setfield(L, 1, "concrete_template_identity");
	return 0;
}
