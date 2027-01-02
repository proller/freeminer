// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace
{
bool successorCallCore(lua_State *L, const char *name, int arguments, int results)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

bool successorCallApi(lua_State *L, int api, const char *name, int arguments, int results)
{
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

bool successorReadPosition(
		lua_State *L, int position, lua_Number *x, lua_Number *y, lua_Number *z)
{
	if (!lua_istable(L, position))
		return false;
	lua_getfield(L, position, "x");
	const bool valid_x = lua_isnumber(L, -1);
	*x = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, position, "y");
	const bool valid_y = lua_isnumber(L, -1);
	*y = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, position, "z");
	const bool valid_z = lua_isnumber(L, -1);
	*z = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid_x && valid_y && valid_z;
}

void successorPushPosition(lua_State *L, lua_Number x, lua_Number y, lua_Number z)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool successorPositionEqual(lua_State *L, int first, int second)
{
	if (!lua_istable(L, first) || !lua_istable(L, second))
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, first, axis);
		lua_getfield(L, second, axis);
		const bool equal = lua_isnumber(L, -2) && lua_isnumber(L, -1) &&
						   lua_tonumber(L, -2) == lua_tonumber(L, -1);
		lua_pop(L, 2);
		if (!equal)
			return false;
	}
	return true;
}

bool successorCopy(lua_State *L, int api, int value)
{
	lua_getfield(L, api, "_copy");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	return true;
}

bool successorNodeName(lua_State *L, int position, std::string *name)
{
	const int base = lua_gettop(L);
	lua_pushvalue(L, position);
	if (!successorCallCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "name");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return false;
	}
	*name = lua_tostring(L, -1);
	lua_pop(L, 2);
	return true;
}

struct TreeCell
{
	lua_Number x;
	lua_Number y;
	lua_Number z;
};

void setString(lua_State *L, int table, const char *field, const char *value)
{
	lua_pushstring(L, value);
	lua_setfield(L, table, field);
}

void setNumber(lua_State *L, int table, const char *field, lua_Number value)
{
	lua_pushnumber(L, value);
	lua_setfield(L, table, field);
}

void setCopy(lua_State *L, int api, int table, const char *field, int value)
{
	if (successorCopy(L, api, value))
		lua_setfield(L, table, field);
}
} // namespace

int ModApiFmMob::l_native_mob_register_managed_successors(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2))
		return luaL_argerror(L, !lua_istable(L, 1) ? 1 : 2,
				"villager API and tree definitions expected");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_mob_managed_successors, 2);
	lua_setfield(L, 1, "managed_harvest_successors");
	return 0;
}

int ModApiFmMob::l_native_mob_managed_successors(lua_State *L)
{
	if (!lua_istable(L, lua_upvalueindex(1)) || !lua_istable(L, lua_upvalueindex(2)) ||
			!lua_istable(L, 1))
		return luaL_error(L, "managed harvest successor context is unavailable");
	luaL_checkstack(L, 40, "managed harvest successor stack");
	const int base = lua_gettop(L);
	const auto fail = [L, base](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	const int api = lua_upvalueindex(1), trunks = lua_upvalueindex(2), job = 1;
	lua_getfield(L, job, "managed_adapter");
	const std::string adapter = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	if (adapter == "path_repair_cut") {
		lua_getfield(L, api, "path_repair_cut_successors");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, job);
			lua_call(L, 1, 1);
			if (lua_toboolean(L, -1))
				return 1;
			lua_pop(L, 1);
		}
		lua_createtable(L, 0, 0);
		return 1;
	}
	if (adapter == "stuck_path_cut" || adapter == "grade" ||
			adapter == "bootstrap_flora" || adapter == "field_flora" ||
			adapter == "room_extension" || adapter == "snow" ||
			adapter == "perimeter_dismantle" || adapter == "quarry_overburden" ||
			adapter == "quarry_descent" || adapter == "quarry_descent_clearance" ||
			adapter == "quarry_escape") {
		lua_createtable(L, 0, 0);
		return 1;
	}
	if (adapter == "wheat" || adapter == "crop") {
		lua_getfield(L, job, "work_pos");
		const int work = lua_gettop(L);
		lua_Number x = 0, y = 0, z = 0;
		if (!successorReadPosition(L, work, &x, &y, &z))
			return fail("crop work position unavailable");
		lua_createtable(L, 1, 0);
		const int successors = lua_gettop(L);
		lua_createtable(L, 0, 10);
		const int successor = lua_gettop(L);
		setString(L, successor, "kind", "replant");
		lua_getfield(L, job, "target");
		const int target = lua_gettop(L);
		setCopy(L, api, successor, "target", target);
		lua_pop(L, 1);
		successorPushPosition(L, x, y - 1, z);
		lua_setfield(L, successor, "work_pos");
		lua_getfield(L, job, "soil_node");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "farming:soil_wet");
		}
		lua_createtable(L, 0, 2);
		lua_pushvalue(L, -2);
		lua_setfield(L, -2, "name");
		lua_pushinteger(L, 0);
		lua_setfield(L, -2, "param2");
		lua_remove(L, -2);
		lua_setfield(L, successor, "expected");
		lua_getfield(L, job, "sapling_name");
		lua_setfield(L, successor, "sapling");
		lua_getfield(L, job, "sapling_reservation");
		const int reservation = lua_gettop(L);
		setCopy(L, api, successor, "sapling_reservation", reservation);
		lua_pop(L, 1);
		for (const char *field : {"actor", "area_id"}) {
			lua_getfield(L, job, field);
			lua_setfield(L, successor, field);
		}
		setString(L, successor, "role", "farmer");
		setNumber(L, successor, "priority", 70);
		lua_rawseti(L, successors, 1);
		return 1;
	}
	const int expected = [&]() {
		lua_getfield(L, job, "expected");
		return lua_gettop(L);
	}();
	lua_getfield(L, expected, "name");
	const std::string expected_name =
			lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	lua_getfield(L, job, "work_pos");
	const int work = lua_gettop(L);
	lua_Number wx = 0, wy = 0, wz = 0;
	if (!successorReadPosition(L, work, &wx, &wy, &wz))
		return fail("tree work position unavailable");
	lua_getfield(L, job, "tree_base");
	int base_position = 0;
	lua_Number bx = 0, by = 0, bz = 0;
	if (successorReadPosition(L, -1, &bx, &by, &bz)) {
		base_position = lua_gettop(L);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, job, "tree_cells");
	const int cells = lua_gettop(L);
	std::vector<TreeCell> remaining;
	if (lua_istable(L, cells)) {
		for (size_t index = 1; index <= lua_objlen(L, cells); ++index) {
			lua_rawgeti(L, cells, index);
			const int cell = lua_gettop(L);
			lua_Number cx = 0, cy = 0, cz = 0;
			if (successorReadPosition(L, cell, &cx, &cy, &cz)) {
				if (!base_position || cy < by) {
					bx = cx;
					by = cy;
					bz = cz;
					base_position = -1;
				}
				const bool current = cx == wx && cy == wy && cz == wz;
				if (!current) {
					std::string current_name;
					if (successorNodeName(L, cell, &current_name) &&
							current_name == expected_name)
						remaining.push_back({cx, cy, cz});
				}
			}
			lua_pop(L, 1);
		}
	}
	if (!base_position)
		return fail("tree base unavailable");
	successorPushPosition(L, bx, by, bz);
	base_position = lua_gettop(L);
	std::sort(remaining.begin(), remaining.end(),
			[](const TreeCell &a, const TreeCell &b) { return a.y < b.y; });
	lua_getfield(L, job, "actor");
	const int actor = lua_gettop(L);
	lua_getfield(L, job, "target");
	const int old_target = lua_gettop(L);
	lua_getfield(L, job, "sapling_reservation");
	const int old_reservation = lua_gettop(L);
	lua_getfield(L, job, "area_id");
	const int area_id = lua_gettop(L);
	if (!remaining.empty()) {
		const TreeCell &cell = remaining.front();
		successorPushPosition(L, cell.x, cell.y, cell.z);
		const int cut_position = lua_gettop(L);
		lua_getfield(L, api, "find_standing");
		if (!lua_isfunction(L, -1))
			return fail("tree changed");
		lua_pushvalue(L, cut_position);
		lua_pushvalue(L, actor);
		lua_pushinteger(L, 3);
		lua_call(L, 3, 1);
		if (!lua_istable(L, -1))
			return fail("tree changed");
		const int standing = lua_gettop(L);
		std::string current_name;
		if (!successorNodeName(L, cut_position, &current_name) ||
				current_name != expected_name)
			return fail("tree changed");
		lua_pushvalue(L, job);
		if (!successorCallApi(L, api, "_copy", 1, 1) || !lua_istable(L, -1))
			return fail("tree changed");
		const int cut_job = lua_gettop(L);
		for (const char *field :
				{"id", "harvest_phase", "harvest_resident", "resident"}) {
			lua_pushnil(L);
			lua_setfield(L, cut_job, field);
		}
		setCopy(L, api, cut_job, "work_pos", cut_position);
		lua_pushvalue(L, standing);
		lua_setfield(L, cut_job, "target");
		lua_createtable(L, static_cast<int>(remaining.size()), 0);
		for (size_t index = 0; index < remaining.size(); ++index) {
			successorPushPosition(
					L, remaining[index].x, remaining[index].y, remaining[index].z);
			lua_rawseti(L, -2, static_cast<int>(index + 1));
		}
		lua_setfield(L, cut_job, "tree_cells");
		setCopy(L, api, cut_job, "tree_base", base_position);
		lua_getfield(L, cut_job, "expected");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_createtable(L, 0, 2);
		}
		const int cut_expected = lua_gettop(L);
		lua_pushlstring(L, current_name.data(), current_name.size());
		lua_setfield(L, cut_expected, "name");
		int current_node = 0;
		std::string ignored;
		lua_Number current_param2 = 0;
		lua_pushvalue(L, cut_position);
		if (successorCallCore(L, "get_node_or_nil", 1, 1) && lua_istable(L, -1)) {
			current_node = lua_gettop(L);
			lua_getfield(L, current_node, "param2");
			current_param2 = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
			lua_pop(L, 1);
		}
		if (current_node)
			lua_pop(L, 1);
		lua_pushnumber(L, current_param2);
		lua_setfield(L, cut_expected, "param2");
		lua_setfield(L, cut_job, "expected");
		setNumber(L, cut_job, "priority", 95);
		lua_createtable(L, 1, 0);
		lua_pushvalue(L, cut_job);
		lua_rawseti(L, -2, 1);
		return 1;
	}
	lua_getfield(L, trunks, expected_name.c_str());
	const int sapling = lua_gettop(L);
	lua_getfield(L, api, "find_standing");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, base_position);
		lua_pushvalue(L, actor);
		lua_call(L, 2, 1);
	} else {
		lua_pushnil(L);
	}
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		if (!successorCopy(L, api, old_target))
			return fail("tree target unavailable");
	}
	const int target = lua_gettop(L);
	lua_createtable(L, 0, 10);
	const int successor = lua_gettop(L);
	setString(L, successor, "kind", "replant");
	lua_pushvalue(L, target);
	lua_setfield(L, successor, "target");
	setCopy(L, api, successor, "work_pos", base_position);
	lua_createtable(L, 0, 2);
	setString(L, -1, "name", "air");
	setNumber(L, -1, "param2", 0);
	lua_setfield(L, successor, "expected");
	lua_pushvalue(L, sapling);
	lua_setfield(L, successor, "sapling");
	setCopy(L, api, successor, "sapling_reservation", old_reservation);
	lua_pushvalue(L, actor);
	lua_setfield(L, successor, "actor");
	lua_pushvalue(L, area_id);
	lua_setfield(L, successor, "area_id");
	setString(L, successor, "role", "lumberjack");
	setNumber(L, successor, "priority", 70);
	lua_createtable(L, 1, 0);
	lua_pushvalue(L, successor);
	lua_rawseti(L, -2, 1);
	return 1;
}
