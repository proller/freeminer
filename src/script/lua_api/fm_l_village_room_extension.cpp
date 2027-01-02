// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace FmVillageLua;

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

std::string stringValue(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TSTRING)
		return std::string();
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	return text ? std::string(text, length) : std::string();
}

std::string valueText(lua_State *L, int index)
{
	return luaValueString(L, index);
}

int pushVillageView(
		lua_State *L, int api, int id, std::initializer_list<const char *> fields)
{
	pushCoreFields(L, fields);
	const int field_list = absoluteIndex(L, -1);
	if (hasCoreFunction(L, "native_village_store_fields")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_fields");
		lua_remove(L, -2);
		lua_pushvalue(L, id);
		lua_pushvalue(L, field_list);
		lua_call(L, 2, 1);
		if (lua_toboolean(L, -1))
			return absoluteIndex(L, -1);
		lua_pop(L, 1);
	}
	callApiResults(L, api, "_load", {id}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	return absoluteIndex(L, -1);
}

int roomView(lua_State *L, int api, int id)
{
	return pushVillageView(L, api, id,
			{"alarm", "beds", "food", "food_checked_at", "jobs", "next_job",
					"next_project", "population_cap", "projects", "residents",
					"resource_areas", "room_extension", "setup_actor", "stockpile"});
}

bool isProtected(lua_State *L, int pos, int actor)
{
	callCoreResults(L, "is_protected", {pos, actor}, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool isProtectedEmpty(lua_State *L, int pos)
{
	lua_pushliteral(L, "");
	const int empty = absoluteIndex(L, -1);
	const bool value = isProtected(L, pos, empty);
	lua_pop(L, 1);
	return value;
}

std::string positionKey(lua_State *L, int pos)
{
	lua_getfield(L, pos, "x");
	std::string x = valueText(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, pos, "y");
	std::string y = valueText(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, pos, "z");
	std::string z = valueText(L, -1);
	lua_pop(L, 1);
	return x + ":" + y + ":" + z;
}

bool samePos(lua_State *L, int first, int second)
{
	if (!lua_toboolean(L, first) || !lua_toboolean(L, second) || !lua_istable(L, first) ||
			!lua_istable(L, second))
		return false;
	double ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
	return readPosition(L, first, &ax, &ay, &az) &&
		   readPosition(L, second, &bx, &by, &bz) && ax == bx && ay == by && az == bz;
}

void pushRotated(lua_State *L, int pos, int rotation)
{
	double x = 0, y = 0, z = 0;
	readPosition(L, pos, &x, &y, &z);
	const double rot = lua_isnumber(L, rotation) ? lua_tonumber(L, rotation) : 0;
	if (rot == 90)
		pushPosition(L, -z, y, x);
	else if (rot == 180)
		pushPosition(L, -x, y, -z);
	else if (rot == 270)
		pushPosition(L, z, y, -x);
	else
		pushPosition(L, x, y, z);
}

void pushWorldPosition(
		lua_State *L, int origin, double x, double y, double z, int rotation)
{
	double rx = x, ry = y, rz = z;
	if (rotation == 90) {
		rx = -z;
		rz = x;
	} else if (rotation == 180) {
		rx = -x;
		rz = -z;
	} else if (rotation == 270) {
		rx = z;
		rz = -x;
	}
	double ox = 0, oy = 0, oz = 0;
	readPosition(L, origin, &ox, &oy, &oz);
	pushPosition(L, ox + rx, oy + ry, oz + rz);
}

bool occupiedSourceBed(lua_State *L, int api, int village, int project, int actor)
{
	if (!lua_toboolean(L, project) || !lua_istable(L, project) ||
			!truthyField(L, project, "origin"))
		return false;
	lua_getfield(L, project, "origin");
	const int origin = absoluteIndex(L, -1);
	lua_getfield(L, project, "rotation");
	const double rotation =
			lua_toboolean(L, -1) && lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	pushWorldPosition(L, origin, 1, 1, 1, static_cast<int>(rotation));
	const int expected = absoluteIndex(L, -1);
	lua_getfield(L, village, "beds");
	const int beds = absoluteIndex(L, -1);
	if (lua_istable(L, beds)) {
		lua_pushnil(L);
		while (lua_next(L, beds) != 0) {
			const int value_top = lua_gettop(L);
			const int bed = absoluteIndex(L, value_top);
			bool matches = false;
			if (lua_istable(L, bed)) {
				lua_getfield(L, bed, "pos");
				const int bed_pos = absoluteIndex(L, -1);
				matches = samePos(L, bed_pos, expected) &&
						  truthyField(L, bed, "resident") &&
						  truthyField(L, bed, "usable");
				lua_pop(L, 1);
				if (matches)
					matches = apiCallTruthy(L, api, "inspect_bed", {village, bed, actor});
			}
			lua_settop(L, value_top - 1);
			if (matches)
				return true;
		}
	}
	return false;
}

bool sourceMatches(lua_State *L, int api, int project)
{
	lua_getfield(L, project, "rotation");
	const bool have_rot = lua_toboolean(L, -1) && lua_isnumber(L, -1);
	const double rotation = have_rot ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270)
		return false;
	lua_getfield(L, project, "template");
	const int tpl = absoluteIndex(L, -1);
	lua_getfield(L, project, "template_definition");
	const int tdef = absoluteIndex(L, -1);
	lua_pushnumber(L, rotation);
	const int rot = absoluteIndex(L, -1);
	callApiResults(L, api, "get_template_cells", {tpl, rot, tdef}, 1);
	const int cells = absoluteIndex(L, -1);
	if (!lua_toboolean(L, cells) || !lua_istable(L, cells))
		return false;
	lua_getfield(L, project, "origin");
	const int origin = absoluteIndex(L, -1);
	double ox = 0, oy = 0, oz = 0;
	readPosition(L, origin, &ox, &oy, &oz);
	lua_pushnil(L);
	while (lua_next(L, cells) != 0) {
		const int value_top = lua_gettop(L);
		const int cell = absoluteIndex(L, value_top);
		bool ok = lua_istable(L, cell);
		if (ok) {
			lua_getfield(L, cell, "pos");
			const int cell_pos = absoluteIndex(L, -1);
			double px = 0, py = 0, pz = 0;
			const bool have_pos = readPosition(L, cell_pos, &px, &py, &pz);
			lua_pop(L, 1);
			ok = have_pos;
			if (ok) {
				pushPosition(L, ox + px, oy + py, oz + pz);
				const int pos = absoluteIndex(L, -1);
				ok = apiCallTruthy(L, api, "is_safe_node_position", {pos});
				if (ok) {
					callCoreResults(L, "get_node_or_nil", {pos}, 1);
					const int node = absoluteIndex(L, -1);
					ok = lua_toboolean(L, node) != 0 && lua_istable(L, node);
					if (ok)
						ok = apiCallTruthy(L, api, "_build_cell_matches", {cell, node});
				}
			}
		}
		lua_settop(L, value_top - 1);
		if (!ok)
			return false;
	}
	return true;
}

bool activeProject(lua_State *L, int village)
{
	lua_getfield(L, village, "projects");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int projects = absoluteIndex(L, -1);
	bool active = false;
	lua_pushnil(L);
	while (lua_next(L, projects) != 0) {
		const int value_top = lua_gettop(L);
		if (lua_istable(L, -1) && !truthyField(L, -1, "complete")) {
			active = true;
			lua_settop(L, value_top - 1);
			break;
		}
		lua_settop(L, value_top - 1);
	}
	return active;
}

int pushStockAvailable(lua_State *L, int api, int village, int actor)
{
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 1);
	const int stacks = absoluteIndex(L, -1);
	if (!lua_toboolean(L, stacks) || !lua_istable(L, stacks)) {
		lua_pushnil(L);
		return absoluteIndex(L, -1);
	}
	lua_createtable(L, 0, 0);
	const int result = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, stacks); index <= count; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, stacks, static_cast<lua_Integer>(index));
		const int value = absoluteIndex(L, -1);
		if (pushLuaItemStack(L, value)) {
			const int stack = absoluteIndex(L, -1);
			const std::string name = luaItemStackName(L, stack);
			const double count_value = luaItemStackCount(L, stack);
			if (!name.empty()) {
				lua_getfield(L, result, name.c_str());
				const double existing = lua_toboolean(L, -1) && lua_isnumber(L, -1)
												? lua_tonumber(L, -1)
												: 0.0;
				lua_pop(L, 1);
				setNumberField(L, result, name.c_str(), existing + count_value);
			}
		}
		lua_settop(L, loop_top);
	}
	lua_pushvalue(L, result);
	return absoluteIndex(L, -1);
}

bool authorized(lua_State *L, int api, int village, int actor)
{
	if (truthyField(L, village, "alarm"))
		return false;
	if (lua_type(L, actor) != LUA_TSTRING || stringValue(L, actor).empty())
		return false;
	int population = 0;
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1))
		return false;
	const int residents = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, residents) != 0) {
		const int value_top = lua_gettop(L);
		const int resident = absoluteIndex(L, value_top);
		const bool has_bed = lua_istable(L, resident) && truthyField(L, resident, "bed");
		lua_settop(L, value_top - 1);
		if (!has_bed)
			return false;
		++population;
	}
	lua_getfield(L, village, "population_cap");
	double cap =
			(lua_toboolean(L, -1) && lua_isnumber(L, -1)) ? lua_tonumber(L, -1) : 4.0;
	lua_pop(L, 1);
	if (static_cast<double>(population) >= cap)
		return false;
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	lua_getfield(L, api, "_meal_values");
	const int meals = absoluteIndex(L, -1);
	lua_pushnumber(L, 3);
	const int per_resident = absoluteIndex(L, -1);
	callApiResults(
			L, api, "get_food_reserve", {village_id, actor, meals, per_resident}, 1);
	const int food = absoluteIndex(L, -1);
	if (!lua_toboolean(L, food) || !lua_istable(L, food) ||
			!truthyField(L, food, "reliable"))
		return false;
	lua_getfield(L, village, "food");
	const bool have_food_state = lua_toboolean(L, -1) && lua_istable(L, -1);
	const int food_state = have_food_state ? absoluteIndex(L, -1) : 0;
	double healthy = 0;
	if (have_food_state) {
		lua_getfield(L, food_state, "healthy_checks");
		if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
			healthy = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	if (healthy < 3)
		return false;
	lua_getfield(L, food, "meals");
	const double meals_count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (meals_count < (population + 1) * 3)
		return false;
	double now = 0;
	bool have_now = false;
	if (hasCoreFunction(L, "get_gametime")) {
		callCoreResults(L, "get_gametime", {}, 1);
		if (lua_toboolean(L, -1) && lua_isnumber(L, -1)) {
			now = lua_tonumber(L, -1);
			have_now = true;
		}
		lua_pop(L, 1);
	}
	if (!have_now) {
		lua_getglobal(L, "os");
		const int os_lib = absoluteIndex(L, -1);
		lua_getfield(L, os_lib, "time");
		lua_call(L, 0, 1);
		now = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "food_checked_at");
	const double checked =
			lua_toboolean(L, -1) && lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (checked + 120 < now)
		return false;
	lua_getfield(L, village, "beds");
	if (lua_istable(L, -1)) {
		const int beds = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, beds) != 0) {
			const int value_top = lua_gettop(L);
			const int bed = absoluteIndex(L, value_top);
			const int bed_id = absoluteIndex(L, value_top - 1);
			bool free_bed = lua_istable(L, bed) && truthyField(L, bed, "usable") &&
							!truthyField(L, bed, "resident");
			if (free_bed)
				free_bed = !apiCallTruthy(
						L, api, "guest_bed_is_reserved", {village, bed_id});
			if (free_bed)
				free_bed = apiCallTruthy(L, api, "inspect_bed", {village, bed, actor});
			lua_settop(L, value_top - 1);
			if (free_bed)
				return false;
		}
	}
	return !activeProject(L, village);
}

bool pushExistingRoom(lua_State *L, int village, int plan, int *out_id)
{
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	if (!lua_istable(L, projects))
		return false;
	lua_getfield(L, plan, "template");
	const int plan_tpl = absoluteIndex(L, -1);
	lua_getfield(L, plan, "origin");
	const int plan_origin = absoluteIndex(L, -1);
	lua_getfield(L, plan, "rotation");
	const double plan_rotation =
			lua_toboolean(L, -1) && lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_pushnil(L);
	while (lua_next(L, projects) != 0) {
		const int value_top = lua_gettop(L);
		const int project = absoluteIndex(L, value_top);
		const int id_key = absoluteIndex(L, value_top - 1);
		bool matched = lua_istable(L, project);
		if (matched) {
			lua_getfield(L, project, "template");
			lua_getfield(L, project, "base_template");
			const bool tpl_match =
					luaValuesEqual(L, -1, plan_tpl) || luaValuesEqual(L, -2, plan_tpl);
			lua_pop(L, 2);
			matched = tpl_match;
		}
		if (matched) {
			lua_getfield(L, project, "origin");
			const int origin = absoluteIndex(L, -1);
			matched = samePos(L, origin, plan_origin);
			lua_pop(L, 1);
		}
		if (matched) {
			lua_getfield(L, project, "rotation");
			const double rotation = lua_toboolean(L, -1) && lua_isnumber(L, -1)
											? lua_tonumber(L, -1)
											: 0.0;
			lua_pop(L, 1);
			matched = rotation == plan_rotation;
		}
		if (matched) {
			lua_pushvalue(L, id_key);
			std::string id = valueText(L, -1);
			lua_pop(L, 1);
			lua_pushlstring(L, id.data(), id.size());
			*out_id = absoluteIndex(L, -1);
			lua_pushvalue(L, project);
			return true;
		}
		lua_settop(L, value_top - 1);
	}
	return false;
}

int finishStart(lua_State *L, int api, int village_id, int plan)
{
	const int village = roomView(L, api, village_id);
	if (!lua_toboolean(L, village) || !lua_istable(L, village)) {
		lua_pushnil(L);
		lua_pushliteral(L, "source house disappeared");
		return 2;
	}
	lua_getfield(L, plan, "house");
	const int house_id = absoluteIndex(L, -1);
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	int house = 0;
	if (lua_istable(L, projects)) {
		lua_pushvalue(L, house_id);
		lua_gettable(L, projects);
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			house = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	if (!house) {
		lua_pushnil(L);
		lua_pushliteral(L, "source house disappeared");
		return 2;
	}
	lua_getfield(L, house, "openings");
	if (!lua_toboolean(L, -1) || !lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int openings = absoluteIndex(L, -1);
	lua_pushvalue(L, openings);
	lua_setfield(L, house, "openings");
	lua_getfield(L, plan, "cuts");
	const int cuts = absoluteIndex(L, -1);
	if (lua_istable(L, cuts)) {
		for (std::size_t index = 1, count = lua_objlen(L, cuts); index <= count;
				++index) {
			lua_rawgeti(L, cuts, static_cast<lua_Integer>(index));
			const int cut = absoluteIndex(L, -1);
			lua_getfield(L, cut, "pos");
			const int pos = absoluteIndex(L, -1);
			const std::string key = positionKey(L, pos);
			lua_pushlstring(L, key.data(), key.size());
			lua_pushboolean(L, 1);
			lua_settable(L, openings);
			lua_pop(L, 2);
		}
	}
	lua_pushnil(L);
	lua_setfield(L, house, "repair_suspended");
	setBoolField(L, house, "room_extended", true);
	lua_pushnil(L);
	lua_setfield(L, village, "room_extension");
	lua_createtable(L, 0, 0);
	const int areas = absoluteIndex(L, -1);
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int old_areas = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, old_areas); index <= count;
				++index) {
			lua_rawgeti(L, old_areas, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			lua_getfield(L, plan, "area");
			const int plan_area = absoluteIndex(L, -1);
			const bool match = lua_istable(L, area) &&
							   fieldEqualsField(L, area, "id", plan_area, "id");
			lua_pop(L, 1);
			if (!match)
				rawArrayAppend(L, areas, area);
			lua_pop(L, 1);
		}
	}
	lua_pushvalue(L, areas);
	lua_setfield(L, village, "resource_areas");
	if (!hasCoreFunction(L, "native_village_store_set_village_fields")) {
		lua_pushnil(L);
		lua_pushliteral(L, "could not save completed room extension");
		return 2;
	}
	lua_createtable(L, 0, 2);
	const int update = absoluteIndex(L, -1);
	lua_getfield(L, village, "projects");
	lua_setfield(L, update, "projects");
	lua_pushvalue(L, areas);
	lua_setfield(L, update, "resource_areas");
	callCoreResults(
			L, "native_village_store_set_village_fields", {village_id, update}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_pushnil(L);
		lua_pushliteral(L, "could not save completed room extension");
		return 2;
	}
	lua_createtable(L, 1, 0);
	lua_pushliteral(L, "room_extension");
	lua_rawseti(L, -2, 1);
	callCoreResults(L, "native_village_store_clear_fields", {village_id, -1}, 0);
	int room_id = 0;
	if (!pushExistingRoom(L, village, plan, &room_id)) {
		lua_pushnil(L);
		room_id = absoluteIndex(L, -1);
	}
	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			const int job = absoluteIndex(L, -1);
			const bool match =
					lua_istable(L, job) && fieldEqualsValue(L, job, "project", room_id);
			if (match) {
				lua_getfield(L, job, "id");
				const int job_id = absoluteIndex(L, -1);
				lua_getfield(L, plan, "origin");
				const int origin = absoluteIndex(L, -1);
				lua_pushvalue(L, job_id);
				lua_pushvalue(L, origin);
				return 2;
			}
			lua_pop(L, 1);
		}
	}
	lua_getfield(L, plan, "origin");
	const int origin = absoluteIndex(L, -1);
	lua_pushvalue(L, room_id);
	lua_pushvalue(L, origin);
	return 2;
}

int startConstruction(lua_State *L, int api, int village_id, int plan)
{
	const int village = roomView(L, api, village_id);
	if (!lua_toboolean(L, village) || !lua_istable(L, village) ||
			truthyField(L, village, "alarm")) {
		lua_pushnil(L);
		lua_pushliteral(L, "extension unavailable");
		return 2;
	}
	lua_getfield(L, plan, "house");
	const int house_id = absoluteIndex(L, -1);
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	int house = 0;
	if (lua_istable(L, projects)) {
		lua_pushvalue(L, house_id);
		lua_gettable(L, projects);
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			house = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, plan, "actor");
	const int actor = absoluteIndex(L, -1);
	if (!house) {
		lua_pushnil(L);
		lua_pushliteral(L, "extension unavailable");
		return 2;
	}
	if (!occupiedSourceBed(L, api, village, house, actor)) {
		lua_pushnil(L);
		lua_pushliteral(L, "occupied house bed must remain usable");
		return 2;
	}
	int room_id = 0;
	bool have_room = pushExistingRoom(L, village, plan, &room_id);
	if (!have_room) {
		if (activeProject(L, village)) {
			lua_pushnil(L);
			lua_pushliteral(L, "another building project is active");
			return 2;
		}
		lua_getfield(L, plan, "template");
		const int tpl = absoluteIndex(L, -1);
		lua_getfield(L, plan, "origin");
		const int origin = absoluteIndex(L, -1);
		lua_getfield(L, plan, "rotation");
		const int rotation = absoluteIndex(L, -1);
		callApiResults(
				L, api, "check_build_site", {village, tpl, origin, actor, rotation}, 2);
		const int reason = absoluteIndex(L, -1);
		const int clear = absoluteIndex(L, -2);
		if (!lua_toboolean(L, clear)) {
			lua_pushnil(L);
			if (lua_toboolean(L, reason))
				lua_pushvalue(L, reason);
			else
				lua_pushnil(L);
			return 2;
		}
		callApiResults(L, api, "add_build_project",
				{village_id, tpl, origin, actor, rotation}, 1);
		const int job = absoluteIndex(L, -1);
		const int village2 = roomView(L, api, village_id);
		(void)village2;
		if (!pushExistingRoom(L, village2, plan, &room_id)) {
			lua_getfield(L, plan, "origin");
			const int plan_origin = absoluteIndex(L, -1);
			lua_pushvalue(L, job);
			lua_pushvalue(L, plan_origin);
			return 2;
		}
	}
	return finishStart(L, api, village_id, plan);
}

int advanceRoom(lua_State *L, int api, int village_id, int plan)
{
	const int village = roomView(L, api, village_id);
	if (!lua_toboolean(L, village) || !lua_istable(L, village) ||
			!truthyField(L, village, "room_extension") ||
			truthyField(L, village, "alarm")) {
		lua_pushnil(L);
		lua_pushliteral(L, "room extension is unavailable");
		return 2;
	}
	lua_getfield(L, plan, "house");
	const int house_id = absoluteIndex(L, -1);
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	int house = 0;
	if (lua_istable(L, projects)) {
		lua_pushvalue(L, house_id);
		lua_gettable(L, projects);
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			house = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, plan, "actor");
	const int actor = absoluteIndex(L, -1);
	if (!house || !occupiedSourceBed(L, api, village, house, actor)) {
		lua_pushnil(L);
		lua_pushliteral(L, "source house or occupied bed changed");
		return 2;
	}
	// Pending job check.
	{
		lua_getfield(L, plan, "id");
		const int plan_id = absoluteIndex(L, -1);
		lua_getfield(L, village, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
					++index) {
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				const int job = absoluteIndex(L, -1);
				if (lua_istable(L, job) &&
						fieldEqualsValue(L, job, "room_extension_id", plan_id)) {
					lua_getfield(L, job, "id");
					const int job_id = absoluteIndex(L, -1);
					lua_getfield(L, plan, "origin");
					const int origin = absoluteIndex(L, -1);
					lua_pushvalue(L, job_id);
					lua_pushvalue(L, origin);
					return 2;
				}
				lua_pop(L, 1);
			}
		}
	}
	lua_getfield(L, plan, "cuts");
	const int cuts = absoluteIndex(L, -1);
	lua_getfield(L, plan, "cut_index");
	const double cut_index = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1.0;
	lua_pop(L, 1);
	int cut = 0;
	if (lua_istable(L, cuts)) {
		lua_rawgeti(L, cuts, static_cast<lua_Integer>(cut_index));
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			cut = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	if (!cut)
		return startConstruction(L, api, village_id, plan);
	lua_getfield(L, cut, "pos");
	const int cut_pos = absoluteIndex(L, -1);
	bool node_ok = apiCallTruthy(L, api, "is_safe_node_position", {cut_pos});
	int node = 0;
	if (node_ok) {
		callCoreResults(L, "get_node_or_nil", {cut_pos}, 1);
		node = absoluteIndex(L, -1);
		node_ok = lua_toboolean(L, node) != 0 && lua_istable(L, node);
	}
	if (node_ok && stringFieldEquals(L, node, "name", "air")) {
		const std::string key = positionKey(L, cut_pos);
		lua_getfield(L, plan, "completed_cuts");
		const bool have_completed = lua_toboolean(L, -1) && lua_istable(L, -1);
		bool recorded = false;
		if (have_completed) {
			lua_pushlstring(L, key.data(), key.size());
			lua_gettable(L, -2);
			recorded = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (!recorded) {
			lua_pushnil(L);
			lua_pushliteral(L, "doorway changed without a harvest record");
			return 2;
		}
		setNumberField(L, plan, "cut_index", std::floor(cut_index) + 1.0);
		lua_createtable(L, 0, 1);
		const int update = absoluteIndex(L, -1);
		lua_pushvalue(L, plan);
		lua_setfield(L, update, "room_extension");
		callCoreResults(
				L, "native_village_store_set_village_fields", {village_id, update}, 1);
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saved) {
			lua_pushnil(L);
			lua_pushliteral(L, "could not save doorway progress");
			return 2;
		}
		lua_pushliteral(L, "doorway cut complete");
		lua_getfield(L, plan, "origin");
		return 2;
	}
	lua_getfield(L, cut, "expected");
	const int expected = absoluteIndex(L, -1);
	const bool matches = node_ok && fieldEqualsField(L, node, "name", expected, "name") &&
						 numberFieldOr(L, node, "param2", 0.0) ==
								 numberFieldOr(L, expected, "param2", 0.0) &&
						 !isProtected(L, cut_pos, actor);
	if (!matches) {
		lua_pushnil(L);
		lua_pushliteral(L, "doorway changed or is protected");
		return 2;
	}
	lua_getfield(L, plan, "area");
	const int plan_area = absoluteIndex(L, -1);
	lua_getfield(L, plan_area, "id");
	const int area_id = absoluteIndex(L, -1);
	lua_getfield(L, cut, "standing");
	const int standing = absoluteIndex(L, -1);
	lua_getfield(L, node, "name");
	const int node_name = absoluteIndex(L, -1);
	lua_pushboolean(L, 0);
	const int planned = absoluteIndex(L, -1);
	lua_getfield(L, plan, "id");
	const int plan_id = absoluteIndex(L, -1);
	lua_createtable(L, 0, 4);
	const int options = absoluteIndex(L, -1);
	setStringField(L, options, "adapter", "room_extension");
	setStringField(L, options, "role", "builder");
	setNumberField(L, options, "priority", 80);
	lua_pushvalue(L, plan_id);
	lua_setfield(L, options, "plan_id");
	callApiResults(L, api, "queue_gather",
			{village_id, area_id, cut_pos, standing, node_name, planned, node_name,
					options},
			2);
	const int queue_error = absoluteIndex(L, -1);
	const int job_id = absoluteIndex(L, -2);
	if (!lua_toboolean(L, job_id)) {
		lua_pushnil(L);
		if (lua_toboolean(L, queue_error))
			lua_pushvalue(L, queue_error);
		else
			lua_pushliteral(L, "doorway is not currently reachable");
		return 2;
	}
	lua_getfield(L, plan, "origin");
	const int origin = absoluteIndex(L, -1);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, origin);
	return 2;
}

bool parseRoomFamily(const std::string &name, std::string *family)
{
	const std::size_t pos = name.rfind('_');
	if (pos == std::string::npos || pos + 1 >= name.size())
		return false;
	for (std::size_t i = pos + 1; i < name.size(); ++i) {
		if (!std::isdigit(static_cast<unsigned char>(name[i])))
			return false;
	}
	const std::string prefix = name.substr(0, pos);
	if (prefix.size() < 9 || prefix.compare(prefix.size() - 9, 9, "_flexible") != 0)
		return false;
	*family = prefix;
	return true;
}

int roomExtensionMaterialTemplate(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	const int house = 1;
	if (!lua_istable(L, house)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, api, "_room_extension_plank_templates");
	const int templates = absoluteIndex(L, -1);
	if (!lua_istable(L, templates)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, house, "template");
	const int house_tpl = absoluteIndex(L, -1);
	lua_pushvalue(L, house_tpl);
	lua_gettable(L, templates);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, house, "base_template");
		const int base_tpl = absoluteIndex(L, -1);
		if (lua_toboolean(L, base_tpl)) {
			lua_pushvalue(L, base_tpl);
			lua_gettable(L, templates);
			if (lua_toboolean(L, -1))
				return 1;
			lua_pop(L, 1);
		}
		std::string family;
		const std::string tpl_name =
				lua_toboolean(L, house_tpl) ? valueText(L, house_tpl) : std::string();
		if (parseRoomFamily(tpl_name, &family)) {
			lua_pushlstring(L, family.data(), family.size());
			lua_gettable(L, templates);
			return 1;
		}
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int registerRoomExtensionFamily(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int source = 1;
	const int resolved = 2;
	lua_getfield(L, api, "_room_extension_plank_templates");
	const int templates = absoluteIndex(L, -1);
	if (!lua_istable(L, templates)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, api, "_room_extension_plank_templates");
	}
	auto bind = [&](int tpl_value) {
		lua_pushvalue(L, tpl_value);
		lua_pushvalue(L, resolved);
		lua_settable(L, templates);
		if (lua_type(L, tpl_value) == LUA_TSTRING) {
			const std::string name = stringValue(L, tpl_value);
			if (name.size() > 9 && name.compare(name.size() - 9, 9, "_flexible") == 0) {
				const std::string original = name.substr(0, name.size() - 9);
				lua_pushlstring(L, original.data(), original.size());
				lua_pushvalue(L, resolved);
				lua_settable(L, templates);
			}
		}
	};
	bind(source);
	bool have_family = false;
	if (hasApiFunction(L, api, "house_layout_alternatives")) {
		callApiResults(L, api, "house_layout_alternatives", {source}, 1);
		have_family = lua_toboolean(L, -1) != 0 && lua_istable(L, -1);
		if (!have_family)
			lua_pop(L, 1);
	}
	if (have_family) {
		const int family = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, family); index <= count;
				++index) {
			lua_rawgeti(L, family, static_cast<lua_Integer>(index));
			const int member = absoluteIndex(L, -1);
			bind(member);
			lua_pop(L, 1);
		}
	} else {
		bind(source);
	}
	return 0;
}

bool coreHasItem(lua_State *L, const char *table_name, const std::string &name)
{
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, table_name);
	const int table = absoluteIndex(L, -1);
	if (!lua_istable(L, table))
		return false;
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, table);
	const bool present = lua_toboolean(L, -1) != 0;
	lua_pop(L, 3);
	return present;
}

void addExtensionStep(lua_State *L, int steps, double pos_x, double pos_y, double pos_z,
		double support_x, double support_y, double support_z, const std::string &item,
		const std::string &node_name, bool bed)
{
	lua_createtable(L, 0, 6);
	const int step = absoluteIndex(L, -1);
	pushPosition(L, pos_x, pos_y, pos_z);
	lua_setfield(L, step, "pos");
	pushPosition(L, support_x, support_y, support_z);
	lua_setfield(L, step, "support");
	lua_pushlstring(L, item.data(), item.size());
	lua_setfield(L, step, "item");
	lua_createtable(L, 0, 2);
	const int node = absoluteIndex(L, -1);
	lua_pushlstring(L, node_name.data(), node_name.size());
	lua_setfield(L, node, "name");
	setNumberField(L, node, "param2", 0);
	lua_setfield(L, step, "node");
	if (bed) {
		setBoolField(L, step, "bed", true);
		setStringField(L, step, "bed_id", "extension");
	}
	lua_rawseti(L, steps, static_cast<int>(lua_objlen(L, steps)) + 1);
}

int registerExtension(
		lua_State *L, int api, int source_template, int extension_template, int wood)
{
	const std::string wood_name = valueText(L, wood);
	if (!coreHasItem(L, "registered_nodes", wood_name) ||
			!coreHasItem(L, "registered_items", wood_name) ||
			!coreHasItem(L, "registered_nodes", "default:cobble") ||
			!coreHasItem(L, "registered_items", "default:cobble") ||
			!coreHasItem(L, "registered_items", "beds:bed_bottom"))
		return 0;
	lua_createtable(L, 0, 0);
	const int steps = absoluteIndex(L, -1);
	for (int x = 4; x <= 7; ++x) {
		for (int z = 0; z <= 3; ++z) {
			addExtensionStep(L, steps, x, 0, z, x, -1, z, wood_name, wood_name, false);
		}
	}
	for (int y = 1; y <= 2; ++y) {
		for (int x = 4; x <= 7; ++x) {
			for (int z = 0; z <= 3; ++z) {
				if (x == 7 || z == 0 || z == 3) {
					addExtensionStep(L, steps, x, y, z, x, y - 1, z, "default:cobble",
							"default:cobble", false);
				}
			}
		}
	}
	addExtensionStep(
			L, steps, 5, 1, 1, 5, 0, 1, "beds:bed_bottom", "beds:bed_bottom", true);
	for (int x = 4; x <= 7; ++x) {
		for (int z = 0; z <= 3; ++z) {
			int sx = 4, sy = 2, sz = 0;
			if (x > 4) {
				sx = x - 1;
				sy = 3;
				sz = z;
			} else if (z > 0) {
				sx = 4;
				sy = 3;
				sz = z - 1;
			}
			addExtensionStep(L, steps, x, 3, z, sx, sy, sz, "default:cobble",
					"default:cobble", false);
		}
	}
	lua_createtable(L, 0, 3);
	const int def = absoluteIndex(L, -1);
	setNumberField(L, def, "version", 1);
	setStringField(L, def, "title", "Attached one-bed room");
	lua_pushvalue(L, steps);
	lua_setfield(L, def, "steps");
	callApiResults(L, api, "register_build_template", {extension_template, def}, 1);
	const bool registered = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (registered) {
		int resolved = extension_template;
		if (hasApiFunction(L, api, "register_flexible_build_template")) {
			lua_createtable(L, 0, 2);
			const int roles = absoluteIndex(L, -1);
			lua_createtable(L, 0, 2);
			const int plank_role = absoluteIndex(L, -1);
			setStringField(L, plank_role, "name", "planks");
			lua_createtable(L, 1, 0);
			lua_pushliteral(L, "wood");
			lua_rawseti(L, -2, 1);
			lua_setfield(L, plank_role, "groups");
			lua_pushvalue(L, wood);
			lua_pushvalue(L, plank_role);
			lua_settable(L, roles);
			lua_createtable(L, 0, 2);
			const int cobble_role = absoluteIndex(L, -1);
			setStringField(L, cobble_role, "name", "masonry");
			lua_createtable(L, 1, 0);
			lua_pushliteral(L, "stone");
			lua_rawseti(L, -2, 1);
			lua_setfield(L, cobble_role, "groups");
			lua_pushliteral(L, "default:cobble");
			lua_pushvalue(L, cobble_role);
			lua_settable(L, roles);
			callApiResults(L, api, "register_flexible_build_template",
					{extension_template, roles}, 1);
			if (lua_toboolean(L, -1))
				resolved = absoluteIndex(L, -1);
			else
				lua_pop(L, 1);
		}
		callApiResults(
				L, api, "register_room_extension_family", {source_template, resolved}, 0);
	}
	return 0;
}

int onModsLoadedRoomExtension(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	lua_getfield(L, api, "_house_plank_templates");
	const int templates = absoluteIndex(L, -1);
	if (!lua_istable(L, templates))
		return 0;
	lua_pushliteral(L, "default:wood");
	lua_gettable(L, templates);
	const int default_template = absoluteIndex(L, -1);
	if (lua_toboolean(L, default_template)) {
		lua_pushliteral(L, "starter_room_extension");
		const int ext_name = absoluteIndex(L, -1);
		lua_pushliteral(L, "default:wood");
		const int wood = absoluteIndex(L, -1);
		registerExtension(L, api, default_template, ext_name, wood);
	}
	lua_pushnil(L);
	while (lua_next(L, templates) != 0) {
		const int value_top = lua_gettop(L);
		const int wood = absoluteIndex(L, value_top - 1);
		const int source = absoluteIndex(L, value_top);
		const std::string wood_name = valueText(L, wood);
		if (wood_name != "default:wood" &&
				coreHasItem(L, "registered_nodes", wood_name)) {
			std::string source_name = valueText(L, source);
			const std::string prefix = "starter_house";
			if (source_name.compare(0, prefix.size(), prefix) == 0)
				source_name = source_name.substr(prefix.size());
			const std::string ext_name = "starter_room_extension" + source_name;
			lua_pushlstring(L, ext_name.data(), ext_name.size());
			const int ext = absoluteIndex(L, -1);
			registerExtension(L, api, source, ext, wood);
		}
		lua_settop(L, value_top - 1);
	}
	return 0;
}

int beginRoomExtension(lua_State *L, int api, int village_id, int village)
{
	lua_getfield(L, village, "setup_actor");
	const int actor = absoluteIndex(L, -1);
	if (!authorized(L, api, village, actor)) {
		lua_pushnil(L);
		lua_pushliteral(L, "room extension is not authorized");
		return 2;
	}
	lua_createtable(L, 0, 0);
	const int ids = absoluteIndex(L, -1);
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	if (lua_istable(L, projects)) {
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			std::string id = valueText(L, value_top - 1);
			lua_pushlstring(L, id.data(), id.size());
			rawArrayAppend(L, ids, -1);
			lua_pop(L, 1);
			lua_settop(L, value_top - 1);
		}
	}
	// table.sort(ids)
	lua_getglobal(L, "table");
	const int table_lib = absoluteIndex(L, -1);
	lua_getfield(L, table_lib, "sort");
	lua_pushvalue(L, ids);
	lua_call(L, 1, 0);
	if (lua_istable(L, ids)) {
		for (std::size_t index = 1, count = lua_objlen(L, ids); index <= count; ++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, ids, static_cast<lua_Integer>(index));
			const int id = absoluteIndex(L, -1);
			int house = 0;
			if (lua_istable(L, projects)) {
				lua_pushvalue(L, id);
				lua_gettable(L, projects);
				if (lua_toboolean(L, -1) && lua_istable(L, -1))
					house = absoluteIndex(L, -1);
				else
					lua_pop(L, 1);
			}
			bool eligible = house && truthyField(L, house, "complete") &&
							!truthyField(L, house, "room_extended");
			int tpl = 0;
			if (eligible) {
				callApiResults(L, api, "room_extension_material_template", {house}, 1);
				if (lua_toboolean(L, -1))
					tpl = absoluteIndex(L, -1);
				else
					lua_pop(L, 1);
				eligible = tpl != 0;
			}
			if (eligible)
				eligible = occupiedSourceBed(L, api, village, house, actor) &&
						   sourceMatches(L, api, house);
			if (!eligible) {
				lua_settop(L, loop_top);
				continue;
			}
			const int stock = pushStockAvailable(L, api, village, actor);
			const bool have_stock = lua_toboolean(L, stock) && lua_istable(L, stock);
			callApiResults(L, api, "get_template_materials", {tpl}, 1);
			const int bill = absoluteIndex(L, -1);
			bool supplied = have_stock;
			if (hasApiFunction(L, api, "resolve_build_template_materials")) {
				if (have_stock) {
					callApiResults(
							L, api, "resolve_build_template_materials", {tpl, stock}, 1);
					supplied = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
				} else {
					supplied = false;
				}
			} else if (have_stock && lua_istable(L, bill)) {
				lua_pushnil(L);
				while (lua_next(L, bill) != 0) {
					const int value_top = lua_gettop(L);
					const int item = absoluteIndex(L, value_top - 1);
					const double count =
							lua_isnumber(L, value_top) ? lua_tonumber(L, value_top) : 0.0;
					lua_pushvalue(L, item);
					lua_gettable(L, stock);
					const double have = lua_toboolean(L, -1) && lua_isnumber(L, -1)
												? lua_tonumber(L, -1)
												: 0.0;
					lua_pop(L, 1);
					lua_settop(L, value_top - 1);
					if (have < count)
						supplied = false;
				}
			}
			if (supplied) {
				lua_getfield(L, house, "rotation");
				const double rotation = lua_toboolean(L, -1) && lua_isnumber(L, -1)
												? lua_tonumber(L, -1)
												: 0.0;
				lua_pop(L, 1);
				lua_getfield(L, house, "template");
				const int house_tpl = absoluteIndex(L, -1);
				lua_getfield(L, house, "template_definition");
				const int tdef = absoluteIndex(L, -1);
				lua_pushnumber(L, rotation);
				const int rot = absoluteIndex(L, -1);
				callApiResults(L, api, "get_template_cells", {house_tpl, rot, tdef}, 1);
				const int house_cells = absoluteIndex(L, -1);
				lua_getfield(L, house, "origin");
				const int origin = absoluteIndex(L, -1);
				callApiResults(L, api, "check_build_site",
						{village, tpl, origin, actor, rot}, 1);
				const bool clear = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (clear) {
					int cuts = 0;
					bool cuts_ok = true;
					lua_createtable(L, 0, 0);
					cuts = absoluteIndex(L, -1);
					for (int y = 1; y <= 2 && cuts_ok; ++y) {
						const int cut_top = lua_gettop(L);
						pushWorldPosition(L, origin, 3, y, 1, static_cast<int>(rotation));
						const int pos = absoluteIndex(L, -1);
						int cell = 0;
						if (lua_istable(L, house_cells)) {
							const std::string cell_key = "3:" + std::to_string(y) + ":1";
							lua_pushlstring(L, cell_key.data(), cell_key.size());
							lua_gettable(L, house_cells);
							if (lua_toboolean(L, -1) && lua_istable(L, -1))
								cell = absoluteIndex(L, -1);
							else
								lua_pop(L, 1);
						}
						bool node_ok =
								apiCallTruthy(L, api, "is_safe_node_position", {pos});
						int node = 0;
						if (node_ok) {
							callCoreResults(L, "get_node_or_nil", {pos}, 1);
							node = absoluteIndex(L, -1);
							node_ok = lua_toboolean(L, node) != 0 && lua_istable(L, node);
						}
						int standing = 0;
						if (node_ok) {
							callApiResults(L, api, "find_standing", {pos, actor}, 1);
							if (lua_toboolean(L, -1))
								standing = absoluteIndex(L, -1);
							else
								lua_pop(L, 1);
						}
						bool ok = cell && node_ok && standing;
						if (ok) {
							lua_getfield(L, cell, "node");
							const int cell_node = absoluteIndex(L, -1);
							ok = lua_istable(L, cell_node) &&
								 fieldEqualsField(L, node, "name", cell_node, "name") &&
								 numberFieldOr(L, node, "param2", 0.0) ==
										 numberFieldOr(L, cell_node, "param2", 0.0);
							lua_pop(L, 1);
						}
						if (ok)
							ok = !isProtected(L, pos, actor) && !isProtectedEmpty(L, pos);
						if (ok) {
							lua_createtable(L, 0, 3);
							const int cut = absoluteIndex(L, -1);
							lua_pushvalue(L, pos);
							lua_setfield(L, cut, "pos");
							lua_pushvalue(L, standing);
							lua_setfield(L, cut, "standing");
							lua_createtable(L, 0, 2);
							const int expected = absoluteIndex(L, -1);
							lua_getfield(L, node, "name");
							lua_setfield(L, expected, "name");
							setNumberField(L, expected, "param2",
									numberFieldOr(L, node, "param2", 0.0));
							lua_setfield(L, cut, "expected");
							rawArrayAppend(L, cuts, cut);
						} else {
							cuts_ok = false;
						}
						lua_settop(L, cut_top);
					}
					lua_getfield(L, village, "resource_areas");
					const double area_count =
							lua_istable(L, -1) ? static_cast<double>(lua_objlen(L, -1))
											   : 0.0;
					lua_getfield(L, api, "MAX_RESOURCE_AREAS");
					double limit = (lua_toboolean(L, -1) && lua_isnumber(L, -1))
										   ? lua_tonumber(L, -1)
										   : 32.0;
					lua_pop(L, 2);
					if (cuts_ok && area_count < limit) {
						lua_getfield(L, village, "next_job");
						const std::string sequence =
								lua_toboolean(L, -1) ? valueText(L, -1) : "1";
						lua_getfield(L, village, "id");
						const int village_id_field = absoluteIndex(L, -1);
						lua_rawgeti(L, cuts, 1);
						const int first_cut = absoluteIndex(L, -1);
						lua_getfield(L, first_cut, "pos");
						const int first_pos = absoluteIndex(L, -1);
						double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0,
							   max_z = 0;
						readPosition(L, first_pos, &min_x, &min_y, &min_z);
						max_x = min_x;
						max_y = min_y;
						max_z = min_z;
						for (std::size_t ci = 1, cc = lua_objlen(L, cuts); ci <= cc;
								++ci) {
							lua_rawgeti(L, cuts, static_cast<lua_Integer>(ci));
							const int cut = absoluteIndex(L, -1);
							for (const char *point_name : {"pos", "standing"}) {
								lua_getfield(L, cut, point_name);
								const int point = absoluteIndex(L, -1);
								double px = 0, py = 0, pz = 0;
								if (readPosition(L, point, &px, &py, &pz)) {
									min_x = std::min(min_x, px);
									min_y = std::min(min_y, py);
									min_z = std::min(min_z, pz);
									max_x = std::max(max_x, px);
									max_y = std::max(max_y, py);
									max_z = std::max(max_z, pz);
								}
								lua_pop(L, 1);
							}
							lua_pop(L, 1);
						}
						lua_createtable(L, 0, 9);
						const int plan = absoluteIndex(L, -1);
						const std::string room_id = "room_" + sequence;
						setStringField(L, plan, "id", room_id);
						lua_pushvalue(L, id);
						lua_setfield(L, plan, "house");
						lua_pushvalue(L, tpl);
						lua_setfield(L, plan, "template");
						lua_getfield(L, house, "origin");
						const int house_origin = absoluteIndex(L, -1);
						callApiResults(L, api, "_copy", {house_origin}, 1);
						lua_setfield(L, plan, "origin");
						lua_pushvalue(L, rot);
						lua_setfield(L, plan, "rotation");
						lua_pushvalue(L, actor);
						lua_setfield(L, plan, "actor");
						lua_pushvalue(L, cuts);
						lua_setfield(L, plan, "cuts");
						setNumberField(L, plan, "cut_index", 1);
						lua_createtable(L, 0, 0);
						lua_setfield(L, plan, "completed_cuts");
						lua_createtable(L, 0, 5);
						const int plan_area = absoluteIndex(L, -1);
						const std::string area_id = "room_door_" + sequence;
						setStringField(L, plan_area, "id", area_id);
						setStringField(L, plan_area, "kind", "grade");
						lua_pushvalue(L, actor);
						lua_setfield(L, plan_area, "actor");
						pushPosition(L, min_x, min_y, min_z);
						lua_setfield(L, plan_area, "min");
						pushPosition(L, max_x, max_y, max_z);
						lua_setfield(L, plan_area, "max");
						lua_setfield(L, plan, "area");
						lua_pushvalue(L, plan);
						lua_setfield(L, village, "room_extension");
						setBoolField(L, house, "repair_suspended", true);
						int areas = 0;
						lua_getfield(L, village, "resource_areas");
						if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
							callApiResults(L, api, "_copy", {-1}, 1);
							areas = absoluteIndex(L, -1);
							lua_getfield(L, plan, "area");
							rawArrayAppend(L, areas, -1);
						} else {
							lua_pop(L, 1);
							lua_createtable(L, 0, 1);
							areas = absoluteIndex(L, -1);
							lua_getfield(L, plan, "area");
							rawArrayAppend(L, areas, -1);
						}
						lua_getfield(L, village, "projects");
						const int projects_now = absoluteIndex(L, -1);
						if (!hasCoreFunction(
									L, "native_village_store_set_village_fields")) {
							lua_pushnil(L);
							lua_pushliteral(
									L, "could not save the shared-wall doorway plan");
							return 2;
						}
						lua_createtable(L, 0, 3);
						const int update = absoluteIndex(L, -1);
						lua_pushvalue(L, projects_now);
						lua_setfield(L, update, "projects");
						lua_pushvalue(L, areas);
						lua_setfield(L, update, "resource_areas");
						lua_pushvalue(L, plan);
						lua_setfield(L, update, "room_extension");
						callCoreResults(L, "native_village_store_set_village_fields",
								{village_id_field, update}, 1);
						const bool saved = lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
						if (!saved) {
							lua_pushnil(L);
							lua_pushliteral(
									L, "could not save the shared-wall doorway plan");
							return 2;
						}
						return advanceRoom(L, api, village_id_field, plan);
					}
				}
			}
			lua_settop(L, loop_top);
		}
	}
	lua_pushnil(L);
	lua_pushliteral(L, "no eligible occupied house socket");
	return 2;
}

int planRoomExtension(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_settop(L, 1);
	const int village_id = 1;
	const int village = roomView(L, api, village_id);
	if (!lua_toboolean(L, village) || !lua_istable(L, village)) {
		lua_pushnil(L);
		lua_pushliteral(L, "unknown village");
		return 2;
	}
	lua_getfield(L, village, "room_extension");
	const int plan = absoluteIndex(L, -1);
	if (lua_toboolean(L, plan) && lua_istable(L, plan))
		return advanceRoom(L, api, village_id, plan);
	return beginRoomExtension(L, api, village_id, village);
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_room_extension_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	lua_createtable(L, 0, 0);
	lua_setfield(L, api, "_room_extension_plank_templates");
	setClosureField(
			L, api, "register_room_extension_family", registerRoomExtensionFamily);
	setClosureField(
			L, api, "room_extension_material_template", roomExtensionMaterialTemplate);
	setClosureField(L, api, "plan_room_extension", planRoomExtension);
	if (hasCoreFunction(L, "register_on_mods_loaded")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_on_mods_loaded");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, api);
			lua_pushcclosure(L, onModsLoadedRoomExtension, 1);
			lua_call(L, 1, 0);
		} else {
			lua_pop(L, 1);
		}
	}
	return 0;
}
