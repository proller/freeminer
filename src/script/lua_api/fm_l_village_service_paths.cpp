// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace
{
using namespace FmVillageLua;

const char *ROAD_ITEM = "default:gravel";
const char *STAIR_ITEM = "stairs:stair_cobble";
const int MAX_FIELD_PATHS = 2;
const int MAX_ALL_SERVICE_PATHS = 4;

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

int pushNilMessage(lua_State *L, const std::string &message)
{
	lua_pushnil(L);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int pushNilValueMessage(lua_State *L, int value)
{
	lua_pushnil(L);
	lua_pushvalue(L, absoluteIndex(L, value));
	return 2;
}

bool truthy(lua_State *L, int index)
{
	return lua_toboolean(L, absoluteIndex(L, index)) != 0;
}

bool strictTrueField(lua_State *L, int table, const char *name)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	const bool result = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
	lua_pop(L, 1);
	return result;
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

bool fieldStrictStringNonEmpty(lua_State *L, int table, const char *name)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	const bool ok = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
	lua_pop(L, 1);
	return ok;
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
	point = absoluteIndex(L, point);
	lua_pushliteral(L, "");
	const int empty = absoluteIndex(L, -1);
	const bool protected_cell = isProtected(L, point, empty);
	lua_pop(L, 1);
	return protected_cell;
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

int finishSlot(lua_State *L, int slot)
{
	lua_settop(L, slot);
	return slot;
}

int villageView(lua_State *L, int api, int id, int fields)
{
	id = absoluteIndex(L, id);
	fields = absoluteIndex(L, fields);
	if (hasCoreFunction(L, "native_village_store_fields")) {
		callCoreResults(L, "native_village_store_fields", {id, fields}, 1);
		const int view = absoluteIndex(L, -1);
		if (lua_toboolean(L, view))
			return view;
		lua_pop(L, 1);
	}
	callApiResults(L, api, "_load", {id}, 1);
	return absoluteIndex(L, -1);
}

bool nodeAt(lua_State *L, int api, int point, int *node_out)
{
	point = absoluteIndex(L, point);
	if (!apiCallTruthy(L, api, "is_safe_node_position", {point})) {
		lua_pushnil(L);
		*node_out = absoluteIndex(L, -1);
		return false;
	}
	callCoreResults(L, "get_node_or_nil", {point}, 1);
	const int node = absoluteIndex(L, -1);
	if (!lua_toboolean(L, node)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		*node_out = absoluteIndex(L, -1);
		return false;
	}
	*node_out = node;
	return true;
}

bool orZeroFieldEqualsRaw(lua_State *L, int first, const char *first_name, int second,
		const char *second_name)
{
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	lua_getfield(L, first, first_name);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
	}
	lua_getfield(L, second, second_name);
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
}

bool orZeroFieldEqualsField(lua_State *L, int first, const char *first_name, int second,
		const char *second_name)
{
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	lua_getfield(L, first, first_name);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
	}
	lua_getfield(L, second, second_name);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
	}
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
}

bool orZeroFieldEqualsNumber(lua_State *L, int table, const char *name, double expected)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
	}
	const bool equal = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == expected;
	lua_pop(L, 1);
	return equal;
}

std::string pathLabel(const std::string &kind)
{
	if (kind == "stone")
		return "quarry approach";
	if (kind == "square")
		return "square approach";
	return "field approach";
}

std::string pathKind(lua_State *L, int path)
{
	path = absoluteIndex(L, path);
	lua_getfield(L, path, "kind");
	std::string kind = "field";
	if (lua_toboolean(L, -1)) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		if (text)
			kind.assign(text, length);
		else
			kind = "";
	}
	lua_pop(L, 1);
	return kind;
}

int lookupFieldValue(lua_State *L, int table, const char *name, int key)
{
	table = absoluteIndex(L, table);
	key = absoluteIndex(L, key);
	const int base = lua_gettop(L);
	if (lua_toboolean(L, table) && lua_istable(L, table)) {
		lua_getfield(L, table, name);
		const int fields = absoluteIndex(L, -1);
		if (lua_toboolean(L, fields) && lua_istable(L, fields)) {
			lua_pushvalue(L, key);
			lua_gettable(L, fields);
			const int value = absoluteIndex(L, -1);
			lua_pushvalue(L, value);
			lua_replace(L, base + 1);
			lua_settop(L, base + 1);
			return base + 1;
		}
	}
	lua_settop(L, base);
	lua_pushnil(L);
	return base + 1;
}

bool nestedLookupTruthy(lua_State *L, int table, const char *name, int key)
{
	const int base = lua_gettop(L);
	lookupFieldValue(L, table, name, key);
	const bool value = truthy(L, -1);
	lua_settop(L, base);
	return value;
}

int findAreaById(lua_State *L, int village, int area_id)
{
	village = absoluteIndex(L, village);
	area_id = absoluteIndex(L, area_id);
	lua_pushnil(L);
	const int slot = absoluteIndex(L, -1);
	if (lua_toboolean(L, village) && lua_istable(L, village)) {
		lua_getfield(L, village, "resource_areas");
		const int areas = absoluteIndex(L, -1);
		if (lua_toboolean(L, areas) && lua_istable(L, areas)) {
			for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count;
					++index) {
				lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
				const int area = absoluteIndex(L, -1);
				if (lua_istable(L, area) && fieldEqualsValue(L, area, "id", area_id)) {
					lua_pushvalue(L, area);
					lua_replace(L, slot);
					lua_pop(L, 1);
					break;
				}
				lua_pop(L, 1);
			}
		}
	}
	finishSlot(L, slot);
	return slot;
}

bool sameArea(lua_State *L, int first, int second)
{
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	if (!lua_istable(L, first) || !lua_istable(L, second))
		return false;
	if (!fieldEqualsField(L, first, "id", second, "id") ||
			!fieldEqualsField(L, first, "kind", second, "kind") ||
			!fieldEqualsField(L, first, "actor", second, "actor"))
		return false;
	lua_getfield(L, first, "min");
	const int first_min = absoluteIndex(L, -1);
	lua_getfield(L, first, "max");
	const int first_max = absoluteIndex(L, -1);
	lua_getfield(L, second, "min");
	const int second_min = absoluteIndex(L, -1);
	lua_getfield(L, second, "max");
	const int second_max = absoluteIndex(L, -1);
	const bool tables = lua_istable(L, first_min) && lua_istable(L, first_max) &&
						lua_istable(L, second_min) && lua_istable(L, second_max);
	bool equal = tables;
	if (equal) {
		for (const char *axis : {"x", "y", "z"}) {
			if (!fieldEqualsField(L, first_min, axis, second_min, axis) ||
					!fieldEqualsField(L, first_max, axis, second_max, axis)) {
				equal = false;
				break;
			}
		}
	}
	lua_pop(L, 4);
	return equal;
}

int compareCandidates(lua_State *L)
{
	const bool first_visible = truthyField(L, 1, "visible");
	const bool second_visible = truthyField(L, 2, "visible");
	if (first_visible != second_visible) {
		lua_pushboolean(L, first_visible ? 1 : 0);
		return 1;
	}
	const double first_rank = numberFieldOr(L, 1, "rank", 0);
	const double second_rank = numberFieldOr(L, 2, "rank", 0);
	if (first_rank != second_rank) {
		lua_pushboolean(L, first_rank < second_rank ? 1 : 0);
		return 1;
	}
	const double first_index = numberFieldOr(L, 1, "index", 0);
	const double second_index = numberFieldOr(L, 2, "index", 0);
	lua_pushboolean(L, first_index < second_index ? 1 : 0);
	return 1;
}

bool publicSpace(lua_State *L, int api, int point, double min_x, double max_x,
		double min_z, double max_z)
{
	const int base = lua_gettop(L);
	auto cleanup = [&]() { lua_settop(L, base); };
	double x = 0, y = 0, z = 0;
	if (!readPosition(L, point, &x, &y, &z)) {
		cleanup();
		return false;
	}
	int node = 0;
	if (!nodeAt(L, api, point, &node) || !lua_istable(L, node) ||
			stringField(L, node, "name") != "air") {
		cleanup();
		return false;
	}
	pushPosition(L, x, y + 1.0, z);
	const int head_point = absoluteIndex(L, -1);
	int head = 0;
	const bool head_ok = nodeAt(L, api, head_point, &head) && lua_istable(L, head) &&
						 stringField(L, head, "name") == "air";
	if (!head_ok) {
		cleanup();
		return false;
	}
	if (x >= min_x && x <= max_x && z >= min_z && z <= max_z) {
		cleanup();
		return false;
	}
	cleanup();
	return true;
}

int quarryEntrances(lua_State *L, int api, int village, int area)
{
	village = absoluteIndex(L, village);
	area = absoluteIndex(L, area);
	const int base = lua_gettop(L);
	lua_createtable(L, 4, 0);
	const int result = absoluteIndex(L, -1);
	if (!hasApiFunction(L, api, "find_standing"))
		return finishSlot(L, result);
	double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
	lua_getfield(L, area, "min");
	const int min_area = absoluteIndex(L, -1);
	lua_getfield(L, area, "max");
	const int max_area = absoluteIndex(L, -1);
	const bool bounds = readPosition(L, min_area, &min_x, &min_y, &min_z) &&
						readPosition(L, max_area, &max_x, &max_y, &max_z);
	lua_getfield(L, area, "actor");
	const int actor = absoluteIndex(L, -1);
	if (!bounds) {
		lua_settop(L, base);
		lua_createtable(L, 0, 0);
		return finishSlot(L, base + 1);
	}
	lua_getfield(L, village, "stockpile");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, village, "meeting");
	}
	const int center = absoluteIndex(L, -1);
	const double center_x = numberFieldOr(L, center, "x", 0);
	const double center_z = numberFieldOr(L, center, "z", 0);
	const double middle_z = std::floor((min_z + max_z) / 2.0);
	const double middle_x = std::floor((min_x + max_x) / 2.0);
	const double candidates[4][3] = {
			{min_x - 1.0, max_y + 1.0, middle_z},
			{max_x + 1.0, max_y + 1.0, middle_z},
			{middle_x, max_y + 1.0, min_z - 1.0},
			{middle_x, max_y + 1.0, max_z + 1.0},
	};
	for (int index = 0; index < 4; ++index) {
		const int loop_top = lua_gettop(L);
		pushPosition(L, candidates[index][0], candidates[index][1], candidates[index][2]);
		const int point = absoluteIndex(L, -1);
		pushPosition(L, candidates[index][0], candidates[index][1] - 2.0,
				candidates[index][2]);
		const int below = absoluteIndex(L, -1);
		const bool inside = apiCallTruthy(L, api, "inside_village", {village, point}) &&
							apiCallTruthy(L, api, "inside_village", {village, below}) &&
							!isProtected(L, point, actor) && !isProtectedPublic(L, point);
		if (inside) {
			pushPosition(L, candidates[index][0], candidates[index][1] - 1.0,
					candidates[index][2]);
			const int work = absoluteIndex(L, -1);
			callApiResults(L, api, "find_standing", {work, actor, 2}, 1);
			const int standing = absoluteIndex(L, -1);
			const bool standing_truthy = lua_toboolean(L, standing) != 0;
			bool supported = false;
			if (standing_truthy && lua_istable(L, standing)) {
				supported = publicSpace(L, api, standing, min_x, max_x, min_z, max_z);
			}
			lua_createtable(L, 0, 5);
			const int entry = absoluteIndex(L, -1);
			if (standing_truthy && lua_istable(L, standing)) {
				pushPosition(L, numberFieldOr(L, standing, "x", 0),
						numberFieldOr(L, standing, "y", 0) + 1.0,
						numberFieldOr(L, standing, "z", 0));
				lua_setfield(L, entry, "point");
			}
			lua_pushvalue(L, standing);
			lua_setfield(L, entry, "standing");
			const double dx = candidates[index][0] - center_x;
			const double dz = candidates[index][2] - center_z;
			setNumberField(L, entry, "rank", dx * dx + dz * dz);
			setNumberField(L, entry, "index", index + 1);
			setBoolField(L, entry, "visible", supported);
			rawArrayAppend(L, result, entry);
		}
		lua_settop(L, loop_top);
	}
	lua_getglobal(L, "table");
	lua_getfield(L, -1, "sort");
	lua_remove(L, -2);
	lua_pushvalue(L, result);
	lua_pushcfunction(L, compareCandidates);
	lua_call(L, 2, 0);
	lua_settop(L, result);
	return result;
}

int squareEntrance(lua_State *L, int api, int village, int area)
{
	village = absoluteIndex(L, village);
	area = absoluteIndex(L, area);
	const int base = lua_gettop(L);
	lua_pushnil(L);
	const int slot = base + 1;
	double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
	lua_getfield(L, area, "min");
	const int min_area = absoluteIndex(L, -1);
	lua_getfield(L, area, "max");
	const int max_area = absoluteIndex(L, -1);
	const bool bounds = readPosition(L, min_area, &min_x, &min_y, &min_z) &&
						readPosition(L, max_area, &max_x, &max_y, &max_z);
	lua_getfield(L, area, "actor");
	const int actor = absoluteIndex(L, -1);
	if (!bounds)
		return finishSlot(L, slot);
	const double middle_x = std::floor((min_x + max_x) / 2.0);
	const double middle_z = std::floor((min_z + max_z) / 2.0);
	const double candidates[4][3] = {
			{min_x - 1.0, min_y, middle_z},
			{max_x + 1.0, min_y, middle_z},
			{middle_x, min_y, min_z - 1.0},
			{middle_x, min_y, max_z + 1.0},
	};
	for (int index = 0; index < 4; ++index) {
		const int loop_top = lua_gettop(L);
		pushPosition(L, candidates[index][0], candidates[index][1], candidates[index][2]);
		const int candidate = absoluteIndex(L, -1);
		if (!apiCallTruthy(L, api, "inside_village", {village, candidate}) ||
				isProtected(L, candidate, actor) || isProtectedPublic(L, candidate)) {
			lua_settop(L, loop_top);
			continue;
		}
		callApiResults(L, api, "find_standing", {candidate, actor, 2}, 1);
		const int standing = absoluteIndex(L, -1);
		bool ok = lua_toboolean(L, standing) != 0 && lua_istable(L, standing) &&
				  apiCallTruthy(L, api, "is_safe_node_position", {standing}) &&
				  apiCallTruthy(L, api, "inside_village", {village, standing});
		if (ok) {
			double sx = 0, sy = 0, sz = 0;
			ok = readPosition(L, standing, &sx, &sy, &sz);
			if (ok)
				ok = sx < min_x || sx > max_x || sz < min_z || sz > max_z;
		}
		if (ok)
			ok = !isProtected(L, standing, actor) && !isProtectedPublic(L, standing);
		if (ok) {
			assignSlot(L, slot, standing);
			lua_settop(L, loop_top);
			break;
		}
		lua_settop(L, loop_top);
	}
	finishSlot(L, slot);
	return slot;
}

int fieldEntrance(lua_State *L, int api, int area)
{
	area = absoluteIndex(L, area);
	const int base = lua_gettop(L);
	lua_pushnil(L);
	const int slot = base + 1;
	double min_x = 0, min_y = 0, min_z = 0;
	lua_getfield(L, area, "min");
	const int min_area = absoluteIndex(L, -1);
	if (!readPosition(L, min_area, &min_x, &min_y, &min_z)) {
		finishSlot(L, slot);
		return slot;
	}
	pushPosition(L, min_x - 1.0, min_y + 1.0, min_z);
	const int pos = absoluteIndex(L, -1);
	pushPosition(L, min_x - 1.0, min_y + 2.0, min_z);
	const int head_point = absoluteIndex(L, -1);
	callCoreResults(L, "get_node_or_nil", {pos}, 1);
	const int feet = absoluteIndex(L, -1);
	callCoreResults(L, "get_node_or_nil", {head_point}, 1);
	const int head = absoluteIndex(L, -1);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	const bool valid_nodes = lua_istable(L, nodes);
	int feet_def = 0, head_def = 0;
	bool ok = valid_nodes && lua_toboolean(L, feet) && lua_istable(L, feet) &&
			  lua_toboolean(L, head) && lua_istable(L, head);
	if (ok) {
		const std::string feet_name = stringField(L, feet, "name");
		const std::string head_name = stringField(L, head, "name");
		ok = feet_name != "ignore" && head_name != "ignore";
		if (ok) {
			lua_pushlstring(L, feet_name.data(), feet_name.size());
			lua_gettable(L, nodes);
			feet_def = absoluteIndex(L, -1);
			lua_pushlstring(L, head_name.data(), head_name.size());
			lua_gettable(L, nodes);
			head_def = absoluteIndex(L, -1);
			ok = lua_toboolean(L, feet_def) && lua_toboolean(L, head_def) &&
				 lua_istable(L, feet_def) && lua_istable(L, head_def);
		}
	}
	if (ok) {
		ok = !truthyField(L, feet_def, "walkable") &&
			 !truthyField(L, head_def, "walkable") &&
			 (!truthyField(L, feet_def, "liquidtype") ||
					 fieldEqualsString(L, feet_def, "liquidtype", "none")) &&
			 (!truthyField(L, head_def, "liquidtype") ||
					 fieldEqualsString(L, head_def, "liquidtype", "none")) &&
			 !(numberFieldOr(L, feet_def, "damage_per_second", 0) > 0) &&
			 !(numberFieldOr(L, head_def, "damage_per_second", 0) > 0);
	}
	if (ok)
		assignSlot(L, slot, pos);
	finishSlot(L, slot);
	return slot;
}

bool findPendingPath(lua_State *L, int village, int *id_out, int *path_out)
{
	village = absoluteIndex(L, village);
	const int base = lua_gettop(L);
	lua_getfield(L, village, "service_paths");
	int paths = absoluteIndex(L, -1);
	if (!lua_toboolean(L, paths) || !lua_istable(L, paths)) {
		lua_pop(L, 1);
		lua_createtable(L, 0, 0);
		paths = absoluteIndex(L, -1);
	}
	std::vector<std::string> keys;
	lua_pushnil(L);
	while (lua_next(L, paths) != 0) {
		const int value_top = lua_gettop(L);
		keys.push_back(luaValueString(L, value_top - 1));
		lua_settop(L, value_top - 1);
	}
	std::sort(keys.begin(), keys.end());
	for (const std::string &key : keys) {
		lua_pushlstring(L, key.data(), key.size());
		lua_gettable(L, paths);
		const int path = absoluteIndex(L, -1);
		if (lua_toboolean(L, path) && !truthyField(L, path, "ready") &&
				!truthyField(L, path, "blocked")) {
			lua_pushlstring(L, key.data(), key.size());
			*id_out = absoluteIndex(L, -1);
			lua_pushvalue(L, path);
			*path_out = absoluteIndex(L, -1);
			return true;
		}
		lua_pop(L, 1);
	}
	lua_settop(L, base);
	return false;
}

bool pendingPathForField(lua_State *L, int village, int field_id)
{
	village = absoluteIndex(L, village);
	field_id = absoluteIndex(L, field_id);
	const int base = lua_gettop(L);
	lua_getfield(L, village, "service_paths");
	int paths = absoluteIndex(L, -1);
	if (!lua_toboolean(L, paths) || !lua_istable(L, paths)) {
		lua_pop(L, 1);
		lua_createtable(L, 0, 0);
		paths = absoluteIndex(L, -1);
	}
	lua_pushvalue(L, field_id);
	lua_gettable(L, paths);
	const bool pending = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return pending;
}

int blockServicePath(lua_State *L, int api, int village_id, int field_id, int path,
		const std::string &reason)
{
	village_id = absoluteIndex(L, village_id);
	field_id = absoluteIndex(L, field_id);
	path = absoluteIndex(L, path);
	pushCoreFields(L, {"service_paths"});
	const int fields = absoluteIndex(L, -1);
	const int village = villageView(L, api, village_id, fields);
	int saved = 0;
	bool saved_truthy = false;
	if (lua_toboolean(L, village) && lua_istable(L, village)) {
		lua_getfield(L, village, "service_paths");
		const int paths = absoluteIndex(L, -1);
		if (lua_toboolean(L, paths) && lua_istable(L, paths)) {
			lua_pushvalue(L, field_id);
			lua_gettable(L, paths);
			saved = absoluteIndex(L, -1);
			saved_truthy = lua_toboolean(L, saved) != 0 && lua_istable(L, saved);
		}
	}
	if (!saved_truthy || !fieldEqualsField(L, saved, "project_id", path, "project_id"))
		return pushNilMessage(L, reason);
	if (truthyField(L, saved, "blocked") &&
			fieldEqualsString(L, saved, "block_reason", reason))
		return pushNilMessage(L, reason);
	setBoolField(L, saved, "ready", false);
	setBoolField(L, saved, "blocked", true);
	setStringField(L, saved, "block_reason", reason);
	lua_createtable(L, 0, 1);
	const int update = absoluteIndex(L, -1);
	lua_getfield(L, village, "service_paths");
	lua_setfield(L, update, "service_paths");
	callCoreResults(
			L, "native_village_store_set_village_fields", {village_id, update}, 1);
	const bool saved_ok = lua_toboolean(L, -1) != 0;
	if (!saved_ok)
		return pushNilMessage(L, reason + "; blocked state could not be saved");
	return pushNilMessage(L, reason);
}

bool verifyRimStanding(lua_State *L, int api, int path)
{
	path = absoluteIndex(L, path);
	const int base = lua_gettop(L);
	auto cleanup = [&]() { lua_settop(L, base); };
	lua_getfield(L, path, "rim_standing");
	const int rim = absoluteIndex(L, -1);
	lua_pushnil(L);
	const int point_slot = absoluteIndex(L, -1);
	if (lua_toboolean(L, rim)) {
		callApiResults(L, api, "_position", {rim}, 1);
		assignSlot(L, point_slot, -1);
		lua_pop(L, 1);
	}
	const int point = point_slot;
	if (!lua_toboolean(L, point) || !lua_istable(L, point)) {
		cleanup();
		return false;
	}
	lua_getfield(L, path, "cells");
	const int cells = absoluteIndex(L, -1);
	lua_pushnil(L);
	const int endpoint = absoluteIndex(L, -1);
	if (lua_toboolean(L, cells) && lua_istable(L, cells)) {
		const std::size_t count = lua_objlen(L, cells);
		if (count > 0) {
			lua_rawgeti(L, cells, static_cast<lua_Integer>(count));
			lua_replace(L, endpoint);
		}
	}
	if (!lua_toboolean(L, endpoint) || !lua_istable(L, endpoint)) {
		cleanup();
		return false;
	}
	lua_getfield(L, path, "entrance");
	const int entrance = absoluteIndex(L, -1);
	if (!lua_istable(L, entrance)) {
		cleanup();
		return false;
	}
	double point_y = 0;
	if (!numberField(L, point, "y", &point_y)) {
		cleanup();
		return false;
	}
	lua_getfield(L, entrance, "y");
	const bool y_ok =
			lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == point_y + 1.0;
	lua_pop(L, 1);
	if (!y_ok || !fieldEqualsField(L, endpoint, "x", point, "x") ||
			!fieldEqualsField(L, endpoint, "y", point, "y") ||
			!fieldEqualsField(L, endpoint, "z", point, "z")) {
		cleanup();
		return false;
	}
	lua_getfield(L, path, "actor");
	const int actor = absoluteIndex(L, -1);
	if (isProtected(L, point, actor) || isProtectedPublic(L, point)) {
		cleanup();
		return false;
	}
	int node = 0;
	if (!nodeAt(L, api, endpoint, &node) || !lua_istable(L, node) ||
			!fieldEqualsField(L, node, "name", path, "road_item")) {
		cleanup();
		return false;
	}
	if (!orZeroFieldEqualsField(L, node, "param2", path, "road_param2")) {
		cleanup();
		return false;
	}
	const std::string node_name = stringField(L, node, "name");
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	if (!lua_istable(L, nodes)) {
		cleanup();
		return false;
	}
	lua_pushlstring(L, node_name.data(), node_name.size());
	lua_gettable(L, nodes);
	const int definition = absoluteIndex(L, -1);
	const bool ok = lua_toboolean(L, definition) && lua_istable(L, definition) &&
					truthyField(L, definition, "walkable") &&
					(!truthyField(L, definition, "liquidtype") ||
							fieldEqualsString(L, definition, "liquidtype", "none")) &&
					orZeroFieldEqualsNumber(L, definition, "damage_per_second", 0);
	cleanup();
	return ok;
}

int verifyPath(lua_State *L, int api, int village_id, int field_id, int path)
{
	luaL_checkstack(L, 64, "service paths");
	village_id = absoluteIndex(L, village_id);
	field_id = absoluteIndex(L, field_id);
	path = absoluteIndex(L, path);
	pushCoreFields(L, {"projects", "resource_areas", "service_paths"});
	const int fields = absoluteIndex(L, -1);
	const int village = villageView(L, api, village_id, fields);
	const std::string kind = pathKind(L, path);
	const std::string label = pathLabel(kind);
	int project_id_slot = 0;
	lua_getfield(L, path, "project_id");
	project_id_slot = absoluteIndex(L, -1);
	const int project = lookupFieldValue(L, village, "projects", project_id_slot);
	if (!lua_toboolean(L, project) || !lua_istable(L, project))
		return blockServicePath(L, api, village_id, field_id, path,
				label + " project is missing; repair is required");
	if (!truthyField(L, project, "complete"))
		return pushNilMessage(L, label + " is under construction");
	lua_getfield(L, path, "actor");
	const int actor = absoluteIndex(L, -1);
	lua_getfield(L, path, "cells");
	const int cells = absoluteIndex(L, -1);
	if (lua_toboolean(L, cells) && lua_istable(L, cells)) {
		for (std::size_t index = 1, count = lua_objlen(L, cells); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, cells, static_cast<lua_Integer>(index));
			const int cell = absoluteIndex(L, -1);
			int node = 0;
			const bool ok =
					nodeAt(L, api, cell, &node) && lua_istable(L, node) &&
					fieldEqualsField(L, node, "name", path, "road_item") &&
					orZeroFieldEqualsRaw(L, node, "param2", path, "road_param2") &&
					!isProtected(L, cell, actor) && !isProtectedPublic(L, cell);
			lua_settop(L, loop_top);
			if (!ok)
				return blockServicePath(L, api, village_id, field_id, path,
						label + " changed or became protected; repair is required");
		}
	}
	if (kind == "stone" && !verifyRimStanding(L, api, path))
		return blockServicePath(L, api, village_id, field_id, path,
				"quarry approach has no safe supported rim access");
	bool reachable = false;
	if (hasCoreFunction(L, "native_mob_has_ground_path")) {
		lua_getfield(L, path, "source_road");
		const int source_road = absoluteIndex(L, -1);
		lua_getfield(L, path, "entrance");
		const int entrance = absoluteIndex(L, -1);
		callCoreResults(
				L, "native_mob_has_ground_path", {source_road, entrance, 1, 2}, 1);
		reachable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	if (!reachable)
		return blockServicePath(L, api, village_id, field_id, path,
				label + " is not reachable; repair is required");
	lua_getfield(L, path, "area");
	const int path_area = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int areas = absoluteIndex(L, -1);
	bool area_found = false;
	bool area_mismatch = false;
	lua_getfield(L, village, "resource_areas");
	const int resource_areas = absoluteIndex(L, -1);
	if (lua_toboolean(L, resource_areas) && lua_istable(L, resource_areas)) {
		for (std::size_t index = 1, count = lua_objlen(L, resource_areas); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			const bool matches = lua_istable(L, area) &&
								 fieldEqualsField(L, area, "id", path_area, "id");
			if (matches) {
				area_found = true;
				area_mismatch = !sameArea(L, area, path_area);
				if (area_mismatch) {
					callApiResults(L, api, "_copy", {path_area}, 1);
					rawArrayAppend(L, areas, -1);
				} else {
					rawArrayAppend(L, areas, area);
				}
			} else {
				rawArrayAppend(L, areas, area);
			}
			lua_settop(L, loop_top);
		}
	}
	const double max_areas = numberFieldOr(L, api, "MAX_RESOURCE_AREAS", 32);
	if (!area_found) {
		if (lua_objlen(L, areas) >= max_areas)
			return pushNilMessage(L, "resource area limit reached");
		callApiResults(L, api, "_copy", {path_area}, 1);
		rawArrayAppend(L, areas, -1);
	}
	if (!area_found || area_mismatch) {
		if (!apiCallTruthy(L, api, "set_resource_areas", {village_id, areas}))
			return pushNilMessage(L, label + " maintenance area could not be registered");
	}
	pushCoreFields(L, {"projects", "resource_areas", "service_paths"});
	const int verify_fields = absoluteIndex(L, -1);
	const int village_after = villageView(L, api, village_id, verify_fields);
	const int current = lookupFieldValue(L, village_after, "service_paths", field_id);
	const int current_project =
			lookupFieldValue(L, village_after, "projects", project_id_slot);
	lua_getfield(L, path_area, "id");
	const int path_area_id = absoluteIndex(L, -1);
	const int registered_area = findAreaById(L, village_after, path_area_id);
	if (!lua_toboolean(L, current) || !lua_istable(L, current) ||
			!fieldEqualsField(L, current, "project_id", path, "project_id") ||
			!lua_toboolean(L, current_project) || !lua_istable(L, current_project) ||
			!truthyField(L, current_project, "complete") ||
			!sameArea(L, registered_area, path_area))
		return pushNilMessage(L, label + " state changed before readiness commit");
	if (strictTrueField(L, current, "ready") && !truthyField(L, current, "blocked")) {
		lua_pushboolean(L, 1);
		return 1;
	}
	setBoolField(L, current, "ready", true);
	lua_pushnil(L);
	lua_setfield(L, current, "blocked");
	lua_pushnil(L);
	lua_setfield(L, current, "block_reason");
	lua_createtable(L, 0, 1);
	const int update = absoluteIndex(L, -1);
	lua_getfield(L, village_after, "service_paths");
	lua_setfield(L, update, "service_paths");
	callCoreResults(
			L, "native_village_store_set_village_fields", {village_id, update}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	if (!saved)
		return pushNilMessage(L, label + " readiness could not be saved");
	pushCoreFields(L, {"projects", "resource_areas", "service_paths"});
	const int committed_fields = absoluteIndex(L, -1);
	const int committed = villageView(L, api, village_id, committed_fields);
	const int committed_path = lookupFieldValue(L, committed, "service_paths", field_id);
	const int committed_project =
			lookupFieldValue(L, committed, "projects", project_id_slot);
	const int committed_area = findAreaById(L, committed, path_area_id);
	const bool verified =
			lua_toboolean(L, committed_path) && lua_istable(L, committed_path) &&
			fieldEqualsField(L, committed_path, "project_id", path, "project_id") &&
			strictTrueField(L, committed_path, "ready") &&
			!truthyField(L, committed_path, "blocked") &&
			lua_toboolean(L, committed_project) && lua_istable(L, committed_project) &&
			truthyField(L, committed_project, "complete") &&
			sameArea(L, committed_area, path_area);
	if (!verified)
		return pushNilMessage(L, label + " readiness could not be verified");
	lua_pushboolean(L, 1);
	return 1;
}

bool verifyPathTruthy(lua_State *L, int api, int village_id, int field_id, int path)
{
	const int base = lua_gettop(L);
	const int results = verifyPath(L, api, village_id, field_id, path);
	const int first = lua_gettop(L) - results + 1;
	const bool value = lua_toboolean(L, first) != 0;
	lua_settop(L, base);
	return value;
}

int attachServicePathCallback(lua_State *L)
{
	luaL_checkstack(L, 64, "service path callback");
	const int ctx = lua_upvalueindex(1);
	const int api = lua_upvalueindex(2);
	const int project_village = 1;
	if (lua_type(L, 1) != LUA_TTABLE)
		luaL_error(L, "service path project village expected");
	lua_pushvalue(L, 2);
	lua_setfield(L, ctx, "project_id");
	lua_getfield(L, ctx, "link");
	const int link = absoluteIndex(L, -1);
	const std::string kind = stringField(L, ctx, "kind");
	lua_getfield(L, link, "area");
	const int area = absoluteIndex(L, -1);
	const std::string created = luaValueString(L, 2);
	const std::string area_id =
			(kind == "stone" ? "quarry_road_" : "field_road_") + created;
	if (lua_istable(L, area))
		setStringField(L, area, "id", area_id);
	lua_getfield(L, project_village, "service_paths");
	int service_paths = absoluteIndex(L, -1);
	if (!lua_toboolean(L, service_paths) || !lua_istable(L, service_paths)) {
		lua_pop(L, 1);
		lua_createtable(L, 0, 0);
		service_paths = absoluteIndex(L, -1);
		lua_pushvalue(L, service_paths);
		lua_setfield(L, project_village, "service_paths");
	}
	lua_createtable(L, 0, 17);
	const int path = absoluteIndex(L, -1);
	lua_pushvalue(L, 2);
	lua_setfield(L, path, "project_id");
	setStringField(L, path, "kind", kind);
	lua_getfield(L, ctx, "resource_id");
	lua_setfield(L, path, "resource_id");
	if (kind == "field") {
		lua_getfield(L, ctx, "resource_id");
		lua_setfield(L, path, "field_id");
	}
	if (kind == "stone") {
		lua_getfield(L, ctx, "resource_id");
		lua_setfield(L, path, "quarry_id");
	}
	lua_getfield(L, project_village, "setup_actor");
	lua_setfield(L, path, "actor");
	lua_getfield(L, ctx, "template");
	lua_setfield(L, path, "project_template");
	lua_getfield(L, link, "cells");
	callApiResults(L, api, "_copy", {absoluteIndex(L, -1)}, 1);
	lua_setfield(L, path, "cells");
	lua_getfield(L, link, "entrance");
	callApiResults(L, api, "_copy", {absoluteIndex(L, -1)}, 1);
	lua_setfield(L, path, "entrance");
	lua_getfield(L, link, "source_road");
	callApiResults(L, api, "_copy", {absoluteIndex(L, -1)}, 1);
	lua_setfield(L, path, "source_road");
	if (kind == "stone") {
		lua_getfield(L, ctx, "candidate_standing");
		callApiResults(L, api, "_copy", {absoluteIndex(L, -1)}, 1);
		if (lua_toboolean(L, -1)) {
			lua_setfield(L, path, "rim_standing");
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_setfield(L, path, "rim_standing");
		}
	}
	lua_getfield(L, link, "area");
	callApiResults(L, api, "_copy", {absoluteIndex(L, -1)}, 1);
	lua_setfield(L, path, "area");
	lua_getfield(L, ctx, "item");
	lua_setfield(L, path, "road_item");
	lua_getfield(L, ctx, "param2");
	lua_setfield(L, path, "road_param2");
	lua_getfield(L, ctx, "resource_id");
	lua_pushvalue(L, path);
	lua_settable(L, service_paths);
	lua_pushboolean(L, 1);
	return 1;
}

int startResourceRoadLink(
		lua_State *L, int api, int village_id, int resource_id, const std::string &kind)
{
	luaL_checkstack(L, 64, "service paths");
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	village_id = absoluteIndex(L, village_id);
	resource_id = absoluteIndex(L, resource_id);
	pushCoreFields(L, {"boundary", "meeting", "projects", "resource_areas",
							  "sector_approach_bounds", "sectors", "service_paths",
							  "setup_actor", "stockpile"});
	const int village_fields = absoluteIndex(L, -1);
	const int village = villageView(L, api, village_id, village_fields);
	if (!lua_toboolean(L, village) || !lua_istable(L, village) ||
			!fieldStrictStringNonEmpty(L, village, "setup_actor"))
		return pushNilMessage(L, "incomplete village policy");
	if (!containsString({"field", "stone", "square"}, kind))
		return pushNilMessage(L, "unsupported service path kind");
	const std::string label = pathLabel(kind);
	lua_getfield(L, village, "setup_actor");
	const int actor = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, resource_id}, 1);
	const int resource = absoluteIndex(L, -1);
	bool resource_ok = lua_toboolean(L, resource) && lua_istable(L, resource) &&
					   fieldEqualsString(L, resource, "kind", kind) &&
					   fieldEqualsField(L, resource, "actor", village, "setup_actor");
	if (resource_ok) {
		lua_getfield(L, resource, "min");
		callApiResults(L, api, "_position", {absoluteIndex(L, -1)}, 1);
		resource_ok = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
	}
	if (resource_ok) {
		lua_getfield(L, resource, "max");
		callApiResults(L, api, "_position", {absoluteIndex(L, -1)}, 1);
		resource_ok = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
	}
	if (!resource_ok) {
		const std::string kind_label =
				kind == "stone" ? "quarry" : (kind == "square" ? "square" : "field");
		return pushNilMessage(L, "invalid " + kind_label + " area");
	}
	if (pendingPathForField(L, village, resource_id))
		return pushNilMessage(L, label + " already exists");
	{
		int pending_id = 0, pending_path = 0;
		const int before = lua_gettop(L);
		const bool pending = findPendingPath(L, village, &pending_id, &pending_path);
		lua_settop(L, before);
		if (pending)
			return pushNilMessage(L, "another service path is pending");
	}
	int count = 0, total = 0;
	lua_getfield(L, village, "service_paths");
	const int service_paths = absoluteIndex(L, -1);
	if (lua_toboolean(L, service_paths) && lua_istable(L, service_paths)) {
		lua_pushnil(L);
		while (lua_next(L, service_paths) != 0) {
			const int value_top = lua_gettop(L);
			const int path = absoluteIndex(L, value_top);
			++total;
			if (lua_istable(L, path)) {
				lua_getfield(L, path, "kind");
				const bool has_kind = lua_toboolean(L, -1) != 0;
				const std::string path_kind = has_kind ? luaValueString(L, -1) : "field";
				lua_pop(L, 1);
				if (path_kind == kind)
					++count;
			}
			lua_settop(L, value_top - 1);
		}
	}
	if ((kind == "field" && count >= MAX_FIELD_PATHS) ||
			(kind != "field" && count >= 1) || total >= MAX_ALL_SERVICE_PATHS)
		return pushNilMessage(L, label + " limit reached");
	const int entrance_slot = reserveSlot(L);
	const int link_slot = reserveSlot(L);
	const int err_slot = reserveSlot(L);
	const int standing_slot = reserveSlot(L);
	if (kind == "field") {
		const int pos = fieldEntrance(L, api, resource);
		assignSlot(L, entrance_slot, pos);
		lua_pop(L, 1);
	} else if (kind == "stone") {
		const int entries = quarryEntrances(L, api, village, resource);
		const std::size_t entry_count =
				lua_istable(L, entries) ? lua_objlen(L, entries) : 0;
		bool found = false;
		for (std::size_t index = 1; index <= entry_count && !found; ++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, entries, static_cast<lua_Integer>(index));
			const int candidate = absoluteIndex(L, -1);
			lua_getfield(L, candidate, "point");
			const int point = absoluteIndex(L, -1);
			lua_getfield(L, candidate, "standing");
			const int standing = absoluteIndex(L, -1);
			const bool viable = lua_toboolean(L, point) && lua_toboolean(L, standing);
			if (viable) {
				callApiResults(
						L, api, "find_service_road_link", {village, point, actor}, 2);
				const int error = absoluteIndex(L, -1);
				const int surveyed = absoluteIndex(L, -2);
				assignSlot(L, err_slot, error);
				if (lua_toboolean(L, surveyed)) {
					assignSlot(L, entrance_slot, point);
					assignSlot(L, link_slot, surveyed);
					assignSlot(L, standing_slot, standing);
					found = true;
				}
			}
			lua_settop(L, loop_top);
		}
		lua_pop(L, 1);
		if (!lua_toboolean(L, entrance_slot)) {
			if (lua_toboolean(L, err_slot))
				return pushNilValueMessage(L, err_slot);
			return pushNilMessage(L, "quarry has no safe public approach");
		}
	} else {
		const int pos = squareEntrance(L, api, village, resource);
		assignSlot(L, entrance_slot, pos);
		lua_pop(L, 1);
		if (!lua_toboolean(L, entrance_slot))
			return pushNilMessage(L, "square has no safe public approach");
	}
	bool valid_entrance =
			lua_toboolean(L, entrance_slot) && lua_istable(L, entrance_slot);
	if (valid_entrance) {
		double ex = 0, ey = 0, ez = 0;
		valid_entrance =
				readPosition(L, entrance_slot, &ex, &ey, &ez) &&
				apiCallTruthy(L, api, "inside_village", {village, entrance_slot});
		if (valid_entrance) {
			pushPosition(L, ex, ey - 1.0, ez);
			const int lower = absoluteIndex(L, -1);
			valid_entrance = apiCallTruthy(L, api, "inside_village", {village, lower});
			lua_pop(L, 1);
		}
		if (valid_entrance && kind == "stone") {
			callApiResults(L, api, "_position", {standing_slot}, 1);
			valid_entrance = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (valid_entrance && (isProtected(L, standing_slot, actor) ||
										  isProtectedPublic(L, standing_slot)))
				valid_entrance = false;
		}
		if (valid_entrance && isProtected(L, entrance_slot, actor))
			valid_entrance = false;
	}
	if (!valid_entrance) {
		const std::string message =
				kind == "stone"
						? "quarry has no safe public approach"
						: (kind == "square" ? "square has no safe public approach"
											: "field has no safe public approach");
		return pushNilMessage(L, message);
	}
	if (kind == "field") {
		callApiResults(
				L, api, "find_service_road_link", {village, entrance_slot, actor}, 2);
		const int error = absoluteIndex(L, -1);
		const int link = absoluteIndex(L, -2);
		assignSlot(L, link_slot, link);
		assignSlot(L, err_slot, error);
		lua_pop(L, 2);
	}
	if (!lua_toboolean(L, link_slot) || !lua_istable(L, link_slot))
		return pushNilValueMessage(L, err_slot);
	if (!truthyField(L, link_slot, "template"))
		return pushNilMessage(L, "road link template unavailable");
	{
		int areas_count = 0;
		lua_getfield(L, village, "resource_areas");
		const int resource_areas = absoluteIndex(L, -1);
		if (lua_toboolean(L, resource_areas) && lua_istable(L, resource_areas))
			areas_count = static_cast<int>(lua_objlen(L, resource_areas));
		lua_pop(L, 1);
		const double max_areas = numberFieldOr(L, api, "MAX_RESOURCE_AREAS", 32);
		if (areas_count >= max_areas)
			return pushNilMessage(L, "resource area limit reached");
	}
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 1);
	const int stacks = absoluteIndex(L, -1);
	if (!lua_toboolean(L, stacks) || !lua_istable(L, stacks))
		return pushNilMessage(L, "stockpile unavailable");
	double road_count = 0, stair_count = 0;
	for (std::size_t index = 1, count_stacks = lua_objlen(L, stacks);
			index <= count_stacks; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, stacks, static_cast<lua_Integer>(index));
		const int value = absoluteIndex(L, -1);
		if (pushLuaItemStack(L, value)) {
			const std::string name = luaItemStackName(L, -1);
			const double amount = luaItemStackCount(L, -1);
			if (name == ROAD_ITEM)
				road_count += amount;
			else if (name == STAIR_ITEM)
				stair_count += amount;
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		lua_settop(L, loop_top);
	}
	double cells_count = 0;
	lua_getfield(L, link_slot, "cells");
	const int link_cells = absoluteIndex(L, -1);
	if (lua_toboolean(L, link_cells) && lua_istable(L, link_cells))
		cells_count = lua_objlen(L, link_cells);
	lua_pop(L, 1);
	const int template_slot = reserveSlot(L);
	const int item_slot = reserveSlot(L);
	const int rotation_slot = reserveSlot(L);
	const int param2_slot = reserveSlot(L);
	lua_getfield(L, link_slot, "template");
	assignSlot(L, template_slot, -1);
	lua_pop(L, 1);
	lua_pushlstring(L, ROAD_ITEM, std::char_traits<char>::length(ROAD_ITEM));
	assignSlot(L, item_slot, -1);
	lua_pop(L, 1);
	lua_getfield(L, link_slot, "rotation");
	assignSlot(L, rotation_slot, -1);
	lua_pop(L, 1);
	lua_pushnumber(L, 0);
	assignSlot(L, param2_slot, -1);
	lua_pop(L, 1);
	if (truthyField(L, link_slot, "stair_template") && stair_count >= cells_count) {
		lua_getfield(L, link_slot, "stair_template");
		assignSlot(L, template_slot, -1);
		lua_pop(L, 1);
		lua_pushlstring(L, STAIR_ITEM, std::char_traits<char>::length(STAIR_ITEM));
		assignSlot(L, item_slot, -1);
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
		assignSlot(L, rotation_slot, -1);
		lua_pop(L, 1);
		lua_getfield(L, link_slot, "stair_param2");
		assignSlot(L, param2_slot, -1);
		lua_pop(L, 1);
	} else if (road_count < cells_count) {
		return pushNilMessage(L, "insufficient gravel or matching stairs for " + label);
	}
	lua_createtable(L, 0, 7);
	const int ctx = absoluteIndex(L, -1);
	setStringField(L, ctx, "kind", kind);
	setFieldFrom(L, ctx, "resource_id", resource_id);
	setFieldFrom(L, ctx, "template", template_slot);
	setFieldFrom(L, ctx, "link", link_slot);
	setFieldFrom(L, ctx, "candidate_standing", standing_slot);
	setFieldFrom(L, ctx, "item", item_slot);
	setFieldFrom(L, ctx, "param2", param2_slot);
	lua_pushvalue(L, ctx);
	lua_pushvalue(L, api);
	lua_pushcclosure(L, attachServicePathCallback, 2);
	const int callback = absoluteIndex(L, -1);
	lua_getfield(L, link_slot, "origin");
	const int origin = absoluteIndex(L, -1);
	lua_getfield(L, link_slot, "template_definition");
	const int template_definition = absoluteIndex(L, -1);
	lua_pushnil(L);
	const int nil_argument = absoluteIndex(L, -1);
	callApiResults(L, api, "add_build_project",
			{village_id, template_slot, origin, actor, rotation_slot, callback,
					nil_argument, template_definition},
			2);
	const int job_result = absoluteIndex(L, -2);
	const int project_error_result = absoluteIndex(L, -1);
	const int project_error_slot = reserveSlot(L);
	assignSlot(L, project_error_slot, project_error_result);
	const int job_slot = reserveSlot(L);
	assignSlot(L, job_slot, job_result);
	lua_settop(L, job_slot);
	pushCoreFields(L, {"projects", "service_paths"});
	const int after_fields = absoluteIndex(L, -1);
	const int village_after = villageView(L, api, village_id, after_fields);
	lua_getfield(L, ctx, "project_id");
	const int project_id = absoluteIndex(L, -1);
	const bool project_truthy = lua_toboolean(L, project_id) != 0;
	const bool project_exists = project_truthy && nestedLookupTruthy(L, village_after,
														  "projects", project_id);
	const bool path_exists =
			nestedLookupTruthy(L, village_after, "service_paths", resource_id);
	if (!project_truthy || !lua_toboolean(L, village_after) || !project_exists ||
			!path_exists) {
		if (lua_toboolean(L, project_error_slot))
			return pushNilValueMessage(L, project_error_slot);
		return pushNilMessage(L, label + " project could not start");
	}
	if (lua_toboolean(L, job_slot))
		lua_pushvalue(L, job_slot);
	else
		lua_pushboolean(L, 1);
	lua_pushvalue(L, project_id);
	return 2;
}

int startFieldRoadLink(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	return startResourceRoadLink(L, api, 1, 2, "field");
}

int startQuarryRoadLink(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	return startResourceRoadLink(L, api, 1, 2, "stone");
}

int startSquareRoadLink(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	return startResourceRoadLink(L, api, 1, 2, "square");
}

int advanceServicePaths(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int cursor_state = lua_upvalueindex(2);
	luaL_checkstack(L, 64, "service paths");
	if (lua_gettop(L) < 1)
		lua_settop(L, 1);
	pushCoreFields(L, {"alarm", "resource_areas", "service_paths"});
	const int fields = absoluteIndex(L, -1);
	const int village = villageView(L, api, 1, fields);
	if (!lua_toboolean(L, village) || !lua_istable(L, village) ||
			truthyField(L, village, "alarm"))
		return pushNilMessage(L, "village unavailable");
	int pending_id = 0, pending_path = 0;
	if (findPendingPath(L, village, &pending_id, &pending_path))
		return verifyPath(L, api, 1, pending_id, pending_path);
	const int latest_slot = reserveSlot(L);
	assignSlot(L, latest_slot, village);
	std::vector<std::string> path_ids;
	{
		lua_getfield(L, latest_slot, "service_paths");
		const int initial_paths = absoluteIndex(L, -1);
		if (lua_toboolean(L, initial_paths) && lua_istable(L, initial_paths)) {
			lua_pushnil(L);
			while (lua_next(L, initial_paths) != 0) {
				const int value_top = lua_gettop(L);
				path_ids.push_back(luaValueString(L, value_top - 1));
				lua_settop(L, value_top - 1);
			}
		}
		lua_pop(L, 1);
	}
	std::sort(path_ids.begin(), path_ids.end());
	for (const std::string &path_id : path_ids) {
		const int loop_top = lua_gettop(L);
		lua_pushlstring(L, path_id.data(), path_id.size());
		const int path_id_value = absoluteIndex(L, -1);
		lua_getfield(L, latest_slot, "service_paths");
		const int current_paths = absoluteIndex(L, -1);
		if (lua_toboolean(L, current_paths) && lua_istable(L, current_paths)) {
			lua_pushvalue(L, path_id_value);
			lua_gettable(L, current_paths);
		} else {
			lua_pushnil(L);
		}
		const int path = absoluteIndex(L, -1);
		if (lua_toboolean(L, path) && lua_istable(L, path) &&
				(truthyField(L, path, "blocked") || truthyField(L, path, "ready"))) {
			const bool was_blocked = truthyField(L, path, "blocked");
			const bool was_ready = truthyField(L, path, "ready");
			const bool valid = verifyPathTruthy(L, api, 1, path_id_value, path);
			if (was_blocked && valid) {
				lua_pushboolean(L, 1);
				return 1;
			}
			pushCoreFields(L, {"resource_areas", "service_paths"});
			const int after_fields = absoluteIndex(L, -1);
			const int village_after = villageView(L, api, 1, after_fields);
			const int current =
					lookupFieldValue(L, village_after, "service_paths", path_id_value);
			if (!lua_toboolean(L, current) || !lua_istable(L, current)) {
				lua_settop(L, loop_top);
				return pushNilMessage(L, "service path changed during verification");
			}
			const bool current_blocked = truthyField(L, current, "blocked");
			if (was_blocked && !current_blocked) {
				lua_settop(L, loop_top);
				return pushNilMessage(L, "service path recovery needs retry");
			}
			if (!was_blocked && was_ready && current_blocked) {
				std::string reason;
				lua_getfield(L, current, "block_reason");
				if (lua_toboolean(L, -1) && lua_type(L, -1) == LUA_TSTRING) {
					std::size_t length = 0;
					const char *text = lua_tolstring(L, -1, &length);
					reason.assign(text ? text : "", length);
				} else {
					reason = "service path became blocked";
				}
				lua_pop(L, 1);
				lua_settop(L, loop_top);
				return pushNilMessage(L, reason);
			}
			assignSlot(L, latest_slot, village_after);
		}
		lua_settop(L, loop_top);
	}
	std::vector<std::string> fields_ids, quarries, squares;
	lua_getfield(L, latest_slot, "service_paths");
	const int service_paths = absoluteIndex(L, -1);
	lua_getfield(L, latest_slot, "resource_areas");
	const int resource_areas = absoluteIndex(L, -1);
	if (lua_toboolean(L, resource_areas) && lua_istable(L, resource_areas)) {
		for (std::size_t index = 1, count = lua_objlen(L, resource_areas); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			const std::string area_id = stringField(L, area, "id");
			const std::string kind = stringField(L, area, "kind");
			lua_getfield(L, area, "id");
			const int id_value = absoluteIndex(L, -1);
			bool has_path = false;
			if (lua_toboolean(L, service_paths) && lua_istable(L, service_paths)) {
				lua_pushvalue(L, id_value);
				lua_gettable(L, service_paths);
				has_path = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
			if (!has_path) {
				if (kind == "field")
					fields_ids.push_back(area_id);
				else if (kind == "stone")
					quarries.push_back(area_id);
				else if (kind == "square")
					squares.push_back(area_id);
			}
			lua_settop(L, loop_top);
		}
	}
	std::sort(fields_ids.begin(), fields_ids.end());
	std::sort(quarries.begin(), quarries.end());
	std::sort(squares.begin(), squares.end());
	lua_createtable(L, 0, 0);
	const int candidates = absoluteIndex(L, -1);
	const std::size_t max_count =
			std::max(fields_ids.size(), std::max(quarries.size(), squares.size()));
	for (std::size_t index = 0; index < max_count; ++index) {
		auto append = [&](const std::string &id, const char *kind) {
			lua_createtable(L, 0, 2);
			const int candidate = absoluteIndex(L, -1);
			lua_pushlstring(L, id.data(), id.size());
			lua_setfield(L, candidate, "id");
			setStringField(L, candidate, "kind", kind);
			rawArrayAppend(L, candidates, candidate);
			lua_pop(L, 1);
		};
		if (index < fields_ids.size())
			append(fields_ids[index], "field");
		if (index < quarries.size())
			append(quarries[index], "stone");
		if (index < squares.size())
			append(squares[index], "square");
	}
	const std::size_t candidate_count = lua_objlen(L, candidates);
	const std::string no_reason =
			"no connected fields, quarries or squares require a service path";
	if (candidate_count == 0)
		return pushNilMessage(L, no_reason);
	lua_pushvalue(L, 1);
	lua_gettable(L, cursor_state);
	double stored_cursor = 0;
	if (lua_type(L, -1) == LUA_TNUMBER)
		stored_cursor = lua_tonumber(L, -1);
	lua_pop(L, 1);
	auto positiveModulo = [](double value, double divisor) {
		double result = std::fmod(value, divisor);
		if (result < 0)
			result += divisor;
		return result;
	};
	const double cursor =
			positiveModulo(stored_cursor, static_cast<double>(candidate_count)) + 1.0;
	std::string reason = no_reason;
	const double max_offset = std::min(2.0, static_cast<double>(candidate_count)) - 1.0;
	for (int offset = 0; offset <= static_cast<int>(max_offset); ++offset) {
		const int loop_top = lua_gettop(L);
		const double raw_index = cursor + offset - 1.0;
		const std::size_t index = static_cast<std::size_t>(positiveModulo(raw_index,
										  static_cast<double>(candidate_count))) +
								  1;
		lua_rawgeti(L, candidates, static_cast<lua_Integer>(index));
		const int candidate = absoluteIndex(L, -1);
		const std::string id = stringField(L, candidate, "id");
		const std::string kind = stringField(L, candidate, "kind");
		lua_pushvalue(L, 1);
		lua_pushnumber(L, positiveModulo(static_cast<double>(index),
								  static_cast<double>(candidate_count)) +
								  1.0);
		lua_settable(L, cursor_state);
		lua_pushlstring(L, id.data(), id.size());
		const int id_value = absoluteIndex(L, -1);
		const char *method = kind == "field"
									 ? "start_field_road_link"
									 : (kind == "stone" ? "start_quarry_road_link"
														: "start_square_road_link");
		callApiResults(L, api, method, {1, id_value}, 2);
		const int project_id = absoluteIndex(L, -1);
		const int job = absoluteIndex(L, -2);
		if (lua_toboolean(L, job)) {
			lua_pushvalue(L, job);
			lua_pushvalue(L, project_id);
			return 2;
		}
		reason = lua_toboolean(L, project_id) ? luaValueString(L, project_id) : reason;
		lua_settop(L, loop_top);
	}
	return pushNilMessage(L, reason);
}

} // namespace

int ModApiFmMob::l_native_village_register_service_paths_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	lua_createtable(L, 0, 0);
	const int cursor_state = absoluteIndex(L, -1);
	lua_pushvalue(L, api);
	lua_pushvalue(L, cursor_state);
	lua_pushcclosure(L, startFieldRoadLink, 2);
	lua_setfield(L, api, "start_field_road_link");
	lua_pushvalue(L, api);
	lua_pushvalue(L, cursor_state);
	lua_pushcclosure(L, startQuarryRoadLink, 2);
	lua_setfield(L, api, "start_quarry_road_link");
	lua_pushvalue(L, api);
	lua_pushvalue(L, cursor_state);
	lua_pushcclosure(L, startSquareRoadLink, 2);
	lua_setfield(L, api, "start_square_road_link");
	lua_pushvalue(L, api);
	lua_pushvalue(L, cursor_state);
	lua_pushcclosure(L, advanceServicePaths, 2);
	lua_setfield(L, api, "advance_service_paths");
	return 0;
}
