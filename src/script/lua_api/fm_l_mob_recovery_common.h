#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace
{
int absolute_index(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

bool call_api(lua_State *L, int api, const char *name,
		std::initializer_list<int> arguments, int results)
{
	api = absolute_index(L, api);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	for (int argument : arguments)
		lua_pushvalue(L, absolute_index(L, argument));
	return lua_pcall(L, static_cast<int>(arguments.size()), results, 0) == 0;
}

bool call_core(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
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

void push_position(lua_State *L, double x, double y, double z)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool position(lua_State *L, int table, double &x, double &y, double &z)
{
	if (!lua_istable(L, table))
		return false;
	const char *axes[] = {"x", "y", "z"};
	double *values[] = {&x, &y, &z};
	for (int axis = 0; axis < 3; ++axis) {
		lua_getfield(L, table, axes[axis]);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*values[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

std::string node_name(lua_State *L, int node)
{
	lua_getfield(L, node, "name");
	const std::string name = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	return name;
}

bool node_definition(lua_State *L, int definitions, int node, int &definition)
{
	const std::string name = node_name(L, node);
	if (name.empty())
		return false;
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, definitions);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	definition = absolute_index(L, -1);
	return true;
}

bool node_boolean(lua_State *L, int definition, const char *field)
{
	lua_getfield(L, definition, field);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

double node_number(lua_State *L, int definition, const char *field)
{
	lua_getfield(L, definition, field);
	const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	return value;
}

std::string node_text(lua_State *L, int definition, const char *field)
{
	lua_getfield(L, definition, field);
	const std::string value =
			lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "none";
	lua_pop(L, 1);
	return value;
}

std::string field_text(lua_State *L, int table, const char *field)
{
	lua_getfield(L, table, field);
	std::size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	const std::string result = value ? std::string(value, length) : std::string();
	lua_pop(L, 1);
	return result;
}

std::string display_value(lua_State *L, int index)
{
	if (lua_type(L, index) == LUA_TSTRING) {
		const char *value = lua_tostring(L, index);
		return value ? value : "nil";
	}
	if (lua_type(L, index) == LUA_TNUMBER) {
		const char *value = lua_tostring(L, index);
		return value ? value : "nil";
	}
	if (lua_isboolean(L, index))
		return lua_toboolean(L, index) ? "true" : "false";
	return "nil";
}

void log_recovery_event(lua_State *L, const char *level, const std::string &message)
{
	const int base = lua_gettop(L);
	lua_pushstring(L, level);
	lua_pushlstring(L, message.data(), message.size());
	call_core(L, "log", {base + 1, base + 2}, 0);
	lua_settop(L, base);
}
} // namespace
