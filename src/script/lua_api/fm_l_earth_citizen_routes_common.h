#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/l_object.h"
#include "porting.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <utility>

namespace
{
int preferredVenueLess(lua_State *L)
{
	lua_getfield(L, 1, "key");
	const bool a_preferred =
			lua_type(L, -1) == LUA_TSTRING && lua_rawequal(L, -1, lua_upvalueindex(1));
	lua_pop(L, 1);
	lua_getfield(L, 2, "key");
	const bool b_preferred =
			lua_type(L, -1) == LUA_TSTRING && lua_rawequal(L, -1, lua_upvalueindex(1));
	lua_pop(L, 1);
	lua_pushboolean(L, a_preferred && !b_preferred);
	return 1;
}
} // namespace
