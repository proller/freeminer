// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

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

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

std::string stringArgument(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TSTRING)
		return std::string();
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	return text ? std::string(text, length) : std::string();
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

std::string key3(double x, double y, double z)
{
	return numberText(x) + ":" + numberText(y) + ":" + numberText(z);
}

int pushOrZero(lua_State *L, int value)
{
	if (lua_toboolean(L, value))
		lua_pushvalue(L, value);
	else
		lua_pushnumber(L, 0);
	return absoluteIndex(L, -1);
}

int pushFieldOrZero(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
	}
	return absoluteIndex(L, -1);
}

bool pushVillageView(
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
			return true;
		lua_pop(L, 1);
	}
	callApiResults(L, api, "_load", {id}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	return true;
}

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool isProtected(lua_State *L, int position, int actor)
{
	callCoreResults(L, "is_protected", {position, actor}, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool isProtectedEmpty(lua_State *L, int position)
{
	lua_pushliteral(L, "");
	const int empty = absoluteIndex(L, -1);
	const bool value = isProtected(L, position, empty);
	lua_pop(L, 1);
	return value;
}

bool sameArea(lua_State *L, int deps, int first, int second)
{
	callApiResults(L, deps, "same_area", {first, second}, 1);
	const bool equal = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return equal;
}

void requestRoadStock(lua_State *L, int deps, int village, int item, double needed)
{
	lua_pushnumber(L, needed);
	const int needed_index = absoluteIndex(L, -1);
	callApiResults(L, deps, "request_road_stock", {village, item, needed_index}, 0);
}

int findHouseRoadLink(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int deps = lua_upvalueindex(2);
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	const int village = 1;
	const int house_origin = 2;
	const int actor = 3;
	const int rotation = 4;
	callApiResults(L, api, "_position", {house_origin}, 1);
	const bool position_valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!position_valid) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid house link");
		return 2;
	}
	bool have_entrance = false;
	if (hasApiFunction(L, api, "house_entrance_position")) {
		const int rot = pushOrZero(L, rotation);
		callApiResults(L, api, "house_entrance_position", {house_origin, rot}, 1);
		have_entrance = lua_toboolean(L, -1) != 0;
		if (!have_entrance)
			lua_pop(L, 1);
	}
	if (!have_entrance) {
		double x = 0, y = 0, z = 0;
		readPosition(L, house_origin, &x, &y, &z);
		pushPosition(L, x - 1, y + 1, z + 1);
	}
	const int entrance = absoluteIndex(L, -1);
	if (lua_type(L, 5) == LUA_TSTRING && hasApiFunction(L, api, "get_template_bounds")) {
		const int rot = pushOrZero(L, rotation);
		callApiResults(L, api, "get_template_bounds", {5, rot}, 1);
		if (!lua_istable(L, -1)) {
			lua_pushnil(L);
			lua_pushliteral(L, "house footprint is unavailable");
			return 2;
		}
	} else {
		lua_pushnil(L);
	}
	const int bounds = absoluteIndex(L, -1);
	callApiResults(L, deps, "find_road_link",
			{village, entrance, actor, house_origin, bounds}, 2);
	return 2;
}

int createPendingHousePlot(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int payload = lua_upvalueindex(2);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int record = 1;
	const int created_project_id = 2;
	lua_getfield(L, record, "pending_house_plot");
	const int current = absoluteIndex(L, -1);
	const bool have_current = lua_toboolean(L, current) != 0 && lua_istable(L, current);
	const bool replace_clearance = truthyField(L, payload, "replace_clearance");
	bool still_clearance = false;
	if (replace_clearance && have_current) {
		still_clearance =
				truthyField(L, current, "clearance_ready") &&
				fieldEqualsField(L, current, "template", payload, "house_template") &&
				fieldEqualsField(L, current, "actor", payload, "actor");
		if (still_clearance) {
			lua_getfield(L, current, "origin");
			const int current_origin = absoluteIndex(L, -1);
			lua_getfield(L, payload, "house_origin");
			const int house_origin = absoluteIndex(L, -1);
			lua_pushnumber(L, 0.01);
			const int radius = absoluteIndex(L, -1);
			callApiResults(L, api, "near", {current_origin, house_origin, radius}, 1);
			still_clearance = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		if (still_clearance) {
			const int current_rotation = pushFieldOrZero(L, current, "rotation");
			lua_getfield(L, payload, "house_rotation");
			const int house_rotation = absoluteIndex(L, -1);
			still_clearance = luaValuesEqual(L, current_rotation, house_rotation);
		}
	}
	lua_getfield(L, payload, "project_id");
	const int project_id = absoluteIndex(L, -1);
	const bool project_matches = luaValuesEqual(L, created_project_id, project_id);
	if (!project_matches || (have_current && !still_clearance) ||
			(replace_clearance && !still_clearance)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_createtable(L, 0, 18);
	const int pending = absoluteIndex(L, -1);
	lua_getfield(L, payload, "house_template");
	lua_setfield(L, pending, "template");
	auto copyField = [&](const char *source_name, const char *target_name) {
		lua_getfield(L, payload, source_name);
		const int value = absoluteIndex(L, -1);
		callApiResults(L, api, "_copy", {value}, 1);
		lua_setfield(L, pending, target_name);
	};
	copyField("house_origin", "origin");
	lua_getfield(L, payload, "actor");
	lua_setfield(L, pending, "actor");
	lua_getfield(L, payload, "house_rotation");
	lua_setfield(L, pending, "rotation");
	lua_pushvalue(L, created_project_id);
	lua_setfield(L, pending, "project_id");
	copyField("cells", "cells");
	copyField("entrance", "entrance");
	copyField("source_road", "source_road");
	copyField("area", "area");
	lua_getfield(L, payload, "item");
	lua_setfield(L, pending, "road_item");
	lua_getfield(L, payload, "road_param2");
	lua_setfield(L, pending, "road_param2");
	lua_getfield(L, payload, "road_surfaces");
	lua_setfield(L, pending, "road_surfaces");
	lua_getfield(L, payload, "sector");
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		lua_getfield(L, -1, "id");
		lua_setfield(L, pending, "sector_id");
	}
	lua_pop(L, 1);
	if (replace_clearance && have_current) {
		lua_getfield(L, current, "for_existing_residents");
		if (lua_toboolean(L, -1))
			lua_setfield(L, pending, "for_existing_residents");
		else
			lua_pop(L, 1);
	}
	lua_pushvalue(L, pending);
	lua_setfield(L, record, "pending_house_plot");
	lua_pushboolean(L, 1);
	return 1;
}

int startHouseRoadLink(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int deps = lua_upvalueindex(2);
	if (lua_gettop(L) < 6)
		lua_settop(L, 6);
	const int village_id = 1;
	const int house_template = 2;
	const int house_origin = 3;
	const int actor = 4;
	const int sector_id = 5;
	const int house_rotation = 6;
	const bool have_village = pushVillageView(L, api, village_id,
			{"boundary", "entrance", "id", "meeting", "next_project",
					"pending_house_plot", "projects", "resource_areas",
					"sector_approach_bounds", "sectors", "service_paths", "setup_actor",
					"stockpile", "stock_targets"});
	const int village = absoluteIndex(L, -1);
	if (!have_village) {
		lua_pushnil(L);
		lua_pushliteral(L, "house road link already pending");
		return 2;
	}
	lua_getfield(L, village, "pending_house_plot");
	const int pending = absoluteIndex(L, -1);
	const bool have_pending = lua_toboolean(L, pending) != 0 && lua_istable(L, pending);
	bool replace_clearance = false;
	if (have_pending) {
		replace_clearance = truthyField(L, pending, "clearance_ready") &&
							fieldEqualsValue(L, pending, "template", house_template) &&
							fieldEqualsValue(L, pending, "actor", actor);
		if (replace_clearance) {
			lua_getfield(L, pending, "origin");
			const int pending_origin = absoluteIndex(L, -1);
			lua_pushnumber(L, 0.01);
			const int radius = absoluteIndex(L, -1);
			callApiResults(L, api, "near", {pending_origin, house_origin, radius}, 1);
			replace_clearance = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		if (replace_clearance) {
			const int pending_rotation = pushFieldOrZero(L, pending, "rotation");
			const int requested_rotation = pushOrZero(L, house_rotation);
			replace_clearance = luaValuesEqual(L, pending_rotation, requested_rotation);
		}
	}
	if (have_pending && !replace_clearance) {
		lua_pushnil(L);
		lua_pushliteral(L, "house road link already pending");
		return 2;
	}
	const std::string actor_text = stringArgument(L, actor);
	if (lua_type(L, actor) != LUA_TSTRING || actor_text.empty() ||
			!fieldEqualsValue(L, village, "setup_actor", actor)) {
		lua_pushnil(L);
		lua_pushliteral(L, "only the village setup actor can expand housing");
		return 2;
	}
	const bool sector_requested = lua_toboolean(L, sector_id) != 0;
	if (sector_requested) {
		callApiResults(
				L, api, "sector_for_origin", {village, house_origin, sector_id}, 2);
		const int sector_value = absoluteIndex(L, -1);
		const int matched_sector_id = absoluteIndex(L, -2);
		if (!lua_toboolean(L, sector_value) ||
				!luaValuesEqual(L, matched_sector_id, sector_id)) {
			lua_pushnil(L);
			lua_pushliteral(L, "house origin does not match the authorized sector");
			return 2;
		}
	} else {
		lua_pushnil(L);
	}
	const int sector = absoluteIndex(L, -1);
	callApiResults(L, api, "find_house_road_link",
			{village, house_origin, actor, house_rotation, house_template}, 2);
	const int err = absoluteIndex(L, -1);
	const int link = absoluteIndex(L, -2);
	if (!lua_toboolean(L, link) || !lua_istable(L, link)) {
		lua_pushnil(L);
		lua_pushvalue(L, err);
		return 2;
	}
	if (!truthyField(L, link, "template")) {
		lua_pushnil(L);
		lua_pushliteral(L, "road link template unavailable");
		return 2;
	}
	lua_getfield(L, village, "resource_areas");
	const std::size_t area_count = lua_istable(L, -1) ? lua_objlen(L, -1) : 0;
	lua_pop(L, 1);
	lua_getfield(L, api, "MAX_RESOURCE_AREAS");
	double area_limit = 32;
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		area_limit = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (static_cast<double>(area_count) >= area_limit) {
		lua_pushnil(L);
		lua_pushliteral(L, "resource area limit reached");
		return 2;
	}
	lua_getfield(L, deps, "ROAD_ITEM");
	const int road_item_value = absoluteIndex(L, -1);
	lua_getfield(L, deps, "STAIR_ITEM");
	const int stair_item_value = absoluteIndex(L, -1);
	const std::string road_item_text = luaValueString(L, road_item_value);
	const std::string stair_item_text = luaValueString(L, stair_item_value);
	lua_createtable(L, 0, 3);
	const int stock_table = absoluteIndex(L, -1);
	auto setStockField = [&](int key, double value) {
		if (key)
			lua_pushvalue(L, key);
		else
			lua_pushliteral(L, "default:cobble");
		lua_pushnumber(L, value);
		lua_settable(L, stock_table);
	};
	setStockField(road_item_value, 0);
	setStockField(stair_item_value, 0);
	lua_pushliteral(L, "default:cobble");
	lua_pushnumber(L, 0);
	lua_settable(L, stock_table);
	double road_stock = 0, stair_stock = 0, cobble_stock = 0;
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 1);
	const int stacks = absoluteIndex(L, -1);
	if (lua_toboolean(L, stacks) && lua_istable(L, stacks)) {
		for (std::size_t index = 1, count = lua_objlen(L, stacks); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, stacks, static_cast<lua_Integer>(index));
			const int value = absoluteIndex(L, -1);
			if (pushLuaItemStack(L, value)) {
				const int stack = absoluteIndex(L, -1);
				const std::string name = luaItemStackName(L, stack);
				const double count_value = luaItemStackCount(L, stack);
				double *target = nullptr;
				if (name == road_item_text)
					target = &road_stock;
				else if (name == stair_item_text)
					target = &stair_stock;
				else if (name == "default:cobble")
					target = &cobble_stock;
				if (target) {
					*target += count_value;
					lua_pushlstring(L, name.data(), name.size());
					lua_pushnumber(L, *target);
					lua_settable(L, stock_table);
				}
			}
			lua_settop(L, loop_top);
		}
	}
	(void)cobble_stock;
	lua_getfield(L, link, "cells");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int cells = absoluteIndex(L, -1);
	const std::size_t cell_count = lua_objlen(L, cells);
	lua_getfield(L, link, "template");
	const int template_initial = absoluteIndex(L, -1);
	lua_getfield(L, link, "rotation");
	const int rotation_initial = absoluteIndex(L, -1);
	lua_getfield(L, link, "template_definition");
	const int definition_initial = absoluteIndex(L, -1);
	int template_value = template_initial;
	int item_value = road_item_value;
	int rotation_value = rotation_initial;
	lua_pushnumber(L, 0);
	int param2_value = absoluteIndex(L, -1);
	int template_definition_value = definition_initial;
	lua_getfield(L, link, "stair_template");
	const int stair_template = absoluteIndex(L, -1);
	const bool have_stair_template = lua_toboolean(L, stair_template) != 0;
	bool handled = false;
	if (have_stair_template && stair_stock >= static_cast<double>(cell_count)) {
		handled = true;
		template_value = stair_template;
		item_value = stair_item_value;
		lua_pushnumber(L, 0);
		rotation_value = absoluteIndex(L, -1);
		lua_getfield(L, link, "stair_param2");
		param2_value = absoluteIndex(L, -1);
	} else if (road_stock < static_cast<double>(cell_count) &&
			   hasApiFunction(L, api, "create_flexible_road_template")) {
		handled = true;
		callApiResults(L, api, "create_flexible_road_template", {link, stock_table}, 4);
		const int template_error = absoluteIndex(L, -1);
		const int created_item = absoluteIndex(L, -2);
		const int created_definition = absoluteIndex(L, -3);
		const int created_template = absoluteIndex(L, -4);
		if (lua_toboolean(L, created_template)) {
			template_value = created_template;
			template_definition_value = created_definition;
			item_value = created_item;
			lua_pushnumber(L, 0);
			rotation_value = absoluteIndex(L, -1);
			lua_pushnumber(L, 0);
			param2_value = absoluteIndex(L, -1);
		} else {
			const std::string error_text = lua_toboolean(L, template_error)
												   ? luaValueString(L, template_error)
												   : std::string();
			if (lua_toboolean(L, template_error) &&
					error_text.find("insufficient") == std::string::npos) {
				lua_pushnil(L);
				lua_pushvalue(L, template_error);
				return 2;
			}
			requestRoadStock(L, deps, village,
					have_stair_template ? stair_item_value : road_item_value,
					static_cast<double>(cell_count));
			lua_pushliteral(L, "default:cobble");
			const int cobble = absoluteIndex(L, -1);
			requestRoadStock(L, deps, village, cobble, static_cast<double>(cell_count));
			lua_pushnil(L);
			lua_pushliteral(L, "insufficient gravel or matching stairs for road link");
			return 2;
		}
	} else if (road_stock < static_cast<double>(cell_count)) {
		handled = true;
		requestRoadStock(L, deps, village,
				have_stair_template ? stair_item_value : road_item_value,
				static_cast<double>(cell_count));
		lua_pushliteral(L, "default:cobble");
		const int cobble = absoluteIndex(L, -1);
		requestRoadStock(L, deps, village, cobble, static_cast<double>(cell_count));
		lua_pushnil(L);
		lua_pushliteral(L, "insufficient gravel or matching stairs for road link");
		return 2;
	}
	(void)handled;
	lua_getfield(L, village, "next_project");
	std::string project_id = lua_toboolean(L, -1) ? luaValueString(L, -1) : "1";
	lua_pop(L, 1);
	lua_pushlstring(L, project_id.data(), project_id.size());
	const int project_id_value = absoluteIndex(L, -1);
	const bool have_road_surfaces =
			lua_type(L, template_value) == LUA_TSTRING &&
			stringArgument(L, template_value).compare(0, 14, "road_flexible_") == 0 &&
			lua_toboolean(L, template_definition_value);
	int road_surfaces = 0;
	if (have_road_surfaces) {
		lua_createtable(L, 0, 0);
		road_surfaces = absoluteIndex(L, -1);
		lua_getfield(L, template_definition_value, "steps");
		const int definition_steps = absoluteIndex(L, -1);
		for (std::size_t index = 1; index <= cell_count; ++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, cells, static_cast<lua_Integer>(index));
			const int cell = absoluteIndex(L, -1);
			double cx = 0, cy = 0, cz = 0;
			readPosition(L, cell, &cx, &cy, &cz);
			lua_rawgeti(L, definition_steps, static_cast<lua_Integer>(index));
			const int step = absoluteIndex(L, -1);
			lua_getfield(L, step, "node");
			const int expected = absoluteIndex(L, -1);
			lua_createtable(L, 0, 2);
			const int surface = absoluteIndex(L, -1);
			lua_getfield(L, expected, "name");
			lua_setfield(L, surface, "name");
			setNumberField(
					L, surface, "param2", numberFieldOr(L, expected, "param2", 0.0));
			const std::string surface_key = key3(cx, cy, cz);
			lua_pushlstring(L, surface_key.data(), surface_key.size());
			lua_pushvalue(L, surface);
			lua_settable(L, road_surfaces);
			lua_settop(L, loop_top);
		}
	} else {
		lua_pushnil(L);
		road_surfaces = absoluteIndex(L, -1);
	}
	lua_createtable(L, 0, 15);
	const int payload = absoluteIndex(L, -1);
	setBoolField(L, payload, "replace_clearance", replace_clearance);
	lua_pushvalue(L, house_template);
	lua_setfield(L, payload, "house_template");
	lua_pushvalue(L, actor);
	lua_setfield(L, payload, "actor");
	lua_pushvalue(L, house_origin);
	lua_setfield(L, payload, "house_origin");
	const int rotation_or_zero = pushOrZero(L, house_rotation);
	lua_pushvalue(L, rotation_or_zero);
	lua_setfield(L, payload, "house_rotation");
	lua_pushvalue(L, project_id_value);
	lua_setfield(L, payload, "project_id");
	lua_getfield(L, link, "cells");
	lua_setfield(L, payload, "cells");
	lua_getfield(L, link, "entrance");
	lua_setfield(L, payload, "entrance");
	lua_getfield(L, link, "source_road");
	lua_setfield(L, payload, "source_road");
	lua_getfield(L, link, "area");
	lua_setfield(L, payload, "area");
	lua_pushvalue(L, item_value);
	lua_setfield(L, payload, "item");
	lua_pushvalue(L, param2_value);
	lua_setfield(L, payload, "road_param2");
	if (road_surfaces)
		lua_pushvalue(L, road_surfaces);
	else
		lua_pushnil(L);
	lua_setfield(L, payload, "road_surfaces");
	lua_pushvalue(L, sector);
	lua_setfield(L, payload, "sector");
	lua_pushvalue(L, api);
	lua_pushvalue(L, payload);
	lua_pushcclosure(L, createPendingHousePlot, 2);
	const int callback = absoluteIndex(L, -1);
	lua_getfield(L, link, "origin");
	const int link_origin = absoluteIndex(L, -1);
	lua_pushnil(L);
	const int nil_arg = absoluteIndex(L, -1);
	callApiResults(L, api, "add_build_project",
			{village_id, template_value, link_origin, actor, rotation_value, callback,
					nil_arg, template_definition_value},
			2);
	const int project_error = absoluteIndex(L, -1);
	const int job_id = absoluteIndex(L, -2);
	if (!lua_toboolean(L, job_id)) {
		lua_pushnil(L);
		if (lua_toboolean(L, project_error))
			lua_pushvalue(L, project_error);
		else
			lua_pushliteral(L, "road link project could not start");
		return 2;
	}
	lua_pushvalue(L, job_id);
	return 1;
}

int releasePendingPlot(lua_State *L, int deps, int village, const char *reason)
{
	lua_pushstring(L, reason);
	const int reason_index = absoluteIndex(L, -1);
	lua_getfield(L, deps, "release_pending_house_plot");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		lua_pushstring(L, reason);
		return 2;
	}
	lua_pushvalue(L, village);
	lua_pushvalue(L, reason_index);
	lua_call(L, 2, 2);
	return 2;
}

int advanceHouseRoadLink(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int deps = lua_upvalueindex(2);
	if (lua_gettop(L) < 1)
		lua_settop(L, 1);
	const int village_id = 1;
	auto pushVillage = [&]() -> int {
		pushCoreFields(L, {"id", "jobs", "pending_house_plot", "projects",
								  "resource_areas", "sectors"});
		const int field_list = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_fields", {village_id, field_list}, 1);
		return absoluteIndex(L, -1);
	};
	int village = pushVillage();
	if (!lua_toboolean(L, village) || !lua_istable(L, village)) {
		lua_pushnil(L);
		lua_pushliteral(L, "no pending house road link");
		return 2;
	}
	lua_getfield(L, village, "pending_house_plot");
	const int pending = absoluteIndex(L, -1);
	if (!lua_toboolean(L, pending) || !lua_istable(L, pending)) {
		lua_pushnil(L);
		lua_pushliteral(L, "no pending house road link");
		return 2;
	}
	lua_getfield(L, pending, "project_id");
	const int pending_project_id = absoluteIndex(L, -1);
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	int project = 0;
	if (lua_istable(L, projects)) {
		lua_pushvalue(L, pending_project_id);
		lua_gettable(L, projects);
		if (lua_toboolean(L, -1))
			project = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	if (!project) {
		lua_pushnil(L);
		lua_pushliteral(L, "house access road project is missing");
		return 2;
	}
	if (!truthyField(L, project, "complete")) {
		bool queued = false;
		pushCoreFields(L, {"kind", "project"});
		const int job_fields = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_jobs", {village_id, job_fields}, 1);
		if (lua_istable(L, -1)) {
			const int jobs = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
					++index) {
				const int loop_top = lua_gettop(L);
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				const int job = absoluteIndex(L, -1);
				if (lua_istable(L, job) && stringFieldEquals(L, job, "kind", "build") &&
						fieldEqualsValue(L, job, "project", pending_project_id)) {
					queued = true;
				}
				lua_settop(L, loop_top);
				if (queued)
					break;
			}
		}
		if (!queued) {
			lua_getfield(L, pending, "actor");
			const int pending_actor = absoluteIndex(L, -1);
			callApiResults(L, api, "queue_build",
					{village_id, pending_project_id, pending_actor}, 2);
			const int reason = absoluteIndex(L, -1);
			const int job_id = absoluteIndex(L, -2);
			if (!lua_toboolean(L, job_id)) {
				lua_pushnil(L);
				if (lua_toboolean(L, reason))
					lua_pushvalue(L, reason);
				else
					lua_pushliteral(L, "house access road could not resume");
				return 2;
			}
		}
		lua_pushnil(L);
		lua_pushliteral(L, "house access road is under construction");
		return 2;
	}
	lua_getfield(L, pending, "cells");
	const int pending_cells = absoluteIndex(L, -1);
	lua_getfield(L, pending, "actor");
	const int pending_actor = absoluteIndex(L, -1);
	if (lua_istable(L, pending_cells)) {
		for (std::size_t index = 1, count = lua_objlen(L, pending_cells); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, pending_cells, static_cast<lua_Integer>(index));
			const int cell = absoluteIndex(L, -1);
			bool node_ok = false;
			std::string node_name;
			double node_param2 = 0;
			if (apiCallTruthy(L, api, "is_safe_node_position", {cell})) {
				callCoreResults(L, "get_node_or_nil", {cell}, 1);
				if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
					node_ok = true;
					node_name = stringField(L, -1, "name");
					node_param2 = numberFieldOr(L, -1, "param2", 0.0);
				}
				lua_pop(L, 1);
			}
			bool expected_ok = false;
			std::string expected_name;
			double expected_param2 = 0;
			lua_getfield(L, pending, "road_surfaces");
			if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
				const int surfaces = absoluteIndex(L, -1);
				double cx = 0, cy = 0, cz = 0;
				if (readPosition(L, cell, &cx, &cy, &cz)) {
					const std::string cell_key = key3(cx, cy, cz);
					lua_pushlstring(L, cell_key.data(), cell_key.size());
					lua_gettable(L, surfaces);
					if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
						expected_ok = true;
						expected_name = stringField(L, -1, "name");
						expected_param2 = numberFieldOr(L, -1, "param2", 0.0);
					}
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
			if (!expected_ok) {
				lua_getfield(L, pending, "road_item");
				if (!lua_toboolean(L, -1)) {
					lua_pop(L, 1);
					lua_getfield(L, deps, "ROAD_ITEM");
				}
				expected_name = luaValueString(L, -1);
				lua_pop(L, 1);
				lua_getfield(L, pending, "road_param2");
				expected_param2 = lua_toboolean(L, -1) && lua_isnumber(L, -1)
										  ? lua_tonumber(L, -1)
										  : 0.0;
				lua_pop(L, 1);
			}
			const bool matches = node_ok && node_name == expected_name &&
								 node_param2 == expected_param2;
			if (!matches || isProtected(L, cell, pending_actor) ||
					isProtectedEmpty(L, cell)) {
				return releasePendingPlot(L, deps, village,
						"completed road link changed; plot reservation released");
			}
			lua_settop(L, loop_top);
		}
	}
	{
		lua_getfield(L, pending, "source_road");
		const int source_road = absoluteIndex(L, -1);
		lua_getfield(L, pending, "entrance");
		const int entrance = absoluteIndex(L, -1);
		lua_pushnumber(L, 1);
		const int jump = absoluteIndex(L, -1);
		lua_pushnumber(L, 2);
		const int drop = absoluteIndex(L, -1);
		callCoreResults(
				L, "native_mob_has_ground_path", {source_road, entrance, jump, drop}, 1);
		const bool reachable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!reachable)
			return releasePendingPlot(L, deps, village,
					"completed road link is not reachable; plot reservation released");
	}
	lua_getfield(L, pending, "area");
	const int pending_area = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int areas = absoluteIndex(L, -1);
	bool area_found = false;
	bool area_mismatch = false;
	lua_getfield(L, village, "resource_areas");
	const int village_areas = absoluteIndex(L, -1);
	if (lua_istable(L, village_areas)) {
		for (std::size_t index = 1, count = lua_objlen(L, village_areas); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, village_areas, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			const bool matches = lua_istable(L, area) &&
								 fieldEqualsField(L, area, "id", pending_area, "id");
			if (matches) {
				area_found = true;
				area_mismatch = !sameArea(L, deps, area, pending_area);
				if (area_mismatch) {
					callApiResults(L, api, "_copy", {pending_area}, 1);
					rawArrayAppend(L, areas, -1);
					lua_pop(L, 1);
				} else {
					rawArrayAppend(L, areas, area);
				}
			} else {
				rawArrayAppend(L, areas, area);
			}
			lua_settop(L, loop_top);
		}
	}
	if (!area_found) {
		lua_getfield(L, api, "MAX_RESOURCE_AREAS");
		double limit = 32;
		if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
			limit = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (static_cast<double>(lua_objlen(L, areas)) >= limit) {
			lua_pushnil(L);
			lua_pushliteral(L, "resource area limit reached");
			return 2;
		}
		callApiResults(L, api, "_copy", {pending_area}, 1);
		rawArrayAppend(L, areas, -1);
		lua_pop(L, 1);
	}
	if (!area_found || area_mismatch) {
		callApiResults(L, api, "set_resource_areas", {village_id, areas}, 1);
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saved) {
			lua_pushnil(L);
			lua_pushliteral(L, "completed road could not be registered for maintenance");
			return 2;
		}
	}
	const int village2 = pushVillage();
	if (!lua_toboolean(L, village2) || !lua_istable(L, village2)) {
		lua_pushnil(L);
		lua_pushliteral(L, "pending house road changed before readiness commit");
		return 2;
	}
	lua_getfield(L, village2, "pending_house_plot");
	const int current = absoluteIndex(L, -1);
	lua_getfield(L, village2, "projects");
	const int projects2 = absoluteIndex(L, -1);
	int current_project = 0;
	if (lua_istable(L, projects2)) {
		lua_pushvalue(L, pending_project_id);
		lua_gettable(L, projects2);
		if (lua_toboolean(L, -1))
			current_project = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	int registered_area = 0;
	lua_getfield(L, village2, "resource_areas");
	const int registered_areas = absoluteIndex(L, -1);
	if (lua_istable(L, registered_areas)) {
		for (std::size_t index = 1, count = lua_objlen(L, registered_areas);
				index <= count; ++index) {
			lua_rawgeti(L, registered_areas, static_cast<lua_Integer>(index));
			if (lua_istable(L, -1) && fieldEqualsField(L, -1, "id", pending_area, "id")) {
				registered_area = absoluteIndex(L, -1);
				break;
			}
			lua_pop(L, 1);
		}
	}
	const bool current_ok =
			lua_toboolean(L, current) != 0 && lua_istable(L, current) &&
			fieldEqualsValue(L, current, "project_id", pending_project_id);
	const bool project_ok =
			current_project != 0 && truthyField(L, current_project, "complete");
	const bool area_ok =
			registered_area != 0 && sameArea(L, deps, registered_area, pending_area);
	if (!current_ok || !project_ok || !area_ok) {
		lua_pushnil(L);
		lua_pushliteral(L, "pending house road changed before readiness commit");
		return 2;
	}
	const bool has_sector_id = truthyField(L, current, "sector_id");
	int sector = 0;
	if (has_sector_id) {
		lua_getfield(L, current, "sector_id");
		const int sector_key = absoluteIndex(L, -1);
		lua_getfield(L, village2, "sectors");
		const int sectors = absoluteIndex(L, -1);
		if (lua_istable(L, sectors)) {
			lua_pushvalue(L, sector_key);
			lua_gettable(L, sectors);
			if (lua_toboolean(L, -1))
				sector = absoluteIndex(L, -1);
			else
				lua_pop(L, 1);
		}
		if (!sector) {
			lua_pushnil(L);
			lua_pushliteral(L, "authorized housing sector disappeared");
			return 2;
		}
	}
	auto fieldIsTrue = [&](int table, const char *name) {
		lua_getfield(L, table, name);
		const bool value = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
		lua_pop(L, 1);
		return value;
	};
	bool readiness_changed = !fieldIsTrue(current, "road_ready");
	if (has_sector_id) {
		if (!fieldIsTrue(sector, "road_ready") ||
				!fieldEqualsField(L, sector, "road_project_id", pending, "project_id"))
			readiness_changed = true;
	}
	if (!readiness_changed) {
		lua_pushboolean(L, 1);
		return 1;
	}
	setBoolField(L, current, "road_ready", true);
	if (sector) {
		setBoolField(L, sector, "road_ready", true);
		lua_pushvalue(L, pending_project_id);
		lua_setfield(L, sector, "road_project_id");
		auto copyPending = [&](const char *source_name, const char *target_name) {
			lua_getfield(L, pending, source_name);
			const int value = absoluteIndex(L, -1);
			callApiResults(L, api, "_copy", {value}, 1);
			lua_setfield(L, sector, target_name);
		};
		copyPending("cells", "road_cells");
		copyPending("road_surfaces", "road_surfaces");
		copyPending("entrance", "road_entrance");
		copyPending("actor", "actor");
	}
	if (!hasCoreFunction(L, "native_village_store_set_village_fields")) {
		lua_pushnil(L);
		lua_pushliteral(L, "completed road readiness could not be saved");
		return 2;
	}
	lua_createtable(L, 0, 2);
	const int update = absoluteIndex(L, -1);
	lua_getfield(L, village2, "pending_house_plot");
	lua_setfield(L, update, "pending_house_plot");
	lua_getfield(L, village2, "sectors");
	lua_setfield(L, update, "sectors");
	callCoreResults(
			L, "native_village_store_set_village_fields", {village_id, update}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_pushnil(L);
		lua_pushliteral(L, "completed road readiness could not be saved");
		return 2;
	}
	lua_pushboolean(L, 1);
	return 1;
}

} // namespace

int ModApiFmMob::l_native_village_register_house_road_links_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int api = 1;
	const int deps = 2;
	auto setMethod = [&](const char *name, lua_CFunction fn) {
		lua_pushvalue(L, api);
		lua_pushvalue(L, deps);
		lua_pushcclosure(L, fn, 2);
		lua_setfield(L, api, name);
	};
	setMethod("find_house_road_link", findHouseRoadLink);
	setMethod("start_house_road_link", startHouseRoadLink);
	setMethod("advance_house_road_link", advanceHouseRoadLink);
	return 0;
}
