// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <limits>
#include <queue>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "irrlichttypes.h"

namespace
{

struct RoutePos
{
	pos_t x = 0;
	pos_t y = 0;
	pos_t z = 0;

	bool operator==(const RoutePos &other) const
	{
		return x == other.x && y == other.y && z == other.z;
	}
};

struct RoutePosHash
{
	size_t operator()(const RoutePos &pos) const
	{
		size_t hash = std::hash<pos_t>{}(pos.x);
		hash ^= std::hash<pos_t>{}(pos.y) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
		hash ^= std::hash<pos_t>{}(pos.z) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
		return hash;
	}
};

struct RouteNode
{
	RoutePos pos;
	int64_t g = 0;
	int64_t f = 0;
	size_t parent = 0;
	bool has_parent = false;
};

struct QueueEntry
{
	int64_t f = 0;
	int64_t g = 0;
	uint64_t sequence = 0;
	size_t node = 0;
};

struct QueueLater
{
	bool operator()(const QueueEntry &left, const QueueEntry &right) const
	{
		if (left.f != right.f)
			return left.f > right.f;
		if (left.g != right.g)
			return left.g > right.g;
		return left.sequence > right.sequence;
	}
};

pos_t readPosField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const lua_Integer value = luaL_checkinteger(L, -1);
	lua_pop(L, 1);
	if (value < std::numeric_limits<pos_t>::min() ||
			value > std::numeric_limits<pos_t>::max())
		luaL_error(L, "perimeter route coordinate is outside position range");
	return static_cast<pos_t>(value);
}

RoutePos readRoutePos(lua_State *L, int spec, const char *name, bool require_y)
{
	lua_getfield(L, spec, name);
	if (!lua_istable(L, -1))
		luaL_error(L, "perimeter route %s must be a position table", name);
	const int table = lua_gettop(L);
	RoutePos pos{readPosField(L, table, "x"), 0, readPosField(L, table, "z")};
	if (require_y)
		pos.y = readPosField(L, table, "y");
	lua_pop(L, 1);
	return pos;
}

int64_t readIntegerField(lua_State *L, int spec, const char *name, int64_t fallback)
{
	lua_getfield(L, spec, name);
	if (!lua_isnumber(L, -1)) {
		lua_pop(L, 1);
		return fallback;
	}
	const lua_Number number = lua_tonumber(L, -1);
	if (!std::isfinite(number) || std::floor(number) != number ||
			number < static_cast<lua_Number>(std::numeric_limits<int64_t>::min()) ||
			number > static_cast<lua_Number>(std::numeric_limits<int64_t>::max()))
		luaL_error(L, "perimeter route %s must be an integer", name);
	lua_pop(L, 1);
	return static_cast<int64_t>(number);
}

bool occupiedAt(lua_State *L, const char *field, pos_t x, pos_t z)
{
	lua_getfield(L, 1, field);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const std::string key = std::to_string(x) + "," + std::to_string(z);
	lua_getfield(L, -1, key.c_str());
	const bool occupied = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	return occupied;
}

bool canVisit(lua_State *L, pos_t x, pos_t y, pos_t z)
{
	lua_getfield(L, 1, "can_visit");
	lua_pushinteger(L, x);
	lua_pushinteger(L, y);
	lua_pushinteger(L, z);
	lua_call(L, 3, 1);
	const bool allowed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return allowed;
}

bool endpointYOk(lua_State *L, pos_t y)
{
	lua_getfield(L, 1, "endpoint_y_ok");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return true;
	}
	lua_pushinteger(L, y);
	lua_call(L, 1, 1);
	const bool allowed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return allowed;
}

bool containsCoordinate(
		const std::vector<RouteNode> &nodes, size_t index, pos_t x, pos_t z)
{
	while (nodes[index].has_parent) {
		index = nodes[index].parent;
		if (nodes[index].pos.x == x && nodes[index].pos.z == z)
			return true;
	}
	return false;
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_plan_perimeter_side(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "can_visit");
	luaL_checktype(L, -1, LUA_TFUNCTION);
	lua_pop(L, 1);

	lua_getfield(L, 1, "axis");
	const char *axis_text = luaL_checkstring(L, -1);
	const bool x_axis = std::string_view(axis_text) == "x";
	lua_pop(L, 1);
	const RoutePos start = readRoutePos(L, 1, "start", true);
	const RoutePos goal = readRoutePos(L, 1, "goal", false);
	const pos_t base_y = readPosField(L, 1, "base_y");
	const int64_t requested_tolerance = readIntegerField(L, 1, "tolerance", 0);
	const int64_t requested_low_axis = readIntegerField(L, 1, "low_axis", 0);
	const int64_t requested_high_axis = readIntegerField(L, 1, "high_axis", 0);
	const int64_t requested_center = readIntegerField(L, 1, "center", 0);
	const int64_t requested_radius = readIntegerField(L, 1, "radius", 0);
	const int64_t expansion_limit = std::clamp<int64_t>(
			readIntegerField(L, 1, "expansion_limit", 4096), 1, 1000000);
	if (requested_tolerance < 0 || requested_radius < 0 ||
			requested_low_axis > requested_high_axis)
		return luaL_argerror(L, 1, "invalid perimeter route bounds");
	const int64_t min_y = requested_tolerance >= static_cast<int64_t>(base_y) + 32767
								  ? -32767
								  : static_cast<int64_t>(base_y) - requested_tolerance;
	const int64_t max_y = requested_tolerance >= 32766 - static_cast<int64_t>(base_y)
								  ? 32766
								  : static_cast<int64_t>(base_y) + requested_tolerance;

	const int64_t pos_min = std::numeric_limits<pos_t>::min();
	const int64_t pos_max = std::numeric_limits<pos_t>::max();
	const auto bounded_pos = [pos_min, pos_max](int64_t value) {
		return std::clamp(value, pos_min, pos_max);
	};
	const int64_t low_axis = bounded_pos(requested_low_axis);
	const int64_t high_axis = bounded_pos(requested_high_axis);
	const int64_t center = bounded_pos(requested_center);
	const int64_t radius = std::min(requested_radius, pos_max - pos_min);
	const int64_t lateral_min =
			bounded_pos(center < pos_min + radius ? pos_min : center - radius);
	const int64_t lateral_max =
			bounded_pos(center > pos_max - radius ? pos_max : center + radius);
	const int64_t min_x = x_axis ? low_axis : lateral_min;
	const int64_t max_x = x_axis ? high_axis : lateral_max;
	const int64_t min_z = x_axis ? lateral_min : low_axis;
	const int64_t max_z = x_axis ? lateral_max : high_axis;
	const int64_t start_axis = x_axis ? start.x : start.z;
	const int64_t goal_axis = x_axis ? goal.x : goal.z;
	const int64_t heuristic = std::llabs(goal_axis - start_axis) * 10;

	std::vector<RouteNode> nodes;
	nodes.push_back({start, 0, heuristic, 0, false});
	std::priority_queue<QueueEntry, std::vector<QueueEntry>, QueueLater> open;
	open.push({heuristic, 0, 0, 0});
	uint64_t sequence = 1;
	std::unordered_map<RoutePos, int64_t, RoutePosHash> best;
	best.emplace(start, 0);
	std::unordered_set<RoutePos, RoutePosHash> closed;
	int64_t expanded = 0;
	size_t destination = 0;
	bool found = false;
	constexpr pos_t directions[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};

	while (!open.empty() && expanded < expansion_limit) {
		const QueueEntry entry = open.top();
		open.pop();
		const RouteNode current = nodes[entry.node];
		const auto best_it = best.find(current.pos);
		if (best_it == best.end() || current.g != best_it->second ||
				closed.contains(current.pos))
			continue;
		closed.insert(current.pos);
		++expanded;
		if (current.pos.x == goal.x && current.pos.z == goal.z &&
				endpointYOk(L, current.pos.y)) {
			destination = entry.node;
			found = true;
			break;
		}

		for (const auto &direction : directions) {
			const int64_t x = static_cast<int64_t>(current.pos.x) + direction[0];
			const int64_t z = static_cast<int64_t>(current.pos.z) + direction[1];
			if (x < min_x || x > max_x || z < min_z || z > max_z || x < pos_min ||
					x > pos_max || z < pos_min || z > pos_max)
				continue;
			const int64_t progress = x_axis ? x : z;
			if (progress < low_axis || progress > high_axis ||
					containsCoordinate(nodes, entry.node, static_cast<pos_t>(x),
							static_cast<pos_t>(z)))
				continue;
			const bool occupied = occupiedAt(
					L, "occupied", static_cast<pos_t>(x), static_cast<pos_t>(z));
			if (occupied && !occupiedAt(L, "allowed_occupied", static_cast<pos_t>(x),
									static_cast<pos_t>(z)))
				continue;

			for (int64_t y = min_y; y <= max_y; ++y) {
				if (std::llabs(y - current.pos.y) > 1 ||
						!canVisit(L, static_cast<pos_t>(x), static_cast<pos_t>(y),
								static_cast<pos_t>(z)))
					continue;
				const RoutePos next{static_cast<pos_t>(x), static_cast<pos_t>(y),
						static_cast<pos_t>(z)};
				if (closed.contains(next))
					continue;
				const int64_t lateral =
						x_axis ? std::llabs(z - center) : std::llabs(x - center);
				const int64_t cost =
						current.g + 10 + lateral * 3 + std::llabs(y - current.pos.y) * 2;
				auto known = best.find(next);
				if (known != best.end() && cost >= known->second)
					continue;
				const int64_t remaining = std::llabs(goal_axis - (x_axis ? x : z));
				const size_t index = nodes.size();
				nodes.push_back({next, cost, cost + remaining * 10, entry.node, true});
				best[next] = cost;
				open.push({cost + remaining * 10, cost, sequence++, index});
			}
		}
	}

	if (!found) {
		lua_pushnil(L);
		lua_pushstring(
				L, expanded >= expansion_limit
						   ? "route search budget exceeded"
						   : "no safe detour fits inside the approved perimeter area");
		return 2;
	}

	std::vector<RoutePos> path;
	for (size_t index = destination;; index = nodes[index].parent) {
		path.push_back(nodes[index].pos);
		if (!nodes[index].has_parent)
			break;
	}
	lua_createtable(L, static_cast<int>(path.size()), 0);
	for (size_t i = 0; i < path.size(); ++i) {
		const RoutePos &pos = path[path.size() - i - 1];
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, pos.x);
		lua_setfield(L, -2, "x");
		lua_pushinteger(L, pos.y);
		lua_setfield(L, -2, "y");
		lua_pushinteger(L, pos.z);
		lua_setfield(L, -2, "z");
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
	return 1;
}
