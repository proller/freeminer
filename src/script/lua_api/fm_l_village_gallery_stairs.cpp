// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

namespace
{
using namespace FmVillageLua;

const int MAX_STEPS = 8;
const int MAX_COORD = 300000;
const char *STAIR = "stairs:stair_cobble";

struct Position
{
	double x = 0;
	double y = 0;
	double z = 0;
};

struct Direction
{
	const char *name;
	double x;
	double z;
	double rotation;
};

const Direction directions[] = {
		{"east", 1, 0, 0},
		{"south", 0, 1, 90},
		{"west", -1, 0, 180},
		{"north", 0, -1, 270},
};

struct SafeNodeInfo
{
	bool valid = false;
	std::string name;
	bool param2_is_number = true;
	double param2 = 0;
	bool walkable = false;
	bool buildable_to = false;
	bool damage_lte_zero = true;
	bool liquid_none = true;
};

struct RouteValidation
{
	bool ok = false;
	std::string reason;
	std::vector<std::string> terrain_nodes;
	std::vector<std::string> clearance_nodes;
	Position entry;
	Position exit;
};

struct StairsAvailability
{
	bool ok = false;
	bool has_error = false;
	std::string error;
	double count = 0;
};

struct StackScope
{
	lua_State *L;
	int top;

	explicit StackScope(lua_State *L) : L(L), top(lua_gettop(L)) {}
	~StackScope() { lua_settop(L, top); }
};

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

int pushFalseMessage(lua_State *L, const std::string &message)
{
	lua_pushboolean(L, 0);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int pushFalseValueMessage(lua_State *L, int value, const std::string &fallback)
{
	lua_pushboolean(L, 0);
	value = absoluteIndex(L, value);
	if (lua_toboolean(L, value))
		lua_pushvalue(L, value);
	else
		lua_pushlstring(L, fallback.data(), fallback.size());
	return 2;
}

bool isNil(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	return lua_isnoneornil(L, index) != 0;
}

bool fieldEqualsString(
		lua_State *L, int table, const char *name, const std::string &expected)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	bool equal = false;
	if (lua_type(L, -1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		equal = text && length == expected.size() &&
				std::equal(expected.begin(), expected.end(), text);
	}
	lua_pop(L, 1);
	return equal;
}

bool fieldStrictString(lua_State *L, int table, const char *name, std::string *out)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	bool ok = false;
	if (lua_type(L, -1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		if (out)
			out->assign(text ? text : "", length);
		ok = true;
	}
	lua_pop(L, 1);
	return ok;
}

bool strictNumberField(lua_State *L, int table, const char *name, double *value)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	const bool ok = lua_type(L, -1) == LUA_TNUMBER;
	if (ok)
		*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return ok;
}

bool strictNumberEqualsField(lua_State *L, int table, const char *name, double expected)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	const bool equal = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == expected;
	lua_pop(L, 1);
	return equal;
}

bool readOptionalNumberField(lua_State *L, int table, const char *name, double *value)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	bool ok = true;
	if (!lua_toboolean(L, -1)) {
		*value = 0;
	} else if (lua_type(L, -1) == LUA_TNUMBER) {
		*value = lua_tonumber(L, -1);
	} else {
		ok = false;
	}
	lua_pop(L, 1);
	return ok;
}

bool integerInRange(const double value, const double minimum, const double maximum)
{
	return std::isfinite(value) && std::floor(value) == value && value >= minimum &&
		   value <= maximum;
}

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool isProtected(lua_State *L, int point, int actor)
{
	point = absoluteIndex(L, point);
	actor = absoluteIndex(L, actor);
	callCoreResults(L, "is_protected", {point, actor}, 1);
	const bool protected_cell = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return protected_cell;
}

bool isProtectedPublic(lua_State *L, int point)
{
	StackScope scope(L);
	lua_pushliteral(L, "");
	const int empty = absoluteIndex(L, -1);
	return isProtected(L, point, empty);
}

const Direction *directionForRotation(double rotation)
{
	for (const Direction &direction : directions) {
		if (direction.rotation == rotation)
			return &direction;
	}
	return nullptr;
}

Position routePosition(const Position &origin, const Direction &direction, double step)
{
	return {origin.x + direction.x * step, origin.y + 1.0 - step,
			origin.z + direction.z * step};
}

bool readPositionValue(lua_State *L, const Position &position, int *out)
{
	pushPosition(L, position.x, position.y, position.z);
	*out = absoluteIndex(L, -1);
	return true;
}

bool getItemGroup(lua_State *L, const std::string &node_name, const char *group)
{
	StackScope scope(L);
	lua_pushlstring(L, node_name.data(), node_name.size());
	const int name = absoluteIndex(L, -1);
	lua_pushstring(L, group);
	const int group_value = absoluteIndex(L, -1);
	callCoreResults(L, "get_item_group", {name, group_value}, 1);
	return lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
}

bool safeNodeInfo(lua_State *L, int api, const Position &position, SafeNodeInfo *out)
{
	StackScope scope(L);
	*out = SafeNodeInfo();
	int pos = 0;
	readPositionValue(L, position, &pos);
	if (!apiCallTruthy(L, api, "is_safe_node_position", {pos}))
		return false;
	callCoreResults(L, "get_node_or_nil", {pos}, 1);
	const int node = absoluteIndex(L, -1);
	if (!lua_toboolean(L, node) || !lua_istable(L, node))
		return false;
	const std::string name = stringField(L, node, "name");
	if (name == "ignore")
		return false;
	lua_getfield(L, node, "param2");
	if (!lua_toboolean(L, -1)) {
		out->param2_is_number = true;
		out->param2 = 0;
	} else if (lua_type(L, -1) == LUA_TNUMBER) {
		out->param2_is_number = true;
		out->param2 = lua_tonumber(L, -1);
	} else {
		out->param2_is_number = false;
		out->param2 = 0;
	}
	lua_pop(L, 1);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	if (!lua_istable(L, core))
		return false;
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	if (!lua_istable(L, nodes))
		return false;
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, nodes);
	const int definition = absoluteIndex(L, -1);
	if (!lua_toboolean(L, definition) || !lua_istable(L, definition))
		return false;
	out->valid = true;
	out->name = name;
	out->walkable = truthyField(L, definition, "walkable");
	out->buildable_to = truthyField(L, definition, "buildable_to");
	out->damage_lte_zero = numberFieldOr(L, definition, "damage_per_second", 0) <= 0;
	lua_getfield(L, definition, "liquidtype");
	if (lua_isnil(L, -1)) {
		out->liquid_none = true;
	} else if (lua_type(L, -1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		out->liquid_none = text && length == 4 && std::memcmp(text, "none", 4) == 0;
	} else {
		out->liquid_none = false;
	}
	return true;
}

bool stableSupportAt(lua_State *L, int api, const Position &position)
{
	SafeNodeInfo info;
	if (!safeNodeInfo(L, api, position, &info))
		return false;
	if (!info.walkable || !info.damage_lte_zero || !info.liquid_none)
		return false;
	return getItemGroup(L, info.name, "falling_node") <= 0 &&
		   getItemGroup(L, info.name, "water") <= 0 &&
		   getItemGroup(L, info.name, "lava") <= 0;
}

bool routeArea(lua_State *L, int api, int village, int area_id, int actor,
		const Position &position)
{
	StackScope scope(L);
	int pos = 0;
	readPositionValue(L, position, &pos);
	return apiCallTruthy(L, api, "in_approved_area", {village, pos, area_id}) &&
		   apiCallTruthy(L, api, "inside_village", {village, pos}) &&
		   !isProtected(L, pos, actor) && !isProtectedPublic(L, pos);
}

bool routePath(lua_State *L, const Position &from, const Position &to)
{
	StackScope scope(L);
	if (!hasCoreFunction(L, "native_mob_has_ground_path"))
		return false;
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_has_ground_path");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return false;
	pushPosition(L, from.x, from.y, from.z);
	pushPosition(L, to.x, to.y, to.z);
	lua_pushnumber(L, 1);
	lua_pushnumber(L, 1);
	if (lua_pcall(L, 4, 1, 0) != 0)
		return false;
	return lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
}

bool protectedNodeLight(lua_State *L, const Position &sample, double *light_out)
{
	StackScope scope(L);
	if (!hasCoreFunction(L, "get_node_light"))
		return false;
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_node_light");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return false;
	pushPosition(L, sample.x, sample.y, sample.z);
	lua_pushnumber(L, 0);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return false;
	if (lua_type(L, -1) != LUA_TNUMBER)
		return false;
	*light_out = lua_tonumber(L, -1);
	return true;
}

bool param2EqualsNumber(const SafeNodeInfo &info, double expected)
{
	return info.param2_is_number && info.param2 == expected;
}

bool param2EqualsFieldRaw(
		lua_State *L, const SafeNodeInfo &info, int table, const char *name)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	bool equal = false;
	if (lua_type(L, -1) == LUA_TNUMBER)
		equal = info.param2_is_number && info.param2 == lua_tonumber(L, -1);
	lua_pop(L, 1);
	return equal;
}

bool param2EqualsFieldOrZero(
		lua_State *L, const SafeNodeInfo &info, int table, const char *name)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	bool equal = false;
	if (!lua_toboolean(L, -1)) {
		equal = param2EqualsNumber(info, 0);
	} else if (lua_type(L, -1) == LUA_TNUMBER) {
		equal = info.param2_is_number && info.param2 == lua_tonumber(L, -1);
	}
	lua_pop(L, 1);
	return equal;
}

int reserveSlot(lua_State *L)
{
	lua_pushnil(L);
	return absoluteIndex(L, -1);
}

void assignSlot(lua_State *L, int slot, int value)
{
	value = absoluteIndex(L, value);
	lua_pushvalue(L, value);
	lua_replace(L, slot);
}

int lookupProject(lua_State *L, int village, int project_id)
{
	village = absoluteIndex(L, village);
	project_id = absoluteIndex(L, project_id);
	const int base = lua_gettop(L);
	lua_pushnil(L);
	const int slot = base + 1;
	if (lua_toboolean(L, village) && lua_istable(L, village)) {
		lua_getfield(L, village, "projects");
		const int projects = absoluteIndex(L, -1);
		if (lua_toboolean(L, projects) && lua_istable(L, projects)) {
			lua_pushvalue(L, project_id);
			lua_gettable(L, projects);
			const int project = absoluteIndex(L, -1);
			if (lua_toboolean(L, project) && lua_istable(L, project)) {
				lua_pushvalue(L, project);
				lua_replace(L, slot);
			}
		}
	}
	lua_settop(L, slot);
	return slot;
}

bool readDirectionRotation(lua_State *L, int project, const Direction **out)
{
	double rotation = 0;
	if (!readOptionalNumberField(L, project, "rotation", &rotation))
		return false;
	const Direction *direction = directionForRotation(rotation);
	if (!direction)
		return false;
	*out = direction;
	return true;
}

RouteValidation validateRoute(lua_State *L, int api, int village, int area,
		const Position &origin, const Direction &direction, int steps,
		bool collect_terrain)
{
	StackScope scope(L);
	RouteValidation validation;
	auto fail = [&](const char *reason) {
		validation.ok = false;
		validation.reason = reason;
		return validation;
	};
	int area_id = 0, actor = 0;
	lua_getfield(L, area, "id");
	area_id = absoluteIndex(L, -1);
	lua_getfield(L, area, "actor");
	actor = absoluteIndex(L, -1);
	const Position entry{origin.x, origin.y + 1, origin.z};
	const Position entry_head{entry.x, entry.y + 1, entry.z};
	const Position entry_support{origin.x, origin.y, origin.z};
	const Position exit_support{origin.x + direction.x * (steps + 1.0), origin.y - steps,
			origin.z + direction.z * (steps + 1.0)};
	const Position exit{exit_support.x, exit_support.y + 1, exit_support.z};
	const Position exit_head{exit.x, exit.y + 1, exit.z};
	const Position landings[] = {
			entry, entry_head, entry_support, exit, exit_head, exit_support};
	for (const Position &position : landings) {
		if (!routeArea(L, api, village, area_id, actor, position))
			return fail("stairway entrance or exit leaves the approved stone area");
	}
	SafeNodeInfo entry_node, entry_head_node, exit_node, exit_head_node;
	const bool landings_ok =
			safeNodeInfo(L, api, entry, &entry_node) && entry_node.name == "air" &&
			safeNodeInfo(L, api, entry_head, &entry_head_node) &&
			entry_head_node.name == "air" && safeNodeInfo(L, api, exit, &exit_node) &&
			exit_node.name == "air" && safeNodeInfo(L, api, exit_head, &exit_head_node) &&
			exit_head_node.name == "air" && stableSupportAt(L, api, entry_support) &&
			stableSupportAt(L, api, exit_support);
	if (!landings_ok)
		return fail("stairway landings need clear headroom and stable floors");
	std::unordered_set<std::string> terrain_seen, clearance_seen;
	const double min_y = origin.y + 1.0 - steps;
	for (int index = 1; index <= steps; ++index) {
		const Position target = routePosition(origin, direction, index);
		const Position support{target.x, target.y - 1, target.z};
		const Position head{target.x, target.y + 1, target.z};
		const Position head_top{target.x, target.y + 2, target.z};
		const Position cells[] = {target, support, head, head_top};
		for (const Position &position : cells) {
			if (!routeArea(L, api, village, area_id, actor, position))
				return fail(
						"stairway leaves the approved stone area or enters a protected cell");
		}
		SafeNodeInfo node, support_node, head_node, head_top_node;
		const bool stair_ok = safeNodeInfo(L, api, target, &node) && node.name == "air" &&
							  safeNodeInfo(L, api, support, &support_node) &&
							  stableSupportAt(L, api, support) &&
							  safeNodeInfo(L, api, head, &head_node) &&
							  head_node.name == "air" &&
							  safeNodeInfo(L, api, head_top, &head_top_node) &&
							  head_top_node.name == "air";
		if (!stair_ok)
			return fail(
					"each stair needs a loaded air cell, clear headroom, and stable support");
		if (collect_terrain) {
			for (double y = min_y; y <= target.y - 1.0; y += 1.0) {
				const Position below{target.x, y, target.z};
				if (!routeArea(L, api, village, area_id, actor, below))
					return fail("stairway foundation volume leaves the approved area");
				SafeNodeInfo below_node;
				if (!safeNodeInfo(L, api, below, &below_node))
					return fail("stairway foundation is not fully loaded");
				if (!below_node.buildable_to) {
					if (!stableSupportAt(L, api, below))
						return fail("stairway foundation contains unsafe terrain");
					if (terrain_seen.insert(below_node.name).second)
						validation.terrain_nodes.push_back(below_node.name);
				}
			}
			for (double y = target.y + 3.0; y <= origin.y; y += 1.0) {
				const Position above{target.x, y, target.z};
				if (!routeArea(L, api, village, area_id, actor, above))
					return fail("stairway clearance volume leaves the approved area");
				SafeNodeInfo above_node;
				if (!safeNodeInfo(L, api, above, &above_node))
					return fail("stairway clearance is not fully loaded");
				if (!above_node.buildable_to) {
					if (!stableSupportAt(L, api, above))
						return fail("stairway clearance contains unsafe terrain");
					if (clearance_seen.insert(above_node.name).second)
						validation.clearance_nodes.push_back(above_node.name);
				}
			}
		}
	}
	if (validation.terrain_nodes.size() > 32 || validation.clearance_nodes.size() > 32)
		return fail("stairway uses too many terrain node types");
	if (!routePath(L, entry, exit) || !routePath(L, exit, entry))
		return fail("native pathfinder cannot walk the route in both directions");
	validation.ok = true;
	validation.entry = entry;
	validation.exit = exit;
	return validation;
}

int validateGalleryStairwayProject(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	luaL_checkstack(L, 64, "gallery stairs");
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int village = 1, project = 2;
	std::string gallery_area;
	double route_steps = 0;
	if (!fieldStrictString(L, project, "gallery_area", &gallery_area) ||
			!strictNumberField(L, project, "gallery_route_steps", &route_steps) ||
			!integerInRange(route_steps, 1, MAX_STEPS)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_pushlstring(L, gallery_area.data(), gallery_area.size());
	const int area_name = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, area_name}, 1);
	const int area = absoluteIndex(L, -1);
	if (!lua_toboolean(L, area) || !lua_istable(L, area) ||
			!fieldEqualsString(L, area, "kind", "stone") ||
			!fieldEqualsField(L, area, "actor", project, "actor")) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const Direction *direction = nullptr;
	if (!readDirectionRotation(L, project, &direction)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	double current_step = 0;
	if (lua_type(L, 3) == LUA_TNUMBER) {
		current_step = lua_tonumber(L, 3);
	} else {
		lua_getfield(L, project, "next_step");
		const bool next_truthy = lua_toboolean(L, -1) != 0;
		if (next_truthy) {
			if (lua_type(L, -1) != LUA_TNUMBER) {
				lua_pushboolean(L, 0);
				return 1;
			}
			current_step = lua_tonumber(L, -1);
		} else {
			current_step = route_steps + 1.0;
		}
		lua_pop(L, 1);
	}
	if (!integerInRange(current_step, 1, route_steps + 1)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, project, "origin");
	const int origin_table = absoluteIndex(L, -1);
	Position origin;
	if (!lua_istable(L, origin_table) ||
			!readPosition(L, origin_table, &origin.x, &origin.y, &origin.z)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, area, "id");
	const int area_id = absoluteIndex(L, -1);
	lua_getfield(L, project, "actor");
	const int actor = absoluteIndex(L, -1);
	const bool repair = truthyField(L, project, "repair");
	const int steps = static_cast<int>(route_steps);
	for (int index = 1; index <= steps; ++index) {
		if (repair && index > current_step)
			break;
		const Position stair = routePosition(origin, *direction, index);
		const Position support{stair.x, stair.y - 1, stair.z};
		const Position head{stair.x, stair.y + 1, stair.z};
		const Position head_top{stair.x, stair.y + 2, stair.z};
		if (!routeArea(L, api, village, area_id, actor, stair) ||
				!routeArea(L, api, village, area_id, actor, support) ||
				!routeArea(L, api, village, area_id, actor, head) ||
				!stableSupportAt(L, api, support)) {
			lua_pushboolean(L, 0);
			return 1;
		}
		SafeNodeInfo node;
		if (!safeNodeInfo(L, api, stair, &node)) {
			lua_pushboolean(L, 0);
			return 1;
		}
		if (repair) {
			if (index < current_step) {
				if (node.name != STAIR ||
						!param2EqualsFieldRaw(L, node, project, "gallery_stair_param2")) {
					lua_pushboolean(L, 0);
					return 1;
				}
			} else if (node.name != "air") {
				if (node.name != STAIR ||
						!param2EqualsFieldRaw(L, node, project, "gallery_stair_param2")) {
					lua_pushboolean(L, 0);
					return 1;
				}
			}
		} else {
			const std::string expected_name = index < current_step ? STAIR : "air";
			const bool expected_param2 =
					index < current_step ? param2EqualsFieldOrZero(L, node, project,
												   "gallery_stair_param2")
										 : param2EqualsNumber(node, 0);
			if (node.name != expected_name || !expected_param2) {
				lua_pushboolean(L, 0);
				return 1;
			}
		}
		SafeNodeInfo head_node, head_top_node;
		if (!safeNodeInfo(L, api, head, &head_node) || head_node.name != "air" ||
				!safeNodeInfo(L, api, head_top, &head_top_node) ||
				head_top_node.name != "air") {
			lua_pushboolean(L, 0);
			return 1;
		}
	}
	const Position entry{origin.x, origin.y + 1, origin.z};
	const Position entry_head{entry.x, entry.y + 1, entry.z};
	const Position entry_support{origin.x, origin.y, origin.z};
	const Position entry_positions[] = {entry, entry_head, entry_support};
	for (const Position &position : entry_positions) {
		if (!routeArea(L, api, village, area_id, actor, position)) {
			lua_pushboolean(L, 0);
			return 1;
		}
	}
	SafeNodeInfo entry_node, entry_top;
	if (!safeNodeInfo(L, api, entry, &entry_node) || entry_node.name != "air" ||
			!safeNodeInfo(L, api, entry_head, &entry_top) || entry_top.name != "air" ||
			!stableSupportAt(L, api, entry_support)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	if (repair && current_step <= route_steps) {
		const Position landing =
				current_step == 1 ? entry
								  : routePosition(origin, *direction, current_step - 1);
		const bool ok = routePath(L, entry, landing) && routePath(L, landing, entry);
		lua_pushboolean(L, ok ? 1 : 0);
		return 1;
	}
	const Position exit_support{origin.x + direction->x * (route_steps + 1.0),
			origin.y - route_steps, origin.z + direction->z * (route_steps + 1.0)};
	const Position exit{exit_support.x, exit_support.y + 1, exit_support.z};
	const Position exit_head{exit.x, exit.y + 1, exit.z};
	const Position exit_positions[] = {exit, exit_head, exit_support};
	for (const Position &position : exit_positions) {
		if (!routeArea(L, api, village, area_id, actor, position)) {
			lua_pushboolean(L, 0);
			return 1;
		}
	}
	SafeNodeInfo exit_node, exit_top;
	const bool ok = safeNodeInfo(L, api, exit, &exit_node) && exit_node.name == "air" &&
					safeNodeInfo(L, api, exit_head, &exit_top) &&
					exit_top.name == "air" && stableSupportAt(L, api, exit_support) &&
					routePath(L, entry, exit) && routePath(L, exit, entry);
	lua_pushboolean(L, ok ? 1 : 0);
	return 1;
}

bool galleryProjectIdValid(lua_State *L, int index)
{
	std::string text;
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	std::size_t length = 0;
	const char *value = lua_tolstring(L, index, &length);
	if (!value || length == 0)
		return false;
	for (std::size_t i = 0; i < length; ++i) {
		if (!std::isdigit(static_cast<unsigned char>(value[i])))
			return false;
	}
	return true;
}

int galleryStairwayExitMatches(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	luaL_checkstack(L, 64, "gallery stairs");
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	if (!lua_istable(L, 1) || !galleryProjectIdValid(L, 2) || !lua_istable(L, 5)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int project = lookupProject(L, 1, 2);
	if (!lua_toboolean(L, project) || !lua_istable(L, project) ||
			!fieldEqualsString(L, project, "managed_adapter", "gallery_stairway") ||
			truthyField(L, project, "gallery_route_closed") ||
			!truthyField(L, project, "complete") ||
			!fieldEqualsValue(L, project, "gallery_area", 3) ||
			!fieldEqualsValue(L, project, "actor", 4)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	double route_steps = 0;
	if (!strictNumberField(L, project, "gallery_route_steps", &route_steps)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_pushnumber(L, route_steps + 1.0);
	const int check_step = absoluteIndex(L, -1);
	callApiResults(
			L, api, "validate_gallery_stairway_project", {1, project, check_step}, 1);
	const bool validated = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!validated) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const Direction *direction = nullptr;
	if (!readDirectionRotation(L, project, &direction)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, project, "origin");
	const int origin_table = absoluteIndex(L, -1);
	Position origin;
	if (!lua_istable(L, origin_table) ||
			!readPosition(L, origin_table, &origin.x, &origin.y, &origin.z)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const double exit_x = origin.x + direction->x * (route_steps + 1.0);
	const double exit_y = origin.y - route_steps;
	const double exit_z = origin.z + direction->z * (route_steps + 1.0);
	const bool ok = strictNumberEqualsField(L, 5, "x", exit_x) &&
					strictNumberEqualsField(L, 5, "y", exit_y) &&
					strictNumberEqualsField(L, 5, "z", exit_z);
	lua_pushboolean(L, ok ? 1 : 0);
	return 1;
}

int galleryStairwayReturnPosition(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	luaL_checkstack(L, 64, "gallery stairs");
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	callApiResults(L, api, "gallery_stairway_exit_matches", {1, 2, 3, 4, 5}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int project = lookupProject(L, 1, 2);
	lua_getfield(L, project, "origin");
	const int origin_table = absoluteIndex(L, -1);
	Position origin;
	if (!lua_istable(L, origin_table) ||
			!readPosition(L, origin_table, &origin.x, &origin.y, &origin.z)) {
		lua_pushnil(L);
		return 1;
	}
	pushPosition(L, origin.x, origin.y + 1, origin.z);
	return 1;
}

int galleryStairwayLightValid(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	luaL_checkstack(L, 64, "gallery stairs");
	if (lua_gettop(L) < 7)
		lua_settop(L, 7);
	callApiResults(L, api, "gallery_stairway_return_position", {1, 2, 3, 4, 5}, 1);
	const int entry = absoluteIndex(L, -1);
	if (!lua_toboolean(L, entry) || !lua_istable(L, entry) ||
			!hasCoreFunction(L, "get_node_light") || lua_type(L, 6) != LUA_TNUMBER) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const double minimum = lua_tonumber(L, 6);
	if (minimum < 0 || minimum > 14 ||
			(!isNil(L, 7) && (lua_type(L, 7) != LUA_TNUMBER || lua_tonumber(L, 7) < 0 ||
									 lua_tonumber(L, 7) > 15))) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const double spawn_minimum =
			!isNil(L, 7) && lua_toboolean(L, 7) ? lua_tonumber(L, 7) : minimum;
	const int project = lookupProject(L, 1, 2);
	const Direction *direction = nullptr;
	if (!lua_toboolean(L, project) || !lua_istable(L, project) ||
			!readDirectionRotation(L, project, &direction)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	Position entry_pos;
	if (!readPosition(L, entry, &entry_pos.x, &entry_pos.y, &entry_pos.z)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	double route_steps_number = 0;
	if (!strictNumberField(L, project, "gallery_route_steps", &route_steps_number) ||
			!integerInRange(route_steps_number, 1, MAX_STEPS)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int route_steps = static_cast<int>(route_steps_number);
	lua_getfield(L, project, "origin");
	const int origin_table = absoluteIndex(L, -1);
	Position origin;
	if (!lua_istable(L, origin_table) ||
			!readPosition(L, origin_table, &origin.x, &origin.y, &origin.z)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	struct Sample
	{
		Position pos;
		double minimum;
	};
	std::vector<Sample> samples;
	samples.push_back({{entry_pos.x, entry_pos.y, entry_pos.z}, spawn_minimum});
	samples.push_back({{entry_pos.x, entry_pos.y + 1, entry_pos.z}, minimum});
	for (int index = 1; index <= route_steps; ++index) {
		const Position stair = routePosition(origin, *direction, index);
		samples.push_back({{stair.x, stair.y + 1, stair.z}, spawn_minimum});
		samples.push_back({{stair.x, stair.y + 2, stair.z}, minimum});
	}
	const Position exit{origin.x + direction->x * (route_steps + 1.0),
			origin.y - route_steps + 1, origin.z + direction->z * (route_steps + 1.0)};
	samples.push_back({{exit.x, exit.y, exit.z}, spawn_minimum});
	samples.push_back({{exit.x, exit.y + 1, exit.z}, minimum});
	for (const Sample &check : samples) {
		SafeNodeInfo node;
		if (!safeNodeInfo(L, api, check.pos, &node)) {
			lua_pushboolean(L, 0);
			pushPosition(L, check.pos.x, check.pos.y, check.pos.z);
			return 2;
		}
		double light = 0;
		if (!protectedNodeLight(L, check.pos, &light) || light < check.minimum) {
			lua_pushboolean(L, 0);
			pushPosition(L, check.pos.x, check.pos.y, check.pos.z);
			return 2;
		}
	}
	lua_pushboolean(L, 1);
	return 1;
}

int validateGalleryStairwayStanding(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	luaL_checkstack(L, 64, "gallery stairs");
	if (lua_gettop(L) < 6)
		lua_settop(L, 6);
	if (!lua_istable(L, 2) || lua_type(L, 3) != LUA_TNUMBER) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int project = 2;
	double route_steps = 0;
	double step_index = 0;
	if (!strictNumberField(L, project, "gallery_route_steps", &route_steps) ||
			!integerInRange(route_steps, 1, MAX_STEPS)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	step_index = lua_tonumber(L, 3);
	if (!integerInRange(step_index, 1, route_steps)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	std::string gallery_area;
	if (!fieldStrictString(L, project, "gallery_area", &gallery_area)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_pushlstring(L, gallery_area.data(), gallery_area.size());
	const int area_name = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {1, area_name}, 1);
	const int area = absoluteIndex(L, -1);
	if (!lua_toboolean(L, area) || !lua_istable(L, area) ||
			!fieldEqualsString(L, area, "kind", "stone") ||
			!fieldEqualsValue(L, area, "actor", 5)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const Direction *direction = nullptr;
	if (!readDirectionRotation(L, project, &direction)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, project, "origin");
	const int origin_table = absoluteIndex(L, -1);
	Position origin;
	if (!lua_istable(L, origin_table) ||
			!readPosition(L, origin_table, &origin.x, &origin.y, &origin.z)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const Position expected = step_index == 1
									  ? Position{origin.x, origin.y + 1, origin.z}
									  : routePosition(origin, *direction, step_index - 1);
	if (!lua_toboolean(L, 4) || !lua_istable(L, 4) || !lua_toboolean(L, 6) ||
			!lua_istable(L, 6) || !strictNumberEqualsField(L, 4, "x", expected.x) ||
			!strictNumberEqualsField(L, 4, "y", expected.y) ||
			!strictNumberEqualsField(L, 4, "z", expected.z)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_pushnumber(L, 2.5);
	const int near_distance = absoluteIndex(L, -1);
	if (!apiCallTruthy(L, api, "near", {4, 6, near_distance})) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, area, "id");
	const int area_id = absoluteIndex(L, -1);
	if (!routeArea(L, api, 1, area_id, 5, expected)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	Position work;
	if (!readPosition(L, 6, &work.x, &work.y, &work.z) ||
			!routeArea(L, api, 1, area_id, 5, work)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	SafeNodeInfo feet;
	if (!safeNodeInfo(L, api, expected, &feet)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const Position below{expected.x, expected.y - 1, expected.z};
	const Position head{expected.x, expected.y + 1, expected.z};
	const Position head_top{expected.x, expected.y + 2, expected.z};
	SafeNodeInfo head_info, head_top_info;
	if (stableSupportAt(L, api, below) == false ||
			!safeNodeInfo(L, api, head, &head_info) ||
			!safeNodeInfo(L, api, head_top, &head_top_info)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	bool ok = false;
	if (step_index == 1) {
		ok = feet.name == "air" && head_info.name == "air" && head_top_info.name == "air";
	} else {
		ok = feet.name == STAIR &&
			 param2EqualsFieldRaw(L, feet, project, "gallery_stair_param2") &&
			 head_info.name == "air" && head_top_info.name == "air";
	}
	lua_pushboolean(L, ok ? 1 : 0);
	return 1;
}

int findGalleryStairwayStanding(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	luaL_checkstack(L, 64, "gallery stairs");
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	callApiResults(L, api, "validate_gallery_stairway_project", {1, 2, 3}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int project = 2;
	const bool step_one = lua_type(L, 3) == LUA_TNUMBER && lua_tonumber(L, 3) == 1.0;
	lua_getfield(L, project, "origin");
	const int origin_table = absoluteIndex(L, -1);
	Position origin;
	if (!lua_istable(L, origin_table) ||
			!readPosition(L, origin_table, &origin.x, &origin.y, &origin.z)) {
		lua_pushnil(L);
		return 1;
	}
	Position position;
	if (step_one) {
		position = {origin.x, origin.y + 1, origin.z};
	} else {
		const Direction *direction = nullptr;
		if (!readDirectionRotation(L, project, &direction)) {
			lua_pushnil(L);
			return 1;
		}
		const double step_index = lua_type(L, 3) == LUA_TNUMBER ? lua_tonumber(L, 3) : 0;
		position = routePosition(origin, *direction, step_index - 1);
		SafeNodeInfo previous;
		if (!safeNodeInfo(L, api, position, &previous) || previous.name != STAIR ||
				!param2EqualsFieldRaw(L, previous, project, "gallery_stair_param2")) {
			lua_pushnil(L);
			return 1;
		}
	}
	std::string gallery_area;
	if (!fieldStrictString(L, project, "gallery_area", &gallery_area)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, gallery_area.data(), gallery_area.size());
	const int area_name = absoluteIndex(L, -1);
	pushPosition(L, position.x, position.y, position.z);
	const int position_value = absoluteIndex(L, -1);
	if (!routeArea(L, api, 1, area_name, 5, position)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, position_value);
	return 1;
}

bool parseIntegerToken(const std::string &token, bool allow_negative, double minimum,
		double maximum, double *out)
{
	if (token.empty())
		return false;
	std::size_t index = 0;
	if (allow_negative && token[0] == '-') {
		if (token.size() == 1)
			return false;
		index = 1;
	}
	for (; index < token.size(); ++index) {
		if (!std::isdigit(static_cast<unsigned char>(token[index])))
			return false;
	}
	char *end = nullptr;
	const double value = std::strtod(token.c_str(), &end);
	if (!end || *end != '\0' || !std::isfinite(value) || value < minimum ||
			value > maximum)
		return false;
	if (out)
		*out = value;
	return true;
}

std::vector<std::string> splitWhitespace(const std::string &text)
{
	std::vector<std::string> parts;
	std::size_t index = 0;
	while (index < text.size()) {
		while (index < text.size() &&
				std::isspace(static_cast<unsigned char>(text[index])))
			++index;
		if (index >= text.size())
			break;
		const std::size_t start = index;
		while (index < text.size() &&
				!std::isspace(static_cast<unsigned char>(text[index])))
			++index;
		parts.push_back(text.substr(start, index - start));
	}
	return parts;
}

std::string numberText(double value)
{
	if (std::isfinite(value) && std::floor(value) == value &&
			std::fabs(value) < 9007199254740992.0)
		return std::to_string(static_cast<long long>(value));
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "%.14g", value);
	return std::string(buffer);
}

std::string valueString(lua_State *L, int index)
{
	return luaValueString(L, index);
}

bool coreStairReady(lua_State *L)
{
	StackScope scope(L);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	if (!lua_istable(L, core))
		return false;
	lua_getfield(L, core, "registered_items");
	const int items = absoluteIndex(L, -1);
	if (!lua_istable(L, items))
		return false;
	lua_pushlstring(L, STAIR, std::char_traits<char>::length(STAIR));
	lua_gettable(L, items);
	if (!lua_toboolean(L, -1))
		return false;
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	if (!lua_istable(L, nodes))
		return false;
	lua_pushlstring(L, STAIR, std::char_traits<char>::length(STAIR));
	lua_gettable(L, nodes);
	const int definition = absoluteIndex(L, -1);
	if (!lua_toboolean(L, definition) || !lua_istable(L, definition) ||
			!fieldEqualsString(L, definition, "paramtype2", "facedir"))
		return false;
	lua_getfield(L, core, "dir_to_facedir");
	return lua_isfunction(L, -1) != 0;
}

bool coreDirToFacedir(lua_State *L, double x, double z, double *out)
{
	StackScope scope(L);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	if (!lua_istable(L, core))
		return false;
	lua_getfield(L, core, "dir_to_facedir");
	if (!lua_isfunction(L, -1))
		return false;
	pushPosition(L, x, 0, z);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return false;
	if (lua_type(L, -1) != LUA_TNUMBER)
		return false;
	const double value = lua_tonumber(L, -1);
	if (value < 0 || value > 3)
		return false;
	*out = value;
	return true;
}

StairsAvailability availableStairs(lua_State *L, int api, int village_id, int actor)
{
	StackScope scope(L);
	StairsAvailability result;
	village_id = absoluteIndex(L, village_id);
	actor = absoluteIndex(L, actor);
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 2);
	const int stock_error = absoluteIndex(L, -1);
	const int stacks = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stacks)) {
		result.has_error = lua_toboolean(L, stock_error) != 0;
		if (result.has_error)
			result.error = valueString(L, stock_error);
		return result;
	}
	callApiResults(L, api, "get_stockpile_slot_locks", {village_id, actor}, 2);
	const int lock_error = absoluteIndex(L, -1);
	const int locked = absoluteIndex(L, -2);
	if (!lua_toboolean(L, locked)) {
		result.has_error = lua_toboolean(L, lock_error) != 0;
		if (result.has_error)
			result.error = valueString(L, lock_error);
		return result;
	}
	double count = 0;
	if (lua_istable(L, stacks)) {
		for (std::size_t index = 1, total = lua_objlen(L, stacks); index <= total;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, stacks, static_cast<lua_Integer>(index));
			const int value = absoluteIndex(L, -1);
			bool locked_slot = false;
			if (lua_istable(L, locked)) {
				lua_pushnumber(L, static_cast<double>(index));
				lua_gettable(L, locked);
				locked_slot = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
			if (!locked_slot && pushLuaItemStack(L, value)) {
				const std::string name = luaItemStackName(L, -1);
				const double amount = luaItemStackCount(L, -1);
				if (name == STAIR)
					count += amount;
				lua_pop(L, 1);
			}
			lua_settop(L, loop_top);
		}
	}
	result.ok = true;
	result.count = count;
	return result;
}

int galleryStairProjectCallback(lua_State *L)
{
	luaL_checkstack(L, 32, "gallery stair callback");
	const int ctx = lua_upvalueindex(1);
	if (lua_type(L, 1) != LUA_TTABLE)
		luaL_error(L, "gallery stair project village expected");
	lua_pushvalue(L, 2);
	lua_setfield(L, ctx, "project_id");
	lua_getfield(L, 1, "projects");
	const int projects = absoluteIndex(L, -1);
	if (lua_toboolean(L, projects) && lua_istable(L, projects)) {
		lua_pushvalue(L, 2);
		lua_gettable(L, projects);
		const int project = absoluteIndex(L, -1);
		if (lua_toboolean(L, project) && lua_istable(L, project)) {
			lua_getfield(L, ctx, "area_id");
			lua_setfield(L, project, "gallery_area");
			lua_getfield(L, ctx, "steps");
			lua_setfield(L, project, "gallery_route_steps");
			lua_getfield(L, ctx, "placed_param2");
			lua_setfield(L, project, "gallery_stair_param2");
		}
	}
	lua_pushboolean(L, 1);
	return 1;
}

int galleryStairsCommand(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	luaL_checkstack(L, 128, "gallery stairs command");
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	if (lua_type(L, 2) != LUA_TSTRING)
		return pushFalseMessage(L,
				"Usage: /village_gallery_stairs <village> <stone_area> "
				"<floor_x> <floor_y> <floor_z> "
				"<east|south|west|north> <steps 1-8>");
	const std::vector<std::string> args = splitWhitespace(valueString(L, 2));
	const std::string usage =
			"Usage: /village_gallery_stairs <village> <stone_area> "
			"<floor_x> <floor_y> <floor_z> <east|south|west|north> <steps 1-8>";
	if (args.size() != 7)
		return pushFalseMessage(L, usage);
	double floor_x = 0, floor_y = 0, floor_z = 0, steps_value = 0;
	if (!parseIntegerToken(args[2], true, -MAX_COORD, MAX_COORD, &floor_x) ||
			!parseIntegerToken(args[3], true, -MAX_COORD, MAX_COORD, &floor_y) ||
			!parseIntegerToken(args[4], true, -MAX_COORD, MAX_COORD, &floor_z) ||
			!parseIntegerToken(args[6], false, 0, MAX_STEPS, &steps_value) ||
			steps_value < 1 || steps_value > MAX_STEPS)
		return pushFalseMessage(L, usage);
	const Direction *direction = nullptr;
	for (const Direction &candidate : directions) {
		if (args[5] == candidate.name) {
			direction = &candidate;
			break;
		}
	}
	if (!direction)
		return pushFalseMessage(L, usage);
	const int steps = static_cast<int>(steps_value);
	const Position floor{floor_x, floor_y, floor_z};
	if (!coreStairReady(L))
		return pushFalseMessage(L, "Cobble stairs with facedir support are required");
	lua_pushlstring(L, args[0].data(), args[0].size());
	const int village_id_value = absoluteIndex(L, -1);
	callApiResults(L, api, "get", {village_id_value}, 2);
	const int load_error = absoluteIndex(L, -1);
	const int village = absoluteIndex(L, -2);
	if (!lua_toboolean(L, village))
		return pushFalseValueMessage(L, load_error, "Unknown village");
	lua_pushlstring(L, args[1].data(), args[1].size());
	const int area_name = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, area_name}, 1);
	const int area = absoluteIndex(L, -1);
	if (!lua_toboolean(L, area) || !lua_istable(L, area) ||
			!fieldEqualsString(L, area, "kind", "stone"))
		return pushFalseMessage(L, "Select an approved stone resource area");
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	if (lua_toboolean(L, projects) && lua_istable(L, projects)) {
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, value_top);
			const bool unfinished = lua_istable(L, project) &&
									fieldEqualsString(L, project, "managed_adapter",
											"gallery_stairway") &&
									!truthyField(L, project, "complete");
			lua_settop(L, value_top - 1);
			if (unfinished)
				return pushFalseMessage(L,
						"This village already has an unfinished gallery "
						"stairway project");
		}
	}
	double param2 = 0, placed_param2 = 0;
	if (!coreDirToFacedir(L, -1, 0, &param2) ||
			!coreDirToFacedir(L, -direction->x, -direction->z, &placed_param2))
		return pushFalseMessage(L, "Could not determine cobble stair orientation");
	lua_getfield(L, area, "actor");
	const int actor = absoluteIndex(L, -1);
	lua_getfield(L, area, "id");
	const int area_id = absoluteIndex(L, -1);
	const RouteValidation validation =
			validateRoute(L, api, village, area, floor, *direction, steps, true);
	if (!validation.ok)
		return pushFalseMessage(L, validation.reason);
	const StairsAvailability available = availableStairs(L, api, village_id_value, actor);
	if (!available.ok) {
		lua_pushboolean(L, 0);
		if (available.has_error)
			lua_pushlstring(L, available.error.data(), available.error.size());
		else
			lua_pushliteral(L, "Stockpile unavailable");
		return 2;
	}
	const std::string steps_text = numberText(steps_value);
	if (available.count < steps_value) {
		return pushFalseMessage(L, "Stairway needs " + steps_text +
										   " unlocked stairs; stockpile has " +
										   numberText(available.count));
	}
	const std::string template_id = "gallery_stairs_" + steps_text;
	lua_createtable(L, 0, 5);
	const int definition = absoluteIndex(L, -1);
	setNumberField(L, definition, "version", 1);
	setStringField(L, definition, "title", "Surveyed gallery stairway");
	auto pushStringArray = [&](const char *field,
								   const std::vector<std::string> &values) {
		lua_createtable(L, static_cast<int>(values.size()), 0);
		const int array = absoluteIndex(L, -1);
		for (std::size_t i = 0; i < values.size(); ++i) {
			lua_pushlstring(L, values[i].data(), values[i].size());
			lua_rawseti(L, array, static_cast<lua_Integer>(i + 1));
		}
		lua_setfield(L, definition, field);
	};
	pushStringArray("terrain_below_nodes", validation.terrain_nodes);
	pushStringArray("terrain_above_nodes", validation.clearance_nodes);
	lua_createtable(L, steps, 0);
	const int definition_steps = absoluteIndex(L, -1);
	for (int index = 1; index <= steps; ++index) {
		lua_createtable(L, 0, 6);
		const int entry = absoluteIndex(L, -1);
		pushPosition(L, index, 1 - index, 0);
		lua_setfield(L, entry, "pos");
		pushPosition(L, index, -index, 0);
		lua_setfield(L, entry, "support");
		setNumberField(L, entry, "max_down", 1);
		lua_pushlstring(L, STAIR, std::char_traits<char>::length(STAIR));
		lua_setfield(L, entry, "item");
		lua_createtable(L, 0, 2);
		const int node = absoluteIndex(L, -1);
		lua_pushlstring(L, STAIR, std::char_traits<char>::length(STAIR));
		lua_setfield(L, node, "name");
		setNumberField(L, node, "param2", param2);
		lua_setfield(L, entry, "node");
		lua_createtable(L, 0, 1);
		const int expected = absoluteIndex(L, -1);
		setStringField(L, expected, "name", "air");
		lua_setfield(L, entry, "expected");
		lua_rawseti(L, definition_steps, index);
	}
	lua_setfield(L, definition, "steps");
	lua_pushlstring(L, template_id.data(), template_id.size());
	const int template_value = absoluteIndex(L, -1);
	callApiResults(L, api, "get_template_bounds", {template_value, 0, definition}, 1);
	if (!lua_toboolean(L, -1)) {
		callApiResults(
				L, api, "register_build_template", {template_value, definition}, 2);
		const int register_error = absoluteIndex(L, -1);
		const int registered = absoluteIndex(L, -2);
		if (!lua_toboolean(L, registered))
			return pushFalseValueMessage(
					L, register_error, "Could not register stairway template");
	}
	pushPosition(L, floor.x, floor.y, floor.z);
	const int floor_value = absoluteIndex(L, -1);
	lua_getfield(L, area, "actor");
	const int area_actor = absoluteIndex(L, -1);
	lua_pushnumber(L, direction->rotation);
	const int rotation_value = absoluteIndex(L, -1);
	callApiResults(L, api, "check_build_site",
			{village, template_value, floor_value, area_actor, rotation_value}, 2);
	const int site_error = absoluteIndex(L, -1);
	const int clear = absoluteIndex(L, -2);
	if (!lua_toboolean(L, clear))
		return pushFalseValueMessage(
				L, site_error, "Stairway construction footprint is unsuitable");
	lua_createtable(L, 0, 4);
	const int ctx = absoluteIndex(L, -1);
	setFieldFrom(L, ctx, "area_id", area_id);
	setNumberField(L, ctx, "steps", steps_value);
	setNumberField(L, ctx, "placed_param2", placed_param2);
	lua_pushvalue(L, ctx);
	lua_pushcclosure(L, galleryStairProjectCallback, 1);
	const int callback = absoluteIndex(L, -1);
	lua_pushliteral(L, "gallery_stairway");
	const int adapter = absoluteIndex(L, -1);
	callApiResults(L, api, "add_build_project",
			{village_id_value, template_value, floor_value, area_actor, rotation_value,
					callback, adapter, definition},
			2);
	const int project_error = absoluteIndex(L, -1);
	const int project_job = absoluteIndex(L, -2);
	if (!lua_toboolean(L, project_job))
		return pushFalseValueMessage(
				L, project_error, "Could not queue stairway project");
	lua_getfield(L, ctx, "project_id");
	const int project_id = absoluteIndex(L, -1);
	const std::string project_id_text = valueString(L, project_id);
	const std::string job_text = valueString(L, project_job);
	const std::string log_area_text = valueString(L, area_id);
	const std::string actor_text = valueString(L, 1);
	callCoreResults(L, "pos_to_string", {floor_value}, 1);
	const std::string floor_text = valueString(L, -1);
	const std::string log_message =
			std::string("[fm_villagers] event=gallery_stairway_start actor=") +
			actor_text + " village=" + args[0] + " area=" + log_area_text +
			" steps=" + steps_text + " floor=" + floor_text;
	lua_pushliteral(L, "action");
	const int action = absoluteIndex(L, -1);
	lua_pushlstring(L, log_message.data(), log_message.size());
	const int message = absoluteIndex(L, -1);
	callCoreResults(L, "log", {action, message}, 0);
	const std::string result_message = "Gallery stairway project queued: " + steps_text +
									   " steps; project=" + project_id_text +
									   " first build job=" + job_text;
	lua_pushboolean(L, 1);
	lua_pushlstring(L, result_message.data(), result_message.size());
	return 2;
}

bool trimVillageToken(const std::string &text, std::string *out)
{
	std::size_t start = 0;
	while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start])))
		++start;
	std::size_t end = text.size();
	while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])))
		--end;
	if (start >= end)
		return false;
	for (std::size_t index = start; index < end; ++index) {
		if (std::isspace(static_cast<unsigned char>(text[index])))
			return false;
	}
	out->assign(text.substr(start, end - start));
	return true;
}

int galleryStairsStatusCommand(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	luaL_checkstack(L, 64, "gallery stairs status");
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const std::string param =
			lua_type(L, 2) == LUA_TSTRING ? valueString(L, 2) : std::string();
	std::string village_id;
	if (!trimVillageToken(param, &village_id))
		return pushFalseMessage(L, "Usage: /village_gallery_stairs_status <village>");
	lua_pushlstring(L, village_id.data(), village_id.size());
	const int village_id_value = absoluteIndex(L, -1);
	callApiResults(L, api, "get", {village_id_value}, 2);
	const int error = absoluteIndex(L, -1);
	const int village = absoluteIndex(L, -2);
	if (!lua_toboolean(L, village))
		return pushFalseValueMessage(L, error, "Unknown village");
	const int latest_id = reserveSlot(L);
	const int latest_project = reserveSlot(L);
	bool has_latest = false;
	{
		StackScope scope(L);
		lua_getfield(L, village, "projects");
		const int projects = absoluteIndex(L, -1);
		if (lua_toboolean(L, projects) && lua_istable(L, projects)) {
			lua_pushnil(L);
			while (lua_next(L, projects) != 0) {
				const int value_top = lua_gettop(L);
				const int key = absoluteIndex(L, value_top - 1);
				const int project = absoluteIndex(L, value_top);
				const bool managed = lua_istable(L, project) &&
									 fieldEqualsString(L, project, "managed_adapter",
											 "gallery_stairway");
				bool select = false;
				if (managed) {
					if (!has_latest) {
						select = true;
					} else {
						double id_number = 0, latest_number = 0;
						const bool id_numeric = lua_isnumber(L, key) &&
												(id_number = lua_tonumber(L, key), true);
						const bool latest_numeric =
								lua_isnumber(L, latest_id) &&
								(latest_number = lua_tonumber(L, latest_id), true);
						select =
								id_numeric && latest_numeric && id_number > latest_number;
					}
				}
				if (select) {
					assignSlot(L, latest_id, key);
					assignSlot(L, latest_project, project);
					has_latest = true;
				}
				lua_settop(L, value_top - 1);
			}
		}
	}
	if (!has_latest) {
		lua_pushboolean(L, 1);
		lua_pushliteral(L, "No gallery stairway project");
		return 2;
	}
	double gallery_steps = 0;
	if (!strictNumberField(L, latest_project, "gallery_route_steps", &gallery_steps) ||
			!integerInRange(gallery_steps, 1, MAX_STEPS))
		return pushFalseMessage(L, "Gallery stairway project is malformed");
	double step = gallery_steps + 1.0;
	auto readStepCandidate = [&](const char *name, bool *ok) {
		*ok = true;
		lua_getfield(L, latest_project, name);
		const bool truthy_value = lua_toboolean(L, -1) != 0;
		if (truthy_value) {
			if (lua_type(L, -1) != LUA_TNUMBER) {
				*ok = false;
			} else {
				step = lua_tonumber(L, -1);
			}
		}
		lua_pop(L, 1);
		return truthy_value;
	};
	bool next_ok = true;
	if (!readStepCandidate("next_step", &next_ok)) {
		bool repair_ok = true;
		if (!readStepCandidate("repair_scan", &repair_ok))
			step = gallery_steps + 1.0;
		if (!repair_ok)
			return pushFalseMessage(L, "Gallery stairway project is malformed");
	} else if (!next_ok) {
		return pushFalseMessage(L, "Gallery stairway project is malformed");
	}
	lua_pushnumber(L, step);
	const int step_value = absoluteIndex(L, -1);
	callApiResults(L, api, "validate_gallery_stairway_project",
			{village, latest_project, step_value}, 1);
	const bool safe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	const bool repairing = truthyField(L, latest_project, "repair");
	const bool closed = truthyField(L, latest_project, "gallery_route_closed");
	const bool complete = truthyField(L, latest_project, "complete");
	const std::string state =
			repairing ? "repairing"
					  : (closed ? "closed" : (complete ? "complete" : "building"));
	const std::string route_status =
			safe ? (repairing ? "repair prefix reachable" : "walkable both ways")
				 : "closed; survey failed";
	const std::string latest_id_text = valueString(L, latest_id);
	const double next_step_value = std::min(step, gallery_steps);
	lua_getglobal(L, "string");
	lua_getfield(L, -1, "format");
	lua_remove(L, -2);
	lua_pushliteral(L, "project=%s state=%s next_step=%d/%d route=%s");
	lua_pushlstring(L, latest_id_text.data(), latest_id_text.size());
	lua_pushlstring(L, state.data(), state.size());
	lua_pushnumber(L, next_step_value);
	lua_pushnumber(L, gallery_steps);
	lua_pushlstring(L, route_status.data(), route_status.size());
	if (lua_pcall(L, 6, 1, 0) != 0) {
		const std::string error_text = valueString(L, -1);
		return pushFalseMessage(L, error_text);
	}
	const std::string message = valueString(L, -1);
	lua_pushboolean(L, 1);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int registerGalleryStairsApi(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checkstack(L, 64, "gallery stairs registration");
	const int api = 1;
	struct FunctionEntry
	{
		const char *name;
		lua_CFunction function;
	};
	const FunctionEntry functions[] = {
			{"validate_gallery_stairway_project", validateGalleryStairwayProject},
			{"gallery_stairway_exit_matches", galleryStairwayExitMatches},
			{"gallery_stairway_return_position", galleryStairwayReturnPosition},
			{"gallery_stairway_light_valid", galleryStairwayLightValid},
			{"validate_gallery_stairway_standing", validateGalleryStairwayStanding},
			{"find_gallery_stairway_standing", findGalleryStairwayStanding},
	};
	for (const FunctionEntry &entry : functions) {
		lua_pushvalue(L, api);
		lua_pushcclosure(L, entry.function, 1);
		lua_setfield(L, api, entry.name);
	}
	auto registerCommand = [&](const char *name, const char *params,
								   const char *description, lua_CFunction function) {
		lua_createtable(L, 0, 4);
		const int command = absoluteIndex(L, -1);
		setStringField(L, command, "params", params);
		setStringField(L, command, "description", description);
		lua_createtable(L, 0, 1);
		setBoolField(L, -1, "server", true);
		lua_setfield(L, command, "privs");
		lua_pushvalue(L, api);
		lua_pushcclosure(L, function, 1);
		lua_setfield(L, command, "func");
		lua_pushlstring(L, name, std::char_traits<char>::length(name));
		const int name_value = absoluteIndex(L, -1);
		callCoreResults(L, "register_chatcommand", {name_value, command}, 0);
	};
	registerCommand("village_gallery_stairs",
			"<village> <stone_area> <floor_x> <floor_y> <floor_z> <direction> <steps>",
			"Build a short, surveyed stairway in an approved stone area",
			galleryStairsCommand);
	registerCommand("village_gallery_stairs_status", "<village>",
			"Inspect the latest gallery stairway project and its return route",
			galleryStairsStatusCommand);
	return 0;
}

} // namespace

int ModApiFmMob::l_native_village_register_gallery_stairs_api(lua_State *L)
{
	return registerGalleryStairsApi(L);
}
