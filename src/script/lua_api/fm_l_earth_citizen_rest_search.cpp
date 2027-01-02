// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_converter.h"
#include "gamedef.h"
#include "map.h"
#include "server/fm_mob_limits.h"
#include "serverenvironment.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>

namespace
{
bool readSelectors(lua_State *L, int index, const NodeDefManager *ndef,
		std::unordered_set<content_t> &selected)
{
	if (!lua_istable(L, index))
		return false;
	const std::size_t count = lua_objlen(L, index);
	if (count > 64)
		return false;
	std::vector<content_t> ids;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, index, static_cast<int>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return false;
		}
		ndef->getIds(lua_tostring(L, -1), ids);
		lua_pop(L, 1);
	}
	selected.insert(ids.begin(), ids.end());
	return true;
}

std::vector<v3pos_t> findNearby(Map &map, const v3pos_t &minp, const v3pos_t &maxp,
		const std::unordered_set<content_t> &selected, const v3pos_t &center)
{
	std::vector<v3pos_t> positions;
	if (selected.empty())
		return positions;
	for (pos_t y = minp.Y; y <= maxp.Y; ++y) {
		for (pos_t z = minp.Z; z <= maxp.Z; ++z) {
			for (pos_t x = minp.X; x <= maxp.X; ++x) {
				const v3pos_t pos(x, y, z);
				const MapNode node = map.getNodeTry(pos);
				if (node.getContent() != CONTENT_IGNORE &&
						selected.contains(node.getContent()))
					positions.push_back(pos);
			}
		}
	}
	auto distance_squared = [&center](const v3pos_t &pos) {
		const double dx = static_cast<double>(pos.X) - center.X;
		const double dy = static_cast<double>(pos.Y) - center.Y;
		const double dz = static_cast<double>(pos.Z) - center.Z;
		return dx * dx + dy * dy + dz * dz;
	};
	std::sort(
			positions.begin(), positions.end(), [&](const v3pos_t &a, const v3pos_t &b) {
				const double distance_a = distance_squared(a);
				const double distance_b = distance_squared(b);
				if (distance_a != distance_b)
					return distance_a < distance_b;
				if (a.X != b.X)
					return a.X < b.X;
				if (a.Y != b.Y)
					return a.Y < b.Y;
				return a.Z < b.Z;
			});
	if (positions.size() > 32)
		positions.resize(32);
	return positions;
}

void pushPositions(lua_State *L, const std::vector<v3pos_t> &positions)
{
	lua_createtable(L, static_cast<int>(positions.size()), 0);
	for (std::size_t i = 0; i < positions.size(); ++i) {
		push_v3pos(L, positions[i]);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_rest_search(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_newtable(L);
		lua_newtable(L);
		return 2;
	}
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	const bool include_floors = lua_toboolean(L, 4) != 0;
	const v3pos_t home = check_v3pos(L, 1);
	if (std::abs(static_cast<std::int64_t>(home.X)) >
					fm_mob_limits::max_position_nodes - 8 ||
			std::abs(static_cast<std::int64_t>(home.Y)) >
					fm_mob_limits::max_position_nodes - 3 ||
			std::abs(static_cast<std::int64_t>(home.Z)) >
					fm_mob_limits::max_position_nodes - 8) {
		lua_newtable(L);
		lua_newtable(L);
		return 2;
	}
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	std::unordered_set<content_t> bed_nodes;
	std::unordered_set<content_t> floor_nodes;
	if (!readSelectors(L, 2, ndef, bed_nodes) ||
			(include_floors && !readSelectors(L, 3, ndef, floor_nodes)))
		throw LuaError("native_earth_citizen_rest_search: invalid node selectors");
	const std::vector<v3pos_t> beds = findNearby(env->getMap(), home - v3pos_t(8, 2, 8),
			home + v3pos_t(8, 3, 8), bed_nodes, home);
	const std::vector<v3pos_t> floors =
			include_floors ? findNearby(env->getMap(), home - v3pos_t(8, 3, 8),
									 home + v3pos_t(8, 2, 8), floor_nodes, home)
						   : std::vector<v3pos_t>();
	pushPositions(L, beds);
	pushPositions(L, floors);
	return 2;
}
