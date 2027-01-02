// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

#include "map.h"
#include "mapnode.h"
#include "nodedef.h"
#include "serverenvironment.h"

namespace
{
bool valid_probe_position(std::int64_t x, std::int64_t y, std::int64_t z)
{
	return x >= -32767 && x <= 32766 && y >= -32767 && y <= 32766 && z >= -32767 &&
		   z <= 32766;
}

bool read_position(lua_State *L, int index, v3pos_t *position)
{
	if (!lua_istable(L, index))
		return false;
	std::array<pos_t, 3> coordinates{};
	static constexpr const char *fields[] = {"x", "y", "z"};
	for (std::size_t axis = 0; axis < coordinates.size(); ++axis) {
		lua_getfield(L, index, fields[axis]);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER;
		const double value = valid ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (!valid || !std::isfinite(value) || std::floor(value) != value ||
				value < -32767 || value > 32766)
			return false;
		coordinates[axis] = static_cast<pos_t>(value);
	}
	*position = v3pos_t(coordinates[0], coordinates[1], coordinates[2]);
	return true;
}

bool stable_support(const ContentFeatures &features)
{
	return features.walkable && features.damage_per_second == 0 &&
		   features.liquid_type == LIQUID_NONE &&
		   itemgroup_get(features.groups, "falling_node") <= 0 &&
		   itemgroup_get(features.groups, "water") <= 0 &&
		   itemgroup_get(features.groups, "lava") <= 0;
}

void push_node_snapshot(lua_State *L, Map &map, const NodeDefManager *ndef,
		std::int64_t x, std::int64_t y, std::int64_t z)
{
	if (!valid_probe_position(x, y, z)) {
		lua_pushnil(L);
		return;
	}
	const MapNode node = map.getNodeTry(
			v3pos_t(static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z)));
	if (node.getContent() == CONTENT_IGNORE) {
		lua_pushnil(L);
		return;
	}
	const ContentFeatures &features = ndef->get(node);
	lua_createtable(L, 0, 3);
	lua_pushlstring(L, features.name.data(), features.name.size());
	lua_setfield(L, -2, "name");
	lua_pushinteger(L, node.getParam2());
	lua_setfield(L, -2, "param2");
	lua_pushboolean(L, stable_support(features));
	lua_setfield(L, -2, "stable_support");
}

void push_match(lua_State *L, Map &map, const NodeDefManager *ndef,
		const v3pos_t &position, const std::string &name, u8 param2, bool include_probes)
{
	lua_createtable(L, 0, 3);
	const int match = lua_gettop(L);
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, position.X);
	lua_setfield(L, -2, "x");
	lua_pushinteger(L, position.Y);
	lua_setfield(L, -2, "y");
	lua_pushinteger(L, position.Z);
	lua_setfield(L, -2, "z");
	lua_setfield(L, match, "pos");
	lua_pushlstring(L, name.data(), name.size());
	lua_setfield(L, match, "name");
	lua_pushinteger(L, param2);
	lua_setfield(L, match, "param2");
	if (!include_probes)
		return;
	const ContentFeatures &features = ndef->get(map.getNodeTry(position));
	lua_pushboolean(L, stable_support(features));
	lua_setfield(L, match, "stable_support");
	lua_createtable(L, 0, 5);
	const int probes = lua_gettop(L);
	push_node_snapshot(L, map, ndef, position.X, position.Y + 1, position.Z);
	lua_setfield(L, probes, "above");
	push_node_snapshot(L, map, ndef, position.X, position.Y - 1, position.Z);
	lua_setfield(L, probes, "below");
	push_node_snapshot(L, map, ndef, position.X, position.Y - 2, position.Z);
	lua_setfield(L, probes, "vertical_floor");
	push_node_snapshot(L, map, ndef, position.X, position.Y + 2, position.Z);
	lua_setfield(L, probes, "surface_head");
	static constexpr std::array<std::array<pos_t, 2>, 4> offsets{
			{{{1, 0}}, {{-1, 0}}, {{0, 1}}, {{0, -1}}}};
	lua_createtable(L, static_cast<int>(offsets.size()), 0);
	const int sides = lua_gettop(L);
	for (std::size_t i = 0; i < offsets.size(); ++i) {
		const std::int64_t x = static_cast<std::int64_t>(position.X) + offsets[i][0];
		const std::int64_t z = static_cast<std::int64_t>(position.Z) + offsets[i][1];
		lua_createtable(L, 0, 3);
		const int side = lua_gettop(L);
		push_node_snapshot(L, map, ndef, x, position.Y, z);
		lua_setfield(L, side, "standing");
		push_node_snapshot(L, map, ndef, x, position.Y + 1, z);
		lua_setfield(L, side, "head");
		push_node_snapshot(L, map, ndef, x, position.Y - 1, z);
		lua_setfield(L, side, "floor");
		lua_rawseti(L, sides, static_cast<int>(i + 1));
	}
	lua_setfield(L, probes, "sides");
	lua_setfield(L, match, "probes");
}
} // namespace

int ModApiFmVillagePlanning::l_native_village_scan_resource_area(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	v3pos_t min_pos;
	v3pos_t max_pos;
	if (!env || !read_position(L, 1, &min_pos) || !read_position(L, 2, &max_pos) ||
			!lua_istable(L, 3) || lua_objlen(L, 3) < 1 || lua_objlen(L, 3) > 32 ||
			lua_type(L, 4) != LUA_TNUMBER || lua_type(L, 5) != LUA_TNUMBER) {
		lua_pushnil(L);
		return 1;
	}
	if (min_pos.X > max_pos.X || min_pos.Y > max_pos.Y || min_pos.Z > max_pos.Z) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number cursor_number = lua_tonumber(L, 4);
	const lua_Number limit_number = lua_tonumber(L, 5);
	if (!std::isfinite(cursor_number) || !std::isfinite(limit_number) ||
			std::floor(cursor_number) != cursor_number ||
			std::floor(limit_number) != limit_number || cursor_number < 0 ||
			limit_number < 1 || limit_number > 64) {
		lua_pushnil(L);
		return 1;
	}
	const std::uint64_t sx = static_cast<std::uint64_t>(
			static_cast<std::int64_t>(max_pos.X) - min_pos.X + 1);
	const std::uint64_t sy = static_cast<std::uint64_t>(
			static_cast<std::int64_t>(max_pos.Y) - min_pos.Y + 1);
	const std::uint64_t sz = static_cast<std::uint64_t>(
			static_cast<std::int64_t>(max_pos.Z) - min_pos.Z + 1);
	const std::uint64_t volume = sx * sy * sz;
	if (cursor_number >= static_cast<lua_Number>(volume)) {
		lua_pushnil(L);
		return 1;
	}
	const auto cursor = static_cast<std::uint64_t>(cursor_number);
	const auto limit = static_cast<std::uint64_t>(limit_number);
	if (cursor_number != static_cast<lua_Number>(cursor)) {
		lua_pushnil(L);
		return 1;
	}
	if (!lua_isnoneornil(L, 6) && lua_type(L, 6) != LUA_TBOOLEAN) {
		lua_pushnil(L);
		return 1;
	}
	const bool include_probes = lua_toboolean(L, 6);

	std::unordered_set<std::string> exact_names;
	std::vector<std::string> groups;
	for (std::size_t i = 1; i <= lua_objlen(L, 3); ++i) {
		lua_rawgeti(L, 3, static_cast<int>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const std::string selector = lua_tostring(L, -1);
		lua_pop(L, 1);
		if (selector.empty() || selector.size() > 128) {
			lua_pushnil(L);
			return 1;
		}
		if (selector.rfind("group:", 0) == 0) {
			if (selector.size() == 6) {
				lua_pushnil(L);
				return 1;
			}
			groups.push_back(selector.substr(6));
		} else {
			exact_names.insert(selector);
		}
	}

	const std::uint64_t stop = std::min(cursor + limit, volume);
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	Map &map = env->getMap();
	lua_createtable(L, 0, 4);
	const int result = lua_gettop(L);
	lua_createtable(L, static_cast<int>(stop - cursor), 0);
	const int matches = lua_gettop(L);
	std::size_t match_count = 0;
	std::size_t unavailable = 0;
	for (std::uint64_t index = cursor; index < stop; ++index) {
		const auto x = static_cast<std::int64_t>(min_pos.X) +
					   static_cast<std::int64_t>(index % sx);
		const auto y = static_cast<std::int64_t>(min_pos.Y) +
					   static_cast<std::int64_t>((index / sx) % sy);
		const auto z = static_cast<std::int64_t>(min_pos.Z) +
					   static_cast<std::int64_t>(index / (sx * sy));
		const v3pos_t position(
				static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z));
		const MapNode node = map.getNodeTry(position);
		if (node.getContent() == CONTENT_IGNORE) {
			++unavailable;
			continue;
		}
		const ContentFeatures &features = ndef->get(node);
		bool matched = exact_names.contains(features.name);
		if (!matched) {
			for (const std::string &group : groups) {
				if (itemgroup_get(features.groups, group) > 0) {
					matched = true;
					break;
				}
			}
		}
		if (!matched)
			continue;
		push_match(
				L, map, ndef, position, features.name, node.getParam2(), include_probes);
		lua_rawseti(L, matches, static_cast<int>(++match_count));
	}
	lua_setfield(L, result, "matches");
	lua_pushinteger(L, static_cast<lua_Integer>(unavailable));
	lua_setfield(L, result, "unavailable");
	lua_pushinteger(L, static_cast<lua_Integer>(stop - cursor));
	lua_setfield(L, result, "examined");
	if (stop < volume) {
		lua_pushnumber(L, static_cast<lua_Number>(stop));
		lua_setfield(L, result, "next_cursor");
	} else {
		lua_pushnil(L);
		lua_setfield(L, result, "next_cursor");
	}
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_gather_site_snapshot(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	v3pos_t work;
	v3pos_t standing;
	if (!env || !read_position(L, 1, &work) || !read_position(L, 2, &standing)) {
		lua_pushnil(L);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	lua_createtable(L, 0, 6);
	const int result = lua_gettop(L);
	push_node_snapshot(L, map, ndef, work.X, work.Y, work.Z);
	lua_setfield(L, result, "work");
	push_node_snapshot(L, map, ndef, work.X, work.Y + 1, work.Z);
	lua_setfield(L, result, "above");
	push_node_snapshot(L, map, ndef, work.X, work.Y - 1, work.Z);
	lua_setfield(L, result, "below");
	push_node_snapshot(L, map, ndef, standing.X, standing.Y, standing.Z);
	lua_setfield(L, result, "standing");
	push_node_snapshot(L, map, ndef, standing.X, standing.Y + 1, standing.Z);
	lua_setfield(L, result, "standing_head");
	push_node_snapshot(L, map, ndef, standing.X, standing.Y - 1, standing.Z);
	lua_setfield(L, result, "standing_floor");
	return 1;
}
