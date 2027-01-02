// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/l_env.h"
#include "lua_api/l_internal.h"
#include "lua_api/l_object.h"
#include "common/c_converter.h"
#include "mapnode.h"
#include "serverenvironment.h"
#include "servermap.h"

int ModApiEnv::l_freeze_melt(lua_State *L)
{
	GET_ENV_PTR;

	v3pos_t pos = read_v3pos(L, 1);
	int direction = 1;
	s16 fast = 0;

	if (lua_isnumber(L, 2))
		direction = lua_tonumber(L, 2);
	if (lua_isnumber(L, 3))
		fast = lua_tonumber(L, 3);
	MapNode n = env->getMap().getNode(pos);
	if (n.getContent() == CONTENT_IGNORE) {
		lua_pushnumber(L, 0);
		return 1;
	}
	lua_pushnumber(L, n.freeze_melt(env->getGameDef()->ndef(), direction));
	env->swapNode(pos, n, fast);
	return 1;
}

int ModApiEnv::l_get_surface(lua_State *L)
{
	GET_ENV_PTR;

	v3pos_t basepos = read_v3pos(L, 1);
	int max_y = luaL_checkint(L, 2);
	bool walkable_only = false;

	if (!lua_isnil(L, 3)) {
		walkable_only = lua_toboolean(L, -1);
	}

	int result = env->getServerMap().getSurface(basepos, max_y, walkable_only);

	if (result >= basepos.Y) {
		lua_pushnumber(L, result);
		return 1;
	}

	lua_pushnil(L);
	return 1;
}
