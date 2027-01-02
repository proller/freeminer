// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace
{
using namespace FmVillageLua;

bool safeNodePosition(lua_State *L, int api, int position)
{
	if (!hasApiFunction(L, api, "is_safe_node_position"))
		return false;
	callApi(L, api, "is_safe_node_position", {position}, 1);
	const bool safe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return safe;
}

bool insideVillage(lua_State *L, int api, int village, int position)
{
	if (!hasApiFunction(L, api, "inside_village"))
		return false;
	callApi(L, api, "inside_village", {village, position}, 1);
	const bool inside = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return inside;
}

bool isProtected(lua_State *L, int position, int actor)
{
	callCore(L, "is_protected", {position, actor}, 1);
	const bool protected_pos = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return protected_pos;
}

bool allowed(lua_State *L, int api, int village, int position, int actor)
{
	if (!safeNodePosition(L, api, position))
		return false;
	if (!insideVillage(L, api, village, position))
		return false;
	lua_pushliteral(L, "");
	const int empty_actor = absoluteIndex(L, -1);
	const bool result =
			!isProtected(L, position, actor) && !isProtected(L, position, empty_actor);
	lua_pop(L, 1);
	return result;
}

bool inspectGradeChange(lua_State *L, int position, int actor, const char *mode,
		bool stacked, bool send_stacked)
{
	lua_pushstring(L, mode);
	const int mode_index = absoluteIndex(L, -1);
	bool result = false;
	if (send_stacked) {
		lua_pushboolean(L, stacked ? 1 : 0);
		const int stacked_index = absoluteIndex(L, -1);
		callCore(L, "native_village_inspect_grade_change",
				{position, actor, mode_index, stacked_index}, 1);
		result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	} else {
		callCore(L, "native_village_inspect_grade_change", {position, actor, mode_index},
				1);
		result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	lua_pop(L, 1); // mode string
	return result;
}

std::string positionKey(double x, double y, double z)
{
	auto format = [](double value) {
		if (std::isfinite(value) && std::floor(value) == value &&
				std::fabs(value) < 9007199254740992.0)
			return std::to_string(static_cast<long long>(value));
		return std::to_string(value);
	};
	return format(x) + ":" + format(y) + ":" + format(z);
}

// Calls api._position(value) and leaves the resulting position table on top.
bool pushPositionFromApi(lua_State *L, int api, int value)
{
	if (!hasApiFunction(L, api, "_position"))
		return false;
	callApi(L, api, "_position", {value}, 1);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

// Calls api._copy(value) and leaves the copy on top.
void pushCopyViaApi(lua_State *L, int api, int value)
{
	if (!callApi(L, api, "_copy", {value}, 1))
		lua_pushnil(L);
}

bool nodeAt(lua_State *L, int position, std::string *name, double *param2)
{
	callCore(L, "get_node_or_nil", {position}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	name->assign(stringField(L, -1, "name"));
	*param2 = numberFieldOr(L, -1, "param2", 0.0);
	lua_pop(L, 1);
	return true;
}

bool standingAt(lua_State *L, int api, int position, int actor, int *out_index)
{
	if (!hasApiFunction(L, api, "find_standing"))
		return false;
	callApi(L, api, "find_standing", {position, actor}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	*out_index = absoluteIndex(L, -1);
	return true;
}

bool validPlan(lua_State *L, int api, int village, int plan, int actor, double rotation)
{
	const int base = lua_gettop(L);
	const auto fail = [L, base]() {
		lua_settop(L, base);
		return false;
	};

	lua_getfield(L, plan, "origin");
	const int raw_origin = absoluteIndex(L, -1);
	if (!pushPositionFromApi(L, api, raw_origin))
		return fail();
	lua_remove(L, raw_origin);
	const int origin = absoluteIndex(L, -1);
	double origin_y = 0, grade = 0;
	if (!numberField(L, plan, "grade", &grade) ||
			!numberField(L, origin, "y", &origin_y) || origin_y != grade + 1 ||
			!allowed(L, api, village, origin, actor))
		return fail();

	lua_createtable(L, 0, 5);
	const int result = absoluteIndex(L, -1);
	pushCopyViaApi(L, api, origin);
	lua_setfield(L, result, "origin");
	setNumberField(L, result, "grade", grade);
	setNumberField(L, result, "rotation", rotation);
	lua_createtable(L, 0, 0);
	const int cuts = absoluteIndex(L, -1);
	lua_pushvalue(L, cuts);
	lua_setfield(L, result, "cuts");
	lua_createtable(L, 0, 0);
	const int fills = absoluteIndex(L, -1);
	lua_pushvalue(L, fills);
	lua_setfield(L, result, "fills");

	int edits = 0;
	{
		const int pre_list = lua_gettop(L);
		lua_getfield(L, plan, "cuts");
		if (lua_istable(L, -1)) {
			const int proposed_list = absoluteIndex(L, -1);
			const std::size_t count = lua_objlen(L, proposed_list);
			for (std::size_t index = 1; index <= count; ++index) {
				const int iter_base = lua_gettop(L);
				lua_rawgeti(L, proposed_list, static_cast<lua_Integer>(index));
				const int proposed = absoluteIndex(L, -1);
				if (!lua_istable(L, proposed))
					return fail();
				lua_getfield(L, proposed, "pos");
				const int raw_pos = absoluteIndex(L, -1);
				if (!pushPositionFromApi(L, api, raw_pos))
					return fail();
				lua_remove(L, raw_pos);
				const int position = absoluteIndex(L, -1);
				lua_getfield(L, proposed, "expected");
				if (!lua_istable(L, -1))
					return fail();
				const int expected = absoluteIndex(L, -1);
				const std::string expected_name = stringField(L, expected, "name");
				const double expected_param2 = numberFieldOr(L, expected, "param2", 0.0);
				std::string node_name;
				double node_param2 = 0;
				bool ok = allowed(L, api, village, position, actor) &&
						nodeAt(L, position, &node_name, &node_param2) &&
						node_name == expected_name && node_param2 == expected_param2;
				int standing = 0;
				if (ok)
					ok = inspectGradeChange(L, position, actor, "cut", false, false) &&
						 standingAt(L, api, position, actor, &standing);
				if (!ok)
					return fail();
				lua_createtable(L, 0, 3);
				const int entry = absoluteIndex(L, -1);
				pushCopyViaApi(L, api, position);
				lua_setfield(L, entry, "pos");
				lua_createtable(L, 0, 2);
				const int expected_copy = absoluteIndex(L, -1);
				setStringField(L, expected_copy, "name", node_name);
				setNumberField(L, expected_copy, "param2", node_param2);
				lua_setfield(L, entry, "expected");
				lua_pushvalue(L, standing);
				lua_setfield(L, entry, "standing");
				rawArrayAppend(L, cuts, entry);
				++edits;
				lua_settop(L, iter_base);
			}
		}
		lua_settop(L, pre_list);
	}

	lua_newtable(L);
	const int planned = absoluteIndex(L, -1);
	{
		const int pre_list = lua_gettop(L);
		lua_getfield(L, plan, "fills");
		if (lua_istable(L, -1)) {
			const int fill_list = absoluteIndex(L, -1);
			const std::size_t count = lua_objlen(L, fill_list);
			for (std::size_t index = 1; index <= count; ++index) {
				const int iter_base = lua_gettop(L);
				lua_rawgeti(L, fill_list, static_cast<lua_Integer>(index));
				const int raw_pos = absoluteIndex(L, -1);
				if (!pushPositionFromApi(L, api, raw_pos))
					return fail();
				lua_remove(L, raw_pos);
				const int position = absoluteIndex(L, -1);
				double x = 0, y = 0, z = 0;
				std::string node_name;
				double node_param2 = 0;
				bool ok = readPosition(L, position, &x, &y, &z) &&
						allowed(L, api, village, position, actor) &&
						nodeAt(L, position, &node_name, &node_param2) &&
						node_name == "air";
				if (ok) {
					const std::string below_key = positionKey(x, y - 1, z);
					lua_getfield(L, planned, below_key.c_str());
					const bool stacked = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					ok = inspectGradeChange(L, position, actor, "fill", stacked, true);
				}
				if (!ok)
					return fail();
				const std::string own_key = positionKey(x, y, z);
				lua_pushboolean(L, 1);
				lua_setfield(L, planned, own_key.c_str());
				++edits;
				pushCopyViaApi(L, api, position);
				rawArrayAppend(L, fills, -1);
				lua_settop(L, iter_base);
			}
		}
		lua_settop(L, pre_list);
	}

	{
		const int pre_list = lua_gettop(L);
		lua_getfield(L, plan, "retained_supports");
		if (lua_istable(L, -1)) {
			const int supports = absoluteIndex(L, -1);
			const std::size_t count = lua_objlen(L, supports);
			for (std::size_t index = 1; index <= count; ++index) {
				const int iter_base = lua_gettop(L);
				lua_rawgeti(L, supports, static_cast<lua_Integer>(index));
				const int raw_pos = absoluteIndex(L, -1);
				if (!pushPositionFromApi(L, api, raw_pos))
					return fail();
				lua_remove(L, raw_pos);
				const int position = absoluteIndex(L, -1);
				const bool ok = allowed(L, api, village, position, actor) &&
						inspectGradeChange(L, position, actor, "keep", false, false);
				if (!ok)
					return fail();
				lua_settop(L, iter_base);
			}
		}
		lua_settop(L, pre_list);
	}

	if (edits > 16)
		return fail();
	lua_pushvalue(L, result);
	lua_replace(L, base + 1);
	lua_settop(L, base + 1);
	return true;
}

int comparePads(lua_State *L)
{
	const int first = 1;
	const int second = 2;
	auto editCount = [&](int plan) {
		std::size_t edits = 0;
		for (const char *field : {"cuts", "fills"}) {
			lua_getfield(L, plan, field);
			if (lua_istable(L, -1))
				edits += lua_objlen(L, -1);
			lua_pop(L, 1);
		}
		return edits;
	};
	const std::size_t edits_a = editCount(first);
	const std::size_t edits_b = editCount(second);
	if (edits_a != edits_b) {
		lua_pushboolean(L, edits_a < edits_b ? 1 : 0);
		return 1;
	}
	auto originCoordinate = [&](int plan, const char *axis) {
		lua_getfield(L, plan, "origin");
		const double value = lua_istable(L, -1) ? numberFieldOr(L, -1, axis, 0.0) : 0.0;
		lua_pop(L, 1);
		return value;
	};
	const double ay = originCoordinate(first, "y");
	const double by = originCoordinate(second, "y");
	if (ay != by) {
		lua_pushboolean(L, ay < by ? 1 : 0);
		return 1;
	}
	const double ax = originCoordinate(first, "x");
	const double bx = originCoordinate(second, "x");
	if (ax != bx) {
		lua_pushboolean(L, ax < bx ? 1 : 0);
		return 1;
	}
	const double az = originCoordinate(first, "z");
	const double bz = originCoordinate(second, "z");
	lua_pushboolean(L, az < bz ? 1 : 0);
	return 1;
}

int planNativePads(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (!hasCoreFunction(L, "native_village_plan_pads") || lua_type(L, 3) != LUA_TTABLE) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t origin_count = lua_objlen(L, 3);
	if (origin_count == 0 || origin_count > 32) {
		lua_pushnil(L);
		return 1;
	}
	double rotation = 0;
	if (!lua_isnoneornil(L, 5)) {
		if (!lua_isnumber(L, 5)) {
			lua_pushnil(L);
			return 1;
		}
		rotation = lua_tonumber(L, 5);
		if (rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270) {
			lua_pushnil(L);
			return 1;
		}
	}
	const int village = 1;
	const int template_id = 2;
	const int origins = 3;
	const int actor = 4;

	lua_pushnumber(L, rotation);
	const int rotation_index = absoluteIndex(L, -1);
	callApi(L, api, "get_template_cells", {template_id, rotation_index}, 1);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int cells = absoluteIndex(L, -1);
	struct FloorCell
	{
		double x, y, z;
	};
	std::vector<FloorCell> floor_cells;
	lua_pushnil(L);
	while (lua_next(L, cells) != 0) {
		const int cell = absoluteIndex(L, -1);
		lua_getfield(L, cell, "pos");
		double x = 0, y = 0, z = 0;
		const bool valid = readPosition(L, -1, &x, &y, &z);
		lua_pop(L, 1); // pos
		lua_pop(L, 1); // cell value
		if (valid && y == 0)
			floor_cells.push_back({x, 0, z});
	}
	lua_pop(L, 1); // cells
	if (floor_cells.empty() || floor_cells.size() > 64) {
		lua_pushnil(L);
		return 1;
	}
	std::sort(floor_cells.begin(), floor_cells.end(),
			[](const FloorCell &a, const FloorCell &b) {
				if (a.x != b.x)
					return a.x < b.x;
				return a.z < b.z;
			});
	lua_createtable(L, static_cast<int>(floor_cells.size()), 0);
	const int floor = absoluteIndex(L, -1);
	for (const FloorCell &cell : floor_cells) {
		pushPosition(L, cell.x, 0, cell.z);
		rawArrayAppend(L, floor, -1);
		lua_pop(L, 1);
	}
	lua_pushinteger(L, 4);
	const int max_shift = absoluteIndex(L, -1);
	lua_pushinteger(L, 3);
	const int max_fill = absoluteIndex(L, -1);
	lua_pushinteger(L, 16);
	const int max_edits = absoluteIndex(L, -1);
	callCore(L, "native_village_plan_pads",
			{origins, floor, max_shift, max_fill, max_edits}, 1);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int proposals = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int result = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, proposals); index <= count;
			++index) {
		lua_rawgeti(L, proposals, static_cast<lua_Integer>(index));
		const int proposal = absoluteIndex(L, -1);
		if (validPlan(L, api, village, proposal, actor, rotation)) {
			rawArrayAppend(L, result, -1);
			lua_pop(L, 1); // copied result entry
		}
		lua_pop(L, 1); // proposal
	}
	lua_getglobal(L, "table");
	lua_getfield(L, -1, "sort");
	lua_remove(L, -2);
	lua_pushvalue(L, result);
	lua_pushcfunction(L, comparePads);
	lua_call(L, 2, 0);
	lua_pushvalue(L, result);
	return 1;
}

} // namespace

int ModApiFmMob::l_native_village_register_flexible_sites_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	lua_pushvalue(L, api);
	lua_pushcclosure(L, planNativePads, 1);
	lua_setfield(L, api, "plan_native_pads");
	return 0;
}
