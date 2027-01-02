// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace FmVillageLua
{
inline int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

inline std::vector<int> pinArguments(lua_State *L, std::initializer_list<int> arguments)
{
	std::vector<int> pinned;
	pinned.reserve(arguments.size());
	for (int argument : arguments)
		pinned.push_back(absoluteIndex(L, argument));
	return pinned;
}

inline void pushPinned(lua_State *L, const std::vector<int> &pinned)
{
	for (int index : pinned)
		lua_pushvalue(L, index);
}

inline bool hasCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	const bool available = lua_isfunction(L, -1) != 0;
	lua_pop(L, 2);
	return available;
}

inline void pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		luaL_error(L, "native village dependency core.%s is unavailable", name);
}

inline void pushApiFunction(lua_State *L, int api, const char *name)
{
	api = absoluteIndex(L, api);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1))
		luaL_error(L, "native village dependency api.%s is unavailable", name);
}

inline bool hasApiFunction(lua_State *L, int api, const char *name)
{
	api = absoluteIndex(L, api);
	lua_getfield(L, api, name);
	const bool available = lua_isfunction(L, -1) != 0;
	lua_pop(L, 1);
	return available;
}

inline void callCore(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	const std::vector<int> pinned = pinArguments(L, arguments);
	pushCoreFunction(L, name);
	pushPinned(L, pinned);
	lua_call(L, static_cast<int>(pinned.size()), results);
}

inline bool tryCallCore(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	const std::vector<int> pinned = pinArguments(L, arguments);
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
	pushPinned(L, pinned);
	lua_call(L, static_cast<int>(pinned.size()), results);
	return true;
}

inline bool callApi(lua_State *L, int api, const char *name,
		std::initializer_list<int> arguments, int results)
{
	api = absoluteIndex(L, api);
	const std::vector<int> pinned = pinArguments(L, arguments);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	pushPinned(L, pinned);
	lua_call(L, static_cast<int>(pinned.size()), results);
	return true;
}

inline bool callMethod(lua_State *L, int object, const char *name,
		std::initializer_list<int> arguments, int results)
{
	object = absoluteIndex(L, object);
	const std::vector<int> pinned = pinArguments(L, arguments);
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	pushPinned(L, pinned);
	lua_call(L, static_cast<int>(pinned.size() + 1), results);
	return true;
}

inline std::string stringField(lua_State *L, int table, const char *name)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	std::size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	std::string result = value ? std::string(value, length) : std::string();
	lua_pop(L, 1);
	return result;
}

inline bool stringFieldEquals(
		lua_State *L, int table, const char *name, const char *expected)
{
	return stringField(L, table, name) == expected;
}

inline bool numberField(lua_State *L, int table, const char *name, double *value)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	const bool valid = lua_isnumber(L, -1) != 0;
	if (valid)
		*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid;
}

inline double numberFieldOr(lua_State *L, int table, const char *name, double fallback)
{
	double value = fallback;
	return numberField(L, table, name, &value) ? value : fallback;
}

inline bool boolField(lua_State *L, int table, const char *name)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

inline bool truthyField(lua_State *L, int table, const char *name)
{
	return boolField(L, table, name);
}

inline void setNumberField(lua_State *L, int table, const char *name, double value)
{
	table = absoluteIndex(L, table);
	lua_pushnumber(L, value);
	lua_setfield(L, table, name);
}

inline void setBoolField(lua_State *L, int table, const char *name, bool value)
{
	table = absoluteIndex(L, table);
	lua_pushboolean(L, value ? 1 : 0);
	lua_setfield(L, table, name);
}

inline void setStringField(
		lua_State *L, int table, const char *name, const std::string &value)
{
	table = absoluteIndex(L, table);
	lua_pushlstring(L, value.data(), value.size());
	lua_setfield(L, table, name);
}

inline void setFieldFrom(lua_State *L, int table, const char *name, int value)
{
	table = absoluteIndex(L, table);
	value = absoluteIndex(L, value);
	lua_pushvalue(L, value);
	lua_setfield(L, table, name);
}

inline bool readPosition(lua_State *L, int table, double *x, double *y, double *z)
{
	table = absoluteIndex(L, table);
	return lua_istable(L, table) && numberField(L, table, "x", x) &&
		   numberField(L, table, "y", y) && numberField(L, table, "z", z);
}

inline void pushPosition(lua_State *L, double x, double y, double z)
{
	lua_createtable(L, 0, 3);
	setNumberField(L, -1, "x", x);
	setNumberField(L, -1, "y", y);
	setNumberField(L, -1, "z", z);
}

inline void pushPositionCopy(lua_State *L, int position)
{
	position = absoluteIndex(L, position);
	lua_createtable(L, 0, 3);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		lua_setfield(L, -2, axis);
	}
}

inline bool samePosition(lua_State *L, int first, int second)
{
	double ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
	return readPosition(L, first, &ax, &ay, &az) &&
		   readPosition(L, second, &bx, &by, &bz) && ax == bx && ay == by && az == bz;
}

inline void copyField(lua_State *L, int source, const char *name, int destination)
{
	source = absoluteIndex(L, source);
	destination = absoluteIndex(L, destination);
	lua_getfield(L, source, name);
	lua_setfield(L, destination, name);
}

inline void copyFieldOrNil(lua_State *L, int source, const char *name, int destination)
{
	source = absoluteIndex(L, source);
	destination = absoluteIndex(L, destination);
	lua_getfield(L, source, name);
	lua_setfield(L, destination, name);
}

inline void copyNamedFields(lua_State *L, int source, int destination,
		std::initializer_list<const char *> names)
{
	for (const char *name : names)
		copyField(L, source, name, destination);
}

inline void rawArrayAppend(lua_State *L, int array, int value)
{
	array = absoluteIndex(L, array);
	value = absoluteIndex(L, value);
	const int length = static_cast<int>(lua_objlen(L, array));
	lua_pushvalue(L, value);
	lua_rawseti(L, array, length + 1);
}

inline std::string luaValueString(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *value = lua_tolstring(L, index, &length);
		return value ? std::string(value, length) : std::string();
	}
	lua_getglobal(L, "tostring");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return std::string();
	}
	lua_pushvalue(L, index);
	lua_call(L, 1, 1);
	std::size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	std::string result = value ? std::string(value, length) : std::string();
	lua_pop(L, 1);
	return result;
}

inline bool luaValuesEqual(lua_State *L, int first, int second)
{
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	if (lua_type(L, first) == LUA_TSTRING && lua_type(L, second) == LUA_TSTRING) {
		std::size_t alen = 0, blen = 0;
		const char *a = lua_tolstring(L, first, &alen);
		const char *b = lua_tolstring(L, second, &blen);
		return alen == blen && (alen == 0 || std::memcmp(a, b, alen) == 0);
	}
	if (lua_type(L, first) == LUA_TNUMBER && lua_type(L, second) == LUA_TNUMBER)
		return lua_tonumber(L, first) == lua_tonumber(L, second);
	return lua_rawequal(L, first, second) != 0;
}

inline bool pushLuaItemStack(lua_State *L, int value)
{
	value = absoluteIndex(L, value);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	return true;
}

inline std::string luaItemStackName(lua_State *L, int stack)
{
	if (!callMethod(L, stack, "get_name", {}, 1))
		lua_pushnil(L);
	std::string name = luaValueString(L, -1);
	lua_pop(L, 1);
	return name;
}

inline double luaItemStackCount(lua_State *L, int stack)
{
	if (!callMethod(L, stack, "get_count", {}, 1))
		lua_pushnil(L);
	const double count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	return count;
}

inline bool luaItemStackIsEmpty(lua_State *L, int stack)
{
	if (!callMethod(L, stack, "is_empty", {}, 1))
		lua_pushboolean(L, 1);
	const bool empty = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return empty;
}

inline bool luaValueIsEmptyOrNilString(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_isnil(L, index))
		return true;
	if (lua_type(L, index) == LUA_TBOOLEAN && !lua_toboolean(L, index))
		return true;
	return lua_type(L, index) == LUA_TSTRING && lua_objlen(L, index) == 0;
}

inline bool fieldEqualsValue(lua_State *L, int table, const char *name, int value)
{
	table = absoluteIndex(L, table);
	value = absoluteIndex(L, value);
	lua_getfield(L, table, name);
	const bool equal = luaValuesEqual(L, -1, value);
	lua_pop(L, 1);
	return equal;
}

inline bool fieldEqualsField(lua_State *L, int first, const char *first_name, int second,
		const char *second_name)
{
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	lua_getfield(L, first, first_name);
	lua_getfield(L, second, second_name);
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
}

inline void pushCoreFields(lua_State *L, std::initializer_list<const char *> names)
{
	lua_createtable(L, static_cast<int>(names.size()), 0);
	int index = 1;
	for (const char *name : names) {
		lua_pushstring(L, name);
		lua_rawseti(L, -2, index++);
	}
}

inline bool callApiResults(lua_State *L, int api, const char *name,
		std::initializer_list<int> arguments, int results)
{
	if (callApi(L, api, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

inline bool containsString(
		const std::initializer_list<const char *> &values, const std::string &value)
{
	for (const char *candidate : values) {
		if (value == candidate)
			return true;
	}
	return false;
}

inline bool isIntegerInRange(double value, int minimum, int maximum)
{
	return std::isfinite(value) && std::floor(value) == value && value >= minimum &&
		   value <= maximum;
}

inline bool petCall(lua_State *L, int nargs, int nresults)
{
	return lua_pcall(L, nargs, nresults, 0) == 0;
}
} // namespace FmVillageLua
