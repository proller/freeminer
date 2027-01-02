// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <vector>

namespace
{

void pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
}

void pushApiFunction(lua_State *L, const char *name)
{
	lua_getfield(L, lua_upvalueindex(1), name);
}

int callApi(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	const int before = lua_gettop(L);
	pushApiFunction(L, name);
	for (int index : arguments)
		lua_pushvalue(L, index);
	lua_call(L, static_cast<int>(arguments.size()), results);
	return lua_gettop(L) - before;
}

int callCore(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	const int before = lua_gettop(L);
	pushCoreFunction(L, name);
	for (int index : arguments)
		lua_pushvalue(L, index);
	lua_call(L, static_cast<int>(arguments.size()), results);
	return lua_gettop(L) - before;
}

std::string stringify(lua_State *L, int index)
{
	if (index < 0 && index > LUA_REGISTRYINDEX)
		index = lua_gettop(L) + index + 1;
	if (lua_type(L, index) == LUA_TSTRING || lua_type(L, index) == LUA_TNUMBER) {
		const char *value = lua_tostring(L, index);
		return value ? value : "nil";
	}
	lua_getglobal(L, "tostring");
	lua_pushvalue(L, index);
	lua_call(L, 1, 1);
	const char *value = lua_tostring(L, -1);
	std::string result = value ? value : "nil";
	lua_pop(L, 1);
	return result;
}

std::string positionKey(lua_State *L, int pos)
{
	std::string key;
	for (const char *field : {"x", "y", "z"}) {
		lua_getfield(L, pos, field);
		if (!key.empty())
			key.push_back(':');
		key += stringify(L, -1);
		lua_pop(L, 1);
	}
	return key;
}

bool truthyField(lua_State *L, int table, const char *field)
{
	lua_getfield(L, table, field);
	const bool result = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return result;
}

bool sameNumberFieldOrZero(lua_State *L, int left, const char *left_field, int right,
		const char *right_field)
{
	lua_getfield(L, left, left_field);
	const lua_Number left_value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_getfield(L, right, right_field);
	const lua_Number right_value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 2);
	return left_value == right_value;
}

void pushError(lua_State *L, int base, const char *message)
{
	lua_settop(L, base);
	lua_pushnil(L);
	lua_pushstring(L, message);
}

bool pushSurfaceNode(lua_State *L, int surfaces, int pos)
{
	if (!lua_istable(L, surfaces) || !lua_istable(L, pos)) {
		lua_pushnil(L);
		return false;
	}
	const std::string key = positionKey(L, pos);
	lua_getfield(L, surfaces, key.c_str());
	return lua_toboolean(L, -1) != 0;
}

bool pushExpectedTemplateNode(
		lua_State *L, int template_steps, int project_origin, int pos)
{
	const size_t count =
			lua_istable(L, template_steps) ? lua_objlen(L, template_steps) : 0;
	for (size_t index = 1; index <= count; ++index) {
		lua_rawgeti(L, template_steps, static_cast<lua_Integer>(index));
		const int step = lua_gettop(L);
		lua_getfield(L, step, "pos");
		const int offset = lua_gettop(L);
		bool matches = lua_istable(L, offset) && lua_istable(L, project_origin) &&
					   lua_istable(L, pos);
		for (const char *field : {"x", "y", "z"}) {
			lua_getfield(L, project_origin, field);
			lua_getfield(L, offset, field);
			const lua_Number expected = lua_tonumber(L, -2) + lua_tonumber(L, -1);
			lua_pop(L, 2);
			lua_getfield(L, pos, field);
			matches = matches && lua_isnumber(L, -1) && lua_tonumber(L, -1) == expected;
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (matches) {
			lua_getfield(L, step, "node");
			lua_remove(L, -2);
			return lua_toboolean(L, -1) != 0;
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return false;
}

bool bedWitness(lua_State *L, int village, int project, int *witness)
{
	const int base = lua_gettop(L);
	lua_getfield(L, project, "template");
	lua_getfield(L, project, "rotation");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
	}
	lua_getfield(L, project, "template_definition");
	const int template_index = lua_gettop(L) - 2;
	callApi(L, "get_template_cells",
			{template_index, template_index + 1, template_index + 2}, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	const int cells = lua_gettop(L);
	lua_getfield(L, village, "beds");
	const int beds = lua_gettop(L);
	std::vector<std::string> bed_ids;
	if (lua_istable(L, beds)) {
		lua_pushnil(L);
		while (lua_next(L, beds) != 0) {
			bed_ids.push_back(stringify(L, -2));
			lua_pop(L, 1);
		}
	}
	std::sort(bed_ids.begin(), bed_ids.end());

	lua_pushnil(L);
	while (lua_next(L, cells) != 0) {
		const int cell = lua_gettop(L);
		if (truthyField(L, cell, "bed")) {
			lua_getfield(L, project, "origin");
			const int project_origin = lua_gettop(L);
			lua_getfield(L, cell, "pos");
			const int offset = lua_gettop(L);
			if (lua_istable(L, project_origin) && lua_istable(L, offset)) {
				lua_createtable(L, 0, 3);
				const int pos = lua_gettop(L);
				for (const char *field : {"x", "y", "z"}) {
					lua_getfield(L, project_origin, field);
					lua_getfield(L, offset, field);
					lua_pushnumber(L, lua_tonumber(L, -2) + lua_tonumber(L, -1));
					lua_setfield(L, pos, field);
					lua_pop(L, 2);
				}
				for (const std::string &id : bed_ids) {
					lua_getfield(L, village, "beds");
					lua_getfield(L, -1, id.c_str());
					const int bed = lua_gettop(L);
					if (lua_istable(L, bed)) {
						lua_getfield(L, bed, "pos");
						const int bed_pos = lua_gettop(L);
						bool close = false;
						if (lua_istable(L, bed_pos)) {
							pushApiFunction(L, "near");
							lua_pushvalue(L, bed_pos);
							lua_pushvalue(L, pos);
							lua_pushnumber(L, 0.01);
							lua_call(L, 3, 1);
							close = lua_toboolean(L, -1) != 0;
							lua_pop(L, 1);
						}
						if (close) {
							lua_getfield(L, village, "setup_actor");
							const int actor = lua_gettop(L);
							callApi(L, "inspect_bed", {village, bed, actor}, 1);
							const bool inspected = lua_toboolean(L, -1) != 0;
							lua_pop(L, 2);
							if (inspected) {
								lua_createtable(L, 0, 5);
								const int result = lua_gettop(L);
								lua_pushboolean(L, true);
								lua_setfield(L, result, "verified");
								lua_pushliteral(L, "habitable_house");
								lua_setfield(L, result, "kind");
								lua_getfield(L, project, "id");
								const std::string project_id = stringify(L, -1);
								lua_pop(L, 1);
								lua_pushlstring(L, project_id.data(), project_id.size());
								lua_setfield(L, result, "project");
								lua_pushlstring(L, id.data(), id.size());
								lua_setfield(L, result, "bed");
								callApi(L, "_copy", {pos}, 1);
								lua_setfield(L, result, "pos");
								lua_pushvalue(L, result);
								lua_replace(L, base + 1);
								lua_settop(L, base + 1);
								*witness = base + 1;
								return true;
							}
						}
						lua_remove(L, bed_pos);
					}
					lua_pop(L, 2);
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 2);
		}
		lua_pop(L, 1);
	}
	lua_settop(L, base);
	*witness = 0;
	return false;
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_sector_goal_data_key(lua_State *L)
{
	const char *value = luaL_checkstring(L, 1);
	lua_pushliteral(L, "sector:");
	lua_pushstring(L, value);
	lua_concat(L, 2);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_sector_goal_data_population(lua_State *L)
{
	return callCore(L, "native_village_resident_count", {1}, 1);
}

int ModApiFmVillagePlanning::l_native_village_sector_goal_data_plots(lua_State *L)
{
	return callCore(L, "native_village_sector_plots", {1, 2}, 1);
}

int ModApiFmVillagePlanning::l_native_village_sector_goal_data_ensure_all(lua_State *L)
{
	const int before = lua_gettop(L);
	pushCoreFunction(L, "native_village_ensure_sector_goals");
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_call(L, 2, LUA_MULTRET);
	return lua_gettop(L) - before;
}

int ModApiFmVillagePlanning::l_native_village_sector_goal_data_road_receipt(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int base = lua_gettop(L);
	const int village = 1;
	const int sector = 2;
	lua_getfield(L, sector, "road_project_id");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		pushError(L, base, "road has not been committed");
		return 2;
	}
	const int id = lua_gettop(L);
	const std::string project_key = stringify(L, id);
	lua_getfield(L, sector, "road_ready");
	const bool road_ready = lua_isboolean(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!road_ready) {
		pushError(L, base, "road has not been committed");
		return 2;
	}
	lua_getfield(L, village, "projects");
	if (!lua_istable(L, -1)) {
		pushError(L, base, "road project is incomplete");
		return 2;
	}
	lua_getfield(L, -1, project_key.c_str());
	const int project = lua_gettop(L);
	if (!lua_istable(L, project) || !truthyField(L, project, "complete")) {
		pushError(L, base, "road project is incomplete");
		return 2;
	}
	lua_getfield(L, sector, "path");
	const int path = lua_gettop(L);
	lua_getfield(L, sector, "road_cells");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		if (lua_istable(L, path))
			lua_getfield(L, path, "cells");
		else
			lua_pushnil(L);
	}
	const int cells = lua_gettop(L);
	if (!lua_istable(L, cells) || lua_objlen(L, cells) > 64) {
		pushError(L, base, "road receipt is missing its cells");
		return 2;
	}
	const size_t cell_count = lua_objlen(L, cells);
	lua_getfield(L, village, "pending_house_plot");
	const int pending = lua_gettop(L);
	lua_getfield(L, project, "template");
	lua_getfield(L, project, "template_definition");
	const int before_template = lua_gettop(L);
	callApi(L, "get_build_template_definition", {before_template - 1, before_template},
			1);
	const int template_index = lua_gettop(L);
	if (lua_istable(L, template_index))
		lua_getfield(L, template_index, "steps");
	else
		lua_pushnil(L);
	const int template_steps = lua_gettop(L);
	for (size_t index = 1; index <= cell_count; ++index) {
		lua_rawgeti(L, cells, static_cast<lua_Integer>(index));
		const int pos = lua_gettop(L);
		if (!lua_istable(L, pos)) {
			pushError(L, base, "road cell changed or is protected");
			return 2;
		}
		bool expected_found = false;
		lua_getfield(L, sector, "road_surfaces");
		const int sector_surfaces = lua_gettop(L);
		expected_found = pushSurfaceNode(L, sector_surfaces, pos);
		lua_remove(L, sector_surfaces);
		if (!expected_found)
			lua_pop(L, 1);
		if (!expected_found && lua_istable(L, pending)) {
			lua_getfield(L, pending, "road_surfaces");
			const int pending_surfaces = lua_gettop(L);
			expected_found = pushSurfaceNode(L, pending_surfaces, pos);
			lua_remove(L, pending_surfaces);
			if (!expected_found)
				lua_pop(L, 1);
		}
		if (!expected_found) {
			lua_getfield(L, project, "origin");
			const int origin = lua_gettop(L);
			expected_found = pushExpectedTemplateNode(L, template_steps, origin, pos);
			lua_remove(L, origin);
		}
		const int expected = lua_gettop(L);
		if (!expected_found || !lua_istable(L, expected)) {
			pushError(L, base, "road cell changed or is protected");
			return 2;
		}
		if (callApi(L, "is_safe_node_position", {pos}, 1) == 0 || !lua_toboolean(L, -1)) {
			pushError(L, base, "road cell changed or is protected");
			return 2;
		}
		lua_pop(L, 1);
		callCore(L, "get_node_or_nil", {pos}, 1);
		const int node = lua_gettop(L);
		if (!lua_istable(L, node) ||
				!sameNumberFieldOrZero(L, node, "param2", expected, "param2")) {
			pushError(L, base, "road cell changed or is protected");
			return 2;
		}
		lua_getfield(L, node, "name");
		lua_getfield(L, expected, "name");
		const bool same_name = lua_rawequal(L, -1, -2) != 0;
		lua_pop(L, 2);
		if (!same_name) {
			pushError(L, base, "road cell changed or is protected");
			return 2;
		}
		lua_getfield(L, sector, "actor");
		if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_getfield(L, village, "setup_actor");
		}
		const int actor = lua_gettop(L);
		callCore(L, "is_protected", {pos, actor}, 1);
		const bool protected_actor = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_pushliteral(L, "");
		const int empty_actor = lua_gettop(L);
		callCore(L, "is_protected", {pos, empty_actor}, 1);
		const bool protected_empty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		if (protected_actor || protected_empty) {
			pushError(L, base, "road cell changed or is protected");
			return 2;
		}
		lua_settop(L, pos - 1);
	}

	if (lua_istable(L, path))
		lua_getfield(L, path, "source_road");
	else
		lua_pushnil(L);
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, sector, "source_road");
	}
	const int source = lua_gettop(L);
	lua_getfield(L, sector, "road_entrance");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		if (lua_istable(L, pending))
			lua_getfield(L, pending, "entrance");
		else
			lua_pushnil(L);
		if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			if (lua_istable(L, path))
				lua_getfield(L, path, "entrance");
			else
				lua_pushnil(L);
		}
	}
	const int entrance = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_has_ground_path");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1) || !lua_toboolean(L, source) ||
			!lua_toboolean(L, entrance)) {
		pushError(L, base, "road no longer has a two-way village route");
		return 2;
	}
	lua_pushvalue(L, source);
	lua_pushvalue(L, entrance);
	lua_pushinteger(L, 1);
	lua_pushinteger(L, 2);
	lua_call(L, 4, 1);
	const bool forward = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_has_ground_path");
	lua_remove(L, -2);
	lua_pushvalue(L, entrance);
	lua_pushvalue(L, source);
	lua_pushinteger(L, 1);
	lua_pushinteger(L, 2);
	lua_call(L, 4, 1);
	const bool reverse = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!forward || !reverse) {
		pushError(L, base, "road no longer has a two-way village route");
		return 2;
	}
	lua_createtable(L, 0, 6);
	const int receipt = lua_gettop(L);
	lua_pushboolean(L, true);
	lua_setfield(L, receipt, "verified");
	lua_pushliteral(L, "verified_road");
	lua_setfield(L, receipt, "kind");
	lua_pushlstring(L, project_key.data(), project_key.size());
	lua_setfield(L, receipt, "project");
	callApi(L, "_copy", {source}, 1);
	lua_setfield(L, receipt, "source");
	callApi(L, "_copy", {entrance}, 1);
	lua_setfield(L, receipt, "entrance");
	lua_pushinteger(L, static_cast<lua_Integer>(cell_count));
	lua_setfield(L, receipt, "cells");
	lua_pushvalue(L, receipt);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_sector_goal_data_house_witness(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TNUMBER);
	const int base = lua_gettop(L);
	const int village = 1;
	const int sector = 2;
	lua_getfield(L, village, "projects");
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int projects = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, projects) != 0) {
		const int project = lua_gettop(L);
		const bool complete = truthyField(L, project, "complete");
		lua_getfield(L, project, "sector_id");
		lua_getfield(L, sector, "id");
		const bool same_sector = lua_rawequal(L, -1, -2) != 0;
		lua_pop(L, 2);
		lua_getfield(L, project, "sector_slot");
		const bool same_slot =
				lua_isnumber(L, -1) && lua_tonumber(L, -1) == lua_tonumber(L, 3);
		lua_pop(L, 1);
		if (complete && same_sector && same_slot) {
			int witness = 0;
			if (bedWitness(L, village, project, &witness)) {
				const int result = witness;
				lua_getfield(L, sector, "id");
				lua_setfield(L, result, "sector");
				lua_pushvalue(L, 3);
				lua_setfield(L, result, "slot");
				lua_pushvalue(L, result);
				return 1;
			}
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	(void)base;
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_sector_goal_data_houses_receipt(
		lua_State *L)
{
	return callCore(L, "native_village_sector_houses_receipt",
			{lua_upvalueindex(1), 1, 2}, LUA_MULTRET);
}

int ModApiFmVillagePlanning::l_native_village_register_sector_goal_data_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "_sector_goal_data");
	luaL_checktype(L, -1, LUA_TTABLE);
	const int data = lua_gettop(L);
	const struct
	{
		const char *name;
		lua_CFunction function;
	} methods[] = {{"key", l_native_village_sector_goal_data_key},
			{"population", l_native_village_sector_goal_data_population},
			{"plots", l_native_village_sector_goal_data_plots},
			{"ensure_all", l_native_village_sector_goal_data_ensure_all},
			{"road_receipt", l_native_village_sector_goal_data_road_receipt},
			{"house_witness", l_native_village_sector_goal_data_house_witness},
			{"houses_receipt", l_native_village_sector_goal_data_houses_receipt}};
	for (const auto &method : methods) {
		if (method.function == l_native_village_sector_goal_data_key) {
			lua_pushcfunction(L, method.function);
		} else {
			lua_pushvalue(L, 1);
			lua_pushcclosure(L, method.function, 1);
		}
		lua_setfield(L, data, method.name);
	}
	return 0;
}
