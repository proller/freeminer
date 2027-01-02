// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>

#include "common/c_content.h"
#include "cpp_api/s_internal.h"

void ScriptApiFmMob::fm_item_SetStack(u16 item_id, const std::string &itemstring)
{
	SCRIPTAPI_PRECHECKHEADER
	const int error_handler = PUSH_ERROR_HANDLER(L);
	luaentity_get(L, item_id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return;
	}
	const int item = lua_gettop(L);
	lua_getfield(L, item, "set_item");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 3);
		return;
	}
	lua_pushvalue(L, item);
	lua_pushlstring(L, itemstring.data(), itemstring.size());
	setOriginFromTable(item);
	PCALL_RES(lua_pcall(L, 2, 0, error_handler));
	lua_pop(L, 2); // item, error handler
}
