// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"
#include "lua_api/l_internal.h"
#include "irr_v3d.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace
{
constexpr int MAX_CANDIDATES = 128;

bool read_number(lua_State *L, int table, const char *key, double &value)
{
	lua_getfield(L, table, key);
	value = lua_tonumber(L, -1);
	const bool valid = lua_type(L, -1) == LUA_TNUMBER && std::isfinite(value);
	lua_pop(L, 1);
	return valid;
}

bool read_position(lua_State *L, int table, const char *key, v3opos_t &position)
{
	lua_getfield(L, table, key);
	double x, y, z;
	const int index = lua_gettop(L);
	const bool valid = lua_istable(L, index) && read_number(L, index, "x", x) &&
					   read_number(L, index, "y", y) && read_number(L, index, "z", z) &&
					   std::abs(x) <= std::numeric_limits<opos_t>::max() &&
					   std::abs(y) <= std::numeric_limits<opos_t>::max() &&
					   std::abs(z) <= std::numeric_limits<opos_t>::max();
	if (valid)
		position = v3opos_t(x, y, z);
	lua_pop(L, 1);
	return valid;
}

struct Ranked
{
	int index;
	double score;
};

int push_ranking(lua_State *L, std::vector<Ranked> &ranked)
{
	std::sort(ranked.begin(), ranked.end(), [](const Ranked &a, const Ranked &b) {
		if (a.score != b.score)
			return a.score > b.score;
		return a.index < b.index;
	});
	lua_createtable(L, ranked.size(), 0);
	int index = 1;
	for (const auto &entry : ranked) {
		lua_pushinteger(L, entry.index);
		lua_rawseti(L, -2, index++);
	}
	return 1;
}

bool bounded_array(lua_State *L, int table, const char *key)
{
	lua_getfield(L, table, key);
	return lua_istable(L, -1) && lua_objlen(L, -1) <= MAX_CANDIDATES;
}
}

int ModApiFmVillagePlanning::l_native_mob_rank_route_anchors(lua_State *L)
{
	std::vector<Ranked> ranked;
	v3opos_t origin;
	if (!lua_istable(L, 1) || !read_position(L, 1, "origin", origin) ||
			!bounded_array(L, 1, "candidates"))
		return push_ranking(L, ranked);
	const int candidates = lua_gettop(L);
	const int count = lua_objlen(L, candidates);
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, candidates, i);
		v3opos_t pos;
		if (lua_istable(L, -1) && read_position(L, lua_gettop(L), "pos", pos)) {
			const double dx = double(pos.X) - origin.X;
			const double dy = double(pos.Y) - origin.Y;
			const double dz = double(pos.Z) - origin.Z;
			ranked.push_back({i, -(dx * dx + dy * dy + dz * dz)});
		}
		lua_pop(L, 1);
	}
	return push_ranking(L, ranked);
}

int ModApiFmVillagePlanning::l_native_village_rank_gather_sites(lua_State *L)
{
	std::vector<Ranked> ranked;
	if (!lua_istable(L, 1) || !bounded_array(L, 1, "workers"))
		return push_ranking(L, ranked);
	const int workers = lua_gettop(L);
	std::vector<v3opos_t> positions;
	for (int i = 1, count = lua_objlen(L, workers); i <= count; ++i) {
		lua_rawgeti(L, workers, i);
		v3opos_t pos;
		if (lua_istable(L, -1) && read_position(L, lua_gettop(L), "pos", pos))
			positions.push_back(pos);
		lua_pop(L, 1);
	}
	if (!bounded_array(L, 1, "candidates"))
		return push_ranking(L, ranked);
	const int candidates = lua_gettop(L);
	for (int i = 1, count = lua_objlen(L, candidates); i <= count; ++i) {
		lua_rawgeti(L, candidates, i);
		const int candidate = lua_gettop(L);
		v3opos_t standing;
		double demand;
		if (lua_istable(L, candidate) &&
				read_position(L, candidate, "standing", standing) &&
				read_number(L, candidate, "demand", demand) && demand > 0) {
			lua_getfield(L, candidate, "work");
			if (lua_istable(L, -1)) {
				double nearest = std::numeric_limits<double>::infinity();
				for (const auto &pos : positions) {
					const double distance = std::abs(double(pos.X) - standing.X) +
											2 * std::abs(double(pos.Y) - standing.Y) +
											std::abs(double(pos.Z) - standing.Z);
					nearest = std::min(nearest, distance);
				}
				ranked.push_back({i, std::min(demand, 16.0) * 32 - nearest});
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	return push_ranking(L, ranked);
}
