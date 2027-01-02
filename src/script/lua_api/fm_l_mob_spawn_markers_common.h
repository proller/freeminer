#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_select.h"
#include "common/c_converter.h"
#include "server/fm_mob_sao.h"
#include "serverenvironment.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <new>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{

constexpr const char *FM_MOB_SPAWN_MARKER_INDEX_METATABLE =
		"freeminer.mob_spawn_marker_index";

struct FmMobSpawnMarkerIndex
{
	std::unordered_set<std::string> keys;
};

FmMobSpawnMarkerIndex *testFmMobSpawnMarkerIndex(lua_State *L, int index)
{
	return static_cast<FmMobSpawnMarkerIndex *>(
			luaL_testudata(L, index, FM_MOB_SPAWN_MARKER_INDEX_METATABLE));
}

void syncMarkerIndexFromTable(lua_State *L, int index_arg, int markers_arg, int key_arg)
{
	if (index_arg <= 0 || lua_isnoneornil(L, index_arg))
		return;
	auto *index = testFmMobSpawnMarkerIndex(L, index_arg);
	if (!index || !lua_istable(L, markers_arg) || !lua_isstring(L, key_arg))
		return;
	std::size_t key_length = 0;
	const char *key = lua_tolstring(L, key_arg, &key_length);
	if (!key)
		return;
	lua_pushvalue(L, key_arg);
	lua_rawget(L, markers_arg);
	const bool present = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (present)
		index->keys.emplace(key, key_length);
	else
		index->keys.erase(std::string(key, key_length));
}

void removeMarkerIndexJournal(lua_State *L, int index_arg, int journal_arg)
{
	if (index_arg <= 0 || lua_isnoneornil(L, index_arg))
		return;
	auto *index = testFmMobSpawnMarkerIndex(L, index_arg);
	if (!index || !lua_istable(L, journal_arg))
		return;
	const std::size_t count = lua_objlen(L, journal_arg);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, journal_arg, static_cast<int>(i));
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "key");
			if (lua_type(L, -1) == LUA_TSTRING) {
				std::size_t length = 0;
				const char *key = lua_tolstring(L, -1, &length);
				if (key)
					index->keys.erase(std::string(key, length));
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
}

int gcFmMobSpawnMarkerIndex(lua_State *L)
{
	auto *index = testFmMobSpawnMarkerIndex(L, 1);
	if (index)
		index->~FmMobSpawnMarkerIndex();
	return 0;
}

bool appendLuaStringValue(lua_State *L, int index, std::string &out)
{
	lua_pushvalue(L, index);
	size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	if (!value) {
		lua_pop(L, 1);
		return false;
	}
	out.append(value, length);
	lua_pop(L, 1);
	return true;
}

bool appendOptionalMarkerNumber(
		lua_State *L, int marker, const char *field, std::string &out)
{
	lua_getfield(L, marker, field);
	if (lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1))) {
		lua_pop(L, 1);
		out += "0";
		return true;
	}
	const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
					   std::isfinite(lua_tonumber(L, -1)) &&
					   appendLuaStringValue(L, -1, out);
	lua_pop(L, 1);
	return valid;
}

bool appendMarkerPosition(lua_State *L, int position, std::string &out)
{
	for (int coordinate = 0; coordinate < 3; ++coordinate) {
		if (coordinate)
			out += ",";
		static constexpr const char *fields[] = {"x", "y", "z"};
		lua_getfield(L, position, fields[coordinate]);
		const bool valid =
				(lua_type(L, -1) == LUA_TNUMBER || lua_type(L, -1) == LUA_TSTRING) &&
				appendLuaStringValue(L, -1, out);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	lua_getfield(L, position, "guid");
	if (!lua_isnil(L, -1) && lua_toboolean(L, -1)) {
		out += ",";
		if (!appendLuaStringValue(L, -1, out)) {
			lua_pop(L, 1);
			return false;
		}
	}
	lua_pop(L, 1);
	return true;
}

bool parseMarkerInteger(std::string_view value, std::int64_t &result)
{
	if (value.empty())
		return false;
	const char *begin = value.data();
	const char *end = begin + value.size();
	auto parsed = std::from_chars(begin, end, result);
	return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool parseMarkerNumber(std::string_view value, double &result)
{
	if (value.empty())
		return false;
	std::string copy(value);
	char *end = nullptr;
	result = std::strtod(copy.c_str(), &end);
	return end == copy.c_str() + copy.size() && std::isfinite(result);
}

bool splitMarkerRow(std::string_view row, std::size_t prefix_fields,
		std::vector<std::string_view> &fields)
{
	fields.clear();
	std::size_t start = 0;
	for (std::size_t i = 0; i < prefix_fields; ++i) {
		const std::size_t delimiter = row.find('\t', start);
		if (delimiter == std::string_view::npos || delimiter == start)
			return false;
		fields.push_back(row.substr(start, delimiter - start));
		start = delimiter + 1;
	}
	fields.push_back(row.substr(start));
	return true;
}

bool parseMarkerKey(std::string_view key, std::string_view &species,
		std::array<std::int64_t, 3> &block)
{
	const std::size_t at = key.find('@');
	if (at == std::string_view::npos || at == 0)
		return false;
	species = key.substr(0, at);
	std::size_t start = at + 1;
	for (std::size_t i = 0; i < block.size(); ++i) {
		const std::size_t delimiter = key.find(i == 2 ? '\0' : ':', start);
		const std::size_t end = i == 2 ? key.size() : delimiter;
		if (end == std::string_view::npos || end <= start ||
				!parseMarkerInteger(key.substr(start, end - start), block[i]))
			return false;
		start = end + 1;
	}
	return start == key.size() + 1;
}

bool validMarkerGuid(std::string_view guid)
{
	if (guid.size() < 2 || guid.size() > 128)
		return false;
	std::size_t i = 0;
	if (guid.front() == '@')
		i = 1;
	const std::size_t payload_end = guid.find('=', i);
	const std::size_t end =
			payload_end == std::string_view::npos ? guid.size() : payload_end;
	if (i == end)
		return false;
	for (; i < end; ++i) {
		const unsigned char c = guid[i];
		if (!(std::isalnum(c) || c == '+' || c == '/' || c == '_' || c == '-'))
			return false;
	}
	if (payload_end != std::string_view::npos) {
		for (i = payload_end; i < guid.size(); ++i) {
			if (guid[i] != '=')
				return false;
		}
	}
	return true;
}

void pushMarkerPosition(lua_State *L, std::int64_t x, std::int64_t y, std::int64_t z,
		std::string_view guid)
{
	lua_newtable(L);
	lua_pushnumber(L, static_cast<lua_Number>(x));
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, static_cast<lua_Number>(y));
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, static_cast<lua_Number>(z));
	lua_setfield(L, -2, "z");
	if (!guid.empty()) {
		lua_pushlstring(L, guid.data(), guid.size());
		lua_setfield(L, -2, "guid");
	}
}

int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

void cloneLuaTable(lua_State *L, int source, bool clone_entries)
{
	source = absoluteIndex(L, source);
	lua_newtable(L);
	const int destination = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, source) != 0) {
		lua_pushvalue(L, -2);
		if (clone_entries && lua_istable(L, -2))
			cloneLuaTable(L, -2, false);
		else
			lua_pushvalue(L, -2);
		lua_rawset(L, destination);
		lua_pop(L, 1);
	}
}

void pushMarkerSnapshot(lua_State *L, int marker)
{
	marker = absoluteIndex(L, marker);
	lua_newtable(L);
	const int snapshot = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, marker) != 0) {
		lua_pushvalue(L, -2);
		if (lua_type(L, -3) == LUA_TSTRING) {
			size_t length = 0;
			const char *key = lua_tolstring(L, -3, &length);
			if (key && std::string_view(key, length) == "positions" &&
					lua_istable(L, -1)) {
				cloneLuaTable(L, -1, true);
			} else {
				lua_pushvalue(L, -2);
			}
		} else {
			lua_pushvalue(L, -2);
		}
		lua_rawset(L, snapshot);
		lua_pop(L, 1);
	}
}

bool markerCoordinate(
		lua_State *L, int table, const char *field, std::int64_t &coordinate)
{
	lua_getfield(L, table, field);
	if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1))) {
		lua_pop(L, 1);
		return false;
	}
	const double value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	const double rounded = value + (value > 0.0 ? 0.5 : -0.5);
	const double result = rounded < 0.0 ? std::ceil(rounded) : std::floor(rounded);
	if (result < -9223372036854775808.0 || result >= 9223372036854775808.0)
		return false;
	coordinate = static_cast<std::int64_t>(result);
	return true;
}

bool markerPositionMatches(
		lua_State *L, int position, std::int64_t x, std::int64_t y, std::int64_t z)
{
	static constexpr const char *fields[] = {"x", "y", "z"};
	const std::int64_t wanted[] = {x, y, z};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, position, fields[i]);
		const bool match = lua_type(L, -1) == LUA_TNUMBER &&
						   lua_tonumber(L, -1) == static_cast<lua_Number>(wanted[i]);
		lua_pop(L, 1);
		if (!match)
			return false;
	}
	return true;
}

void pushMarkerJournal(lua_State *L, bool existed, int marker)
{
	marker = marker ? absoluteIndex(L, marker) : 0;
	lua_createtable(L, 0, 2);
	lua_pushboolean(L, existed);
	lua_setfield(L, -2, "exists");
	if (existed) {
		pushMarkerSnapshot(L, marker);
		lua_setfield(L, -2, "marker");
	}
}

} // namespace
