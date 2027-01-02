#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "gamedef.h"
#include "inventory.h"
#include "itemdef.h"
#include "tool.h"
#include "script/common/c_content.h"

namespace
{
int absolute_index(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

std::string field_text(lua_State *L, int table, const char *field)
{
	lua_getfield(L, absolute_index(L, table), field);
	const char *value = lua_tostring(L, -1);
	std::string result = value ? value : "";
	lua_pop(L, 1);
	return result;
}

std::string value_text(lua_State *L, int index)
{
	index = absolute_index(L, index);
	if (lua_isnil(L, index))
		return "nil";
	if (lua_isboolean(L, index))
		return lua_toboolean(L, index) ? "true" : "false";
	if (lua_type(L, index) == LUA_TSTRING || lua_type(L, index) == LUA_TNUMBER) {
		const char *value = lua_tolstring(L, index, nullptr);
		return value ? value : "nil";
	}
	return "nil";
}

bool position_values(lua_State *L, int position, double *x, double *y, double *z)
{
	position = absolute_index(L, position);
	if (!lua_istable(L, position))
		return false;
	const char *axes[] = {"x", "y", "z"};
	double *values[] = {x, y, z};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, position, axes[i]);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*values[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

bool positions_equal(lua_State *L, int first, int second)
{
	double ax = 0.0, ay = 0.0, az = 0.0;
	double bx = 0.0, by = 0.0, bz = 0.0;
	return position_values(L, first, &ax, &ay, &az) &&
		   position_values(L, second, &bx, &by, &bz) && ax == bx && ay == by && az == bz;
}

bool call_native_core(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	for (int argument : arguments)
		lua_pushvalue(L, absolute_index(L, argument));
	return lua_pcall(L, static_cast<int>(arguments.size()), results, 0) == 0;
}

int claim_selection_error(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}
} // namespace
