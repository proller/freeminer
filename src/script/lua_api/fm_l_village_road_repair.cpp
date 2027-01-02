// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace
{
using namespace FmVillageLua;

constexpr int kMaxSurfaces = 256;

struct RoadRepairState
{
	std::unordered_map<std::string, long long> cursors;
	long long template_sequence = 0;
};

std::unordered_map<lua_State *, RoadRepairState> g_road_repair_states;

RoadRepairState &repairState(lua_State *L)
{
	return g_road_repair_states[L];
}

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

bool fieldIsString(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool result = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	return result;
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

std::string numberText(double value)
{
	if (std::isfinite(value) && std::floor(value) == value &&
			std::fabs(value) < 9007199254740992.0)
		return std::to_string(static_cast<long long>(value));
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "%.14g", value);
	return std::string(buffer);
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

int pushCoreTableValue(lua_State *L, const char *table_name, int key)
{
	key = absoluteIndex(L, key);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, table_name);
	const int table = absoluteIndex(L, -1);
	lua_pushvalue(L, key);
	lua_gettable(L, table);
	lua_remove(L, core);
	lua_remove(L, core);
	return absoluteIndex(L, -1);
}

bool coreTableHas(lua_State *L, const char *table_name, int key)
{
	const int value = pushCoreTableValue(L, table_name, key);
	const bool present = lua_toboolean(L, value) != 0;
	lua_pop(L, 1);
	return present;
}

double coreItemGroupValue(lua_State *L, const std::string &name, const char *group)
{
	if (!hasCoreFunction(L, "get_item_group"))
		return 0;
	lua_pushlstring(L, name.data(), name.size());
	const int name_index = absoluteIndex(L, -1);
	lua_pushstring(L, group);
	const int group_index = absoluteIndex(L, -1);
	callCoreResults(L, "get_item_group", {name_index, group_index}, 1);
	const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	return value;
}

bool defLiquidBad(lua_State *L, int def)
{
	lua_getfield(L, def, "liquidtype");
	const bool bad = lua_toboolean(L, -1) &&
					 !(lua_type(L, -1) == LUA_TSTRING && stringValue(L, -1) == "none");
	lua_pop(L, 1);
	return bad;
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

double numberOrZeroField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	double value = 0;
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return value;
}

std::string keyFor(const std::string &area_id, double x, double y, double z)
{
	return area_id + ":" + numberText(x) + ":" + numberText(y) + ":" + numberText(z);
}

int roadSurfaceRecords(lua_State *L, int value)
{
	lua_createtable(L, 0, 0);
	const int records = absoluteIndex(L, -1);
	if (!lua_toboolean(L, value) || !lua_istable(L, value))
		return records;
	for (int index = 1; index <= kMaxSurfaces; ++index) {
		lua_rawgeti(L, value, index);
		if (lua_istable(L, -1))
			rawArrayAppend(L, records, -1);
		lua_pop(L, 1);
	}
	return records;
}

int pushRecordsField(lua_State *L, int village, const char *field)
{
	lua_getfield(L, village, field);
	const int raw = absoluteIndex(L, -1);
	const int records = roadSurfaceRecords(L, raw);
	lua_remove(L, raw);
	return records;
}

bool pushRoadArea(lua_State *L, int village, int area_id, int actor)
{
	if (!lua_istable(L, village))
		return false;
	lua_getfield(L, village, "resource_areas");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int areas = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count; ++index) {
		lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
		const int area = absoluteIndex(L, -1);
		const bool matches = lua_istable(L, area) &&
							 fieldEqualsValue(L, area, "id", area_id) &&
							 stringFieldEquals(L, area, "kind", "road") &&
							 fieldEqualsValue(L, area, "actor", actor);
		if (matches)
			return true;
		lua_pop(L, 1);
	}
	return false;
}

bool containsSurface(lua_State *L, int area, int pos)
{
	if (!lua_istable(L, area) || !lua_istable(L, pos))
		return false;
	double px = 0, py = 0, pz = 0;
	if (!readPosition(L, pos, &px, &py, &pz))
		return false;
	lua_getfield(L, area, "min");
	const int min = absoluteIndex(L, -1);
	lua_getfield(L, area, "max");
	const int max = absoluteIndex(L, -1);
	double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
	const bool valid = lua_istable(L, min) && lua_istable(L, max) &&
					   readPosition(L, min, &min_x, &min_y, &min_z) &&
					   readPosition(L, max, &max_x, &max_y, &max_z);
	lua_pop(L, 2);
	return valid && px >= min_x && px <= max_x && pz >= min_z && pz <= max_z &&
		   py >= min_y - 1 && py <= max_y;
}

bool hasActiveRepair(lua_State *L, int village, int surface_key, bool scan)
{
	if (!lua_istable(L, village))
		return false;
	lua_getfield(L, village, "road_repair_projects");
	const int index = absoluteIndex(L, -1);
	const bool index_is_nil = lua_isnil(L, index) != 0;
	if (!index_is_nil && !lua_istable(L, index) && !scan)
		return true;
	bool found = false;
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	if (lua_istable(L, index) && lua_istable(L, projects)) {
		lua_pushvalue(L, surface_key);
		lua_gettable(L, index);
		const int project_id = absoluteIndex(L, -1);
		if (lua_toboolean(L, project_id)) {
			lua_pushvalue(L, project_id);
			lua_gettable(L, projects);
			if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
				found = !truthyField(L, -1, "complete");
				lua_pop(L, 1);
				return found;
			}
		}
	}
	if (!scan)
		return false;
	if (lua_istable(L, projects)) {
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, value_top);
			if (lua_istable(L, project) &&
					fieldEqualsValue(L, project, "road_surface_key", surface_key) &&
					!truthyField(L, project, "complete")) {
				found = true;
				break;
			}
			lua_settop(L, value_top - 1);
		}
	}
	return found;
}

int validateRoadRepairAreas(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village = 1;
	const int areas = 2;
	if (!lua_istable(L, village) || !lua_istable(L, areas)) {
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_getfield(L, village, "projects");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, 1);
		return 1;
	}
	const int projects = absoluteIndex(L, -1);
	lua_getfield(L, village, "road_repair_projects");
	int index = 0;
	bool new_index = false;
	if (lua_istable(L, -1)) {
		index = absoluteIndex(L, -1);
	} else {
		lua_pop(L, 1);
		lua_newtable(L);
		index = absoluteIndex(L, -1);
		new_index = true;
	}
	if (new_index) {
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, value_top);
			const int project_id = absoluteIndex(L, value_top - 1);
			if (lua_istable(L, project) &&
					fieldIsString(L, project, "road_surface_key")) {
				lua_getfield(L, project, "road_surface_key");
				lua_pushvalue(L, project_id);
				lua_settable(L, index);
			}
			lua_settop(L, value_top - 1);
		}
	}
	lua_pushnil(L);
	while (lua_next(L, projects) != 0) {
		const int value_top = lua_gettop(L);
		const int project = absoluteIndex(L, value_top);
		const int project_id = absoluteIndex(L, value_top - 1);
		if (lua_istable(L, project) && !truthyField(L, project, "complete") &&
				fieldIsString(L, project, "road_surface_key")) {
			lua_getfield(L, project, "road_surface_key");
			lua_pushvalue(L, project_id);
			lua_settable(L, index);
		}
		lua_settop(L, value_top - 1);
	}
	const int surfaces = pushRecordsField(L, village, "road_surfaces");
	lua_pushnil(L);
	while (lua_next(L, index) != 0) {
		const int value_top = lua_gettop(L);
		const int surface_key = absoluteIndex(L, value_top - 1);
		const int project_id = absoluteIndex(L, value_top);
		lua_pushvalue(L, project_id);
		lua_gettable(L, projects);
		const int project = absoluteIndex(L, -1);
		if (lua_toboolean(L, project) && lua_istable(L, project) &&
				!truthyField(L, project, "complete")) {
			lua_getfield(L, project, "road_surface_area_id");
			const int area_id = absoluteIndex(L, -1);
			bool have_area_id = lua_toboolean(L, area_id) != 0;
			int area_id_use = area_id;
			if (!have_area_id) {
				lua_pop(L, 1);
				if (lua_istable(L, surfaces)) {
					for (std::size_t i = 1, c = lua_objlen(L, surfaces); i <= c; ++i) {
						lua_rawgeti(L, surfaces, static_cast<lua_Integer>(i));
						const int surface = absoluteIndex(L, -1);
						if (lua_istable(L, surface) &&
								fieldEqualsValue(L, surface, "key", surface_key)) {
							lua_getfield(L, surface, "area_id");
							area_id_use = absoluteIndex(L, -1);
							have_area_id = true;
							break;
						}
						lua_pop(L, 1);
					}
				}
				if (!have_area_id) {
					lua_pushnil(L);
					area_id_use = absoluteIndex(L, -1);
				}
			}
			int area = 0;
			if (lua_istable(L, areas)) {
				for (std::size_t ai = 1, ac = lua_objlen(L, areas); ai <= ac; ++ai) {
					lua_rawgeti(L, areas, static_cast<lua_Integer>(ai));
					const int candidate = absoluteIndex(L, -1);
					if (lua_istable(L, candidate) &&
							fieldEqualsValue(L, candidate, "id", area_id_use) &&
							stringFieldEquals(L, candidate, "kind", "road") &&
							fieldEqualsField(L, candidate, "actor", project, "actor")) {
						area = candidate;
						break;
					}
					lua_pop(L, 1);
				}
			}
			bool origin_ok = false;
			int origin = 0;
			if (area) {
				lua_getfield(L, project, "origin");
				origin = absoluteIndex(L, -1);
				callApiResults(L, api, "_position", {origin}, 1);
				origin_ok = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
			const bool contains = area && origin_ok && containsSurface(L, area, origin);
			if (!area || !origin_ok || !contains) {
				lua_pushboolean(L, 0);
				lua_pushliteral(L,
						"road area cannot change while a declared surface repair is active");
				return 2;
			}
		}
		lua_settop(L, value_top - 1);
	}
	lua_pushboolean(L, 1);
	return 1;
}

bool parseSurfaceKeyFields(lua_State *L, int surface, std::string *key_text,
		std::string *area_id_text, double *x, double *y, double *z)
{
	if (!lua_istable(L, surface) || !fieldIsString(L, surface, "area_id"))
		return false;
	lua_getfield(L, surface, "area_id");
	*area_id_text = stringValue(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, surface, "pos");
	const int pos = absoluteIndex(L, -1);
	const bool have_pos = lua_istable(L, pos) && readPosition(L, pos, x, y, z);
	lua_pop(L, 1);
	if (!have_pos)
		return false;
	*key_text = keyFor(*area_id_text, *x, *y, *z);
	return true;
}

int setRoadSurface(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	const int village_id = 1;
	const int area_id_arg = 2;
	const int pos = 3;
	const int actor = 4;
	const int remove_arg = 5;
	const int village = pushVillageView(L, api, village_id,
			{"projects", "resource_areas", "road_repair_projects", "road_surfaces"});
	if (!lua_toboolean(L, village) || !lua_istable(L, village)) {
		lua_pushboolean(L, 0);
		lua_pushnil(L);
		return 2;
	}
	bool valid = lua_type(L, area_id_arg) == LUA_TSTRING &&
				 lua_type(L, actor) == LUA_TSTRING &&
				 (lua_isnil(L, remove_arg) || lua_type(L, remove_arg) == LUA_TBOOLEAN);
	if (valid) {
		callApiResults(L, api, "_position", {pos}, 1);
		valid = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	if (!valid) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "invalid road surface");
		return 2;
	}
	if (!pushRoadArea(L, village, area_id_arg, actor)) {
		lua_pushboolean(L, 0);
		lua_pushliteral(
				L, "road area or surface position is not approved for this actor");
		return 2;
	}
	const int area = absoluteIndex(L, -1);
	if (!containsSurface(L, area, pos)) {
		lua_pushboolean(L, 0);
		lua_pushliteral(
				L, "road area or surface position is not approved for this actor");
		return 2;
	}
	const int surfaces = pushRecordsField(L, village, "road_surfaces");
	double px = 0, py = 0, pz = 0;
	readPosition(L, pos, &px, &py, &pz);
	const std::string surface_key = keyFor(stringValue(L, area_id_arg), px, py, pz);
	lua_pushlstring(L, surface_key.data(), surface_key.size());
	const int surface_key_index = absoluteIndex(L, -1);
	int found = 0;
	for (int index = 1; index <= kMaxSurfaces; ++index) {
		lua_rawgeti(L, surfaces, index);
		const bool match =
				lua_istable(L, -1) && fieldEqualsValue(L, -1, "key", surface_key_index);
		lua_pop(L, 1);
		if (match) {
			found = index;
			break;
		}
	}
	if (hasActiveRepair(L, village, surface_key_index, true)) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "road surface has an active repair project");
		return 2;
	}
	lua_getfield(L, village, "road_repair_projects");
	bool have_repair_index = lua_toboolean(L, -1) && lua_istable(L, -1);
	int repair_index = have_repair_index ? absoluteIndex(L, -1) : 0;
	if (!have_repair_index)
		lua_pop(L, 1);
	int previous_project = 0;
	if (have_repair_index) {
		lua_pushvalue(L, surface_key_index);
		lua_gettable(L, repair_index);
		previous_project = absoluteIndex(L, -1);
	} else {
		lua_pushnil(L);
		previous_project = absoluteIndex(L, -1);
	}
	auto restorePrevious = [&]() {
		if (have_repair_index) {
			lua_pushvalue(L, surface_key_index);
			lua_pushvalue(L, previous_project);
			lua_settable(L, repair_index);
		}
	};
	auto removeRepairKey = [&]() {
		if (have_repair_index) {
			lua_pushvalue(L, surface_key_index);
			lua_pushnil(L);
			lua_settable(L, repair_index);
		}
	};
	auto updateVillage = [&]() -> bool {
		if (have_repair_index) {
			lua_pushvalue(L, repair_index);
			lua_setfield(L, village, "road_repair_projects");
		} else {
			lua_newtable(L);
			lua_setfield(L, village, "road_repair_projects");
		}
		lua_pushvalue(L, surfaces);
		lua_setfield(L, village, "road_surfaces");
		if (!hasCoreFunction(L, "native_village_store_set_village_fields"))
			return false;
		lua_createtable(L, 0, 2);
		const int update = absoluteIndex(L, -1);
		lua_pushvalue(L, surfaces);
		lua_setfield(L, update, "road_surfaces");
		if (have_repair_index)
			lua_pushvalue(L, repair_index);
		else
			lua_newtable(L);
		lua_setfield(L, update, "road_repair_projects");
		callCoreResults(
				L, "native_village_store_set_village_fields", {village_id, update}, 1);
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return saved;
	};
	if (lua_toboolean(L, remove_arg)) {
		int removed = 0;
		if (found) {
			lua_getglobal(L, "table");
			const int lib = absoluteIndex(L, -1);
			lua_getfield(L, lib, "remove");
			lua_pushvalue(L, surfaces);
			lua_pushnumber(L, found);
			lua_call(L, 2, 1);
			removed = absoluteIndex(L, -1);
		} else if (!lua_toboolean(L, previous_project)) {
			lua_pushboolean(L, 1);
			return 1;
		}
		removeRepairKey();
		if (!updateVillage()) {
			if (found) {
				// table.insert(surfaces, found, removed)
				lua_getglobal(L, "table");
				const int lib = absoluteIndex(L, -1);
				lua_getfield(L, lib, "insert");
				lua_pushvalue(L, surfaces);
				lua_pushnumber(L, found);
				lua_pushvalue(L, removed);
				lua_call(L, 3, 0);
			}
			restorePrevious();
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "village storage unavailable");
			return 2;
		}
		lua_pushboolean(L, 1);
		return 1;
	}
	// Node validation and record creation.
	bool node_ok = apiCallTruthy(L, api, "is_safe_node_position", {pos});
	int node = 0;
	if (node_ok) {
		callCoreResults(L, "get_node_or_nil", {pos}, 1);
		node = absoluteIndex(L, -1);
		node_ok = lua_toboolean(L, node) && lua_istable(L, node);
	}
	if (!node_ok) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "surface must be a loaded, safe, registered road node");
		return 2;
	}
	const std::string node_name = stringField(L, node, "name");
	lua_getfield(L, node, "name");
	const int node_name_index = absoluteIndex(L, -1);
	const bool registered = node_name != "ignore" &&
							coreTableHas(L, "registered_nodes", node_name_index) &&
							apiCallTruthy(L, api, "is_safe_road_surface", {node}) &&
							coreTableHas(L, "registered_items", node_name_index);
	if (!registered) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "surface must be a loaded, safe, registered road node");
		return 2;
	}
	const double param2 = numberOrZeroField(L, node, "param2");
	if (param2 < 0 || param2 > 255 || std::floor(param2) != param2) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "road surface orientation is invalid");
		return 2;
	}
	lua_createtable(L, 0, 6);
	const int record = absoluteIndex(L, -1);
	lua_pushvalue(L, surface_key_index);
	lua_setfield(L, record, "key");
	lua_pushvalue(L, area_id_arg);
	lua_setfield(L, record, "area_id");
	lua_pushvalue(L, actor);
	lua_setfield(L, record, "actor");
	callApiResults(L, api, "_copy", {pos}, 1);
	lua_setfield(L, record, "pos");
	lua_pushlstring(L, node_name.data(), node_name.size());
	lua_setfield(L, record, "node");
	setNumberField(L, record, "param2", param2);
	if (found) {
		lua_rawgeti(L, surfaces, found);
		const int previous_surface = absoluteIndex(L, -1);
		lua_pushvalue(L, record);
		lua_rawseti(L, surfaces, found);
		removeRepairKey();
		if (!updateVillage()) {
			lua_pushvalue(L, previous_surface);
			lua_rawseti(L, surfaces, found);
			restorePrevious();
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "village storage unavailable");
			return 2;
		}
		lua_pushboolean(L, 1);
		return 1;
	}
	if (lua_objlen(L, surfaces) >= static_cast<std::size_t>(kMaxSurfaces)) {
		restorePrevious();
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "road surface limit reached");
		return 2;
	}
	const int old_count = static_cast<int>(lua_objlen(L, surfaces));
	lua_pushvalue(L, record);
	lua_rawseti(L, surfaces, old_count + 1);
	removeRepairKey();
	if (!updateVillage()) {
		lua_pushnil(L);
		lua_rawseti(L, surfaces, old_count + 1);
		restorePrevious();
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	lua_pushboolean(L, 1);
	return 1;
}

int roadSurfaceProjectValid(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village = 1;
	const int project = 2;
	if (!lua_istable(L, project)) {
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_getfield(L, project, "road_surface_key");
	const bool key_nil = lua_isnil(L, -1) != 0;
	lua_pop(L, 1);
	if (key_nil) {
		lua_pushboolean(L, 1);
		return 1;
	}
	if (!lua_istable(L, village)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int surfaces = pushRecordsField(L, village, "road_surfaces");
	int surface = 0;
	if (lua_istable(L, surfaces)) {
		for (std::size_t index = 1, count = lua_objlen(L, surfaces); index <= count;
				++index) {
			lua_rawgeti(L, surfaces, static_cast<lua_Integer>(index));
			const int candidate = absoluteIndex(L, -1);
			if (lua_istable(L, candidate) &&
					fieldEqualsField(L, candidate, "key", project, "road_surface_key"))
				surface = candidate;
			else
				lua_pop(L, 1);
			if (surface)
				break;
		}
	}
	if (!surface || !fieldEqualsField(L, surface, "actor", project, "actor") ||
			!fieldIsString(L, surface, "area_id")) {
		lua_pushboolean(L, 0);
		return 1;
	}
	bool positions_ok = true;
	lua_getfield(L, surface, "pos");
	const int surface_pos = absoluteIndex(L, -1);
	callApiResults(L, api, "_position", {surface_pos}, 1);
	if (!lua_toboolean(L, -1))
		positions_ok = false;
	lua_pop(L, 1);
	lua_getfield(L, project, "origin");
	const int project_origin = absoluteIndex(L, -1);
	callApiResults(L, api, "_position", {project_origin}, 1);
	if (!lua_toboolean(L, -1))
		positions_ok = false;
	lua_pop(L, 1);
	if (!positions_ok) {
		lua_pushboolean(L, 0);
		return 1;
	}
	double sx = 0, sy = 0, sz = 0;
	const bool have_surface_pos = readPosition(L, surface_pos, &sx, &sy, &sz);
	double ox = 0, oy = 0, oz = 0;
	const bool have_project_origin = readPosition(L, project_origin, &ox, &oy, &oz);
	std::string key_text, area_id_text;
	double kx = 0, ky = 0, kz = 0;
	const bool key_ok =
			parseSurfaceKeyFields(L, surface, &key_text, &area_id_text, &kx, &ky, &kz) &&
			fieldEqualsValue(L, surface, "key",
					(lua_pushlstring(L, key_text.data(), key_text.size()),
							absoluteIndex(L, -1))) &&
			have_surface_pos && have_project_origin && sx == ox && sy == oy && sz == oz;
	if (!key_ok) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, surface, "area_id");
	const int area_id = absoluteIndex(L, -1);
	lua_getfield(L, surface, "actor");
	const int actor = absoluteIndex(L, -1);
	const bool have_area = pushRoadArea(L, village, area_id, actor);
	if (!have_area) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int area = absoluteIndex(L, -1);
	int tpl = 0;
	if (hasApiFunction(L, api, "_project_template")) {
		callApiResults(L, api, "_project_template", {project}, 1);
		if (lua_toboolean(L, -1))
			tpl = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	int step = 0;
	if (tpl && lua_istable(L, tpl)) {
		lua_getfield(L, tpl, "steps");
		if (lua_istable(L, -1)) {
			lua_rawgeti(L, -1, 1);
			if (lua_toboolean(L, -1) && lua_istable(L, -1))
				step = absoluteIndex(L, -1);
			else
				lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}
	(void)kx;
	(void)ky;
	(void)kz;
	bool valid = area && containsSurface(L, area, surface_pos) && step;
	if (valid) {
		valid = fieldEqualsField(L, step, "item", surface, "node");
		lua_getfield(L, step, "node");
		const int step_node = absoluteIndex(L, -1);
		valid = valid && lua_istable(L, step_node) &&
				fieldEqualsField(L, step_node, "name", surface, "node") &&
				numberOrZeroField(L, step_node, "param2") ==
						numberOrZeroField(L, surface, "param2");
	}
	lua_pushboolean(L, valid ? 1 : 0);
	return 1;
}

bool surfaceChanged(
		lua_State *L, int api, int village, int surface, int area, int *out_node)
{
	*out_node = 0;
	if (!lua_istable(L, surface) || !fieldIsString(L, surface, "key") ||
			!fieldIsString(L, surface, "node") || !lua_toboolean(L, area) ||
			!fieldEqualsField(L, surface, "actor", area, "actor"))
		return false;
	lua_getfield(L, surface, "pos");
	const int pos = absoluteIndex(L, -1);
	if (!lua_istable(L, pos) || !containsSurface(L, area, pos))
		return false;
	callApiResults(L, api, "_position", {pos}, 1);
	const bool pos_ok = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!pos_ok)
		return false;
	if (!fieldIsString(L, surface, "area_id"))
		return false;
	lua_getfield(L, surface, "area_id");
	const std::string area_id = stringValue(L, -1);
	lua_pop(L, 1);
	double sx = 0, sy = 0, sz = 0;
	if (!readPosition(L, pos, &sx, &sy, &sz))
		return false;
	const std::string expected_key = keyFor(area_id, sx, sy, sz);
	lua_pushlstring(L, expected_key.data(), expected_key.size());
	const int key_index = absoluteIndex(L, -1);
	if (!fieldEqualsValue(L, surface, "key", key_index))
		return false;
	lua_getfield(L, surface, "param2");
	const bool param2_number = lua_type(L, -1) == LUA_TNUMBER;
	const double surface_param2 = param2_number ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (!param2_number || std::floor(surface_param2) != surface_param2 ||
			surface_param2 < 0 || surface_param2 > 255)
		return false;
	lua_getfield(L, surface, "node");
	const int node_key = absoluteIndex(L, -1);
	const bool expected_ok = coreTableHas(L, "registered_nodes", node_key);
	lua_createtable(L, 0, 1);
	const int node_view = absoluteIndex(L, -1);
	lua_getfield(L, surface, "node");
	lua_setfield(L, node_view, "name");
	const bool safe_surface = apiCallTruthy(L, api, "is_safe_road_surface", {node_view});
	const bool item_ok = coreTableHas(L, "registered_items", node_key);
	if (!expected_ok || !safe_surface || !item_ok)
		return false;
	lua_getfield(L, area, "actor");
	const int area_actor = absoluteIndex(L, -1);
	if (!apiCallTruthy(L, api, "is_safe_node_position", {pos}) ||
			!apiCallTruthy(L, api, "inside_village", {village, pos}) ||
			isProtected(L, pos, area_actor) || isProtectedEmpty(L, pos))
		return false;
	callCoreResults(L, "get_node_or_nil", {pos}, 1);
	const int node = absoluteIndex(L, -1);
	if (!lua_toboolean(L, node) || !lua_istable(L, node))
		return false;
	const std::string node_name = stringField(L, node, "name");
	if (node_name == "ignore")
		return false;
	if (fieldEqualsField(L, node, "name", surface, "node") &&
			numberOrZeroField(L, node, "param2") ==
					numberOrZeroField(L, surface, "param2"))
		return false;
	const int current = pushCoreTableValue(
			L, "registered_nodes", (lua_getfield(L, node, "name"), absoluteIndex(L, -1)));
	if (!lua_toboolean(L, current) || !lua_istable(L, current) ||
			!truthyField(L, current, "buildable_to") ||
			numberOrZeroField(L, current, "damage_per_second") > 0 ||
			defLiquidBad(L, current) || coreItemGroupValue(L, node_name, "water") > 0 ||
			coreItemGroupValue(L, node_name, "lava") > 0)
		return false;
	for (int height = 1; height <= 2; ++height) {
		pushPosition(L, sx, sy + height, sz);
		const int above = absoluteIndex(L, -1);
		if (!apiCallTruthy(L, api, "is_safe_node_position", {above}) ||
				!apiCallTruthy(L, api, "inside_village", {village, above}) ||
				isProtected(L, above, area_actor) || isProtectedEmpty(L, above))
			return false;
		callCoreResults(L, "get_node_or_nil", {above}, 1);
		const int above_node = absoluteIndex(L, -1);
		if (!lua_toboolean(L, above_node) || !lua_istable(L, above_node))
			return false;
		const std::string above_name = stringField(L, above_node, "name");
		if (above_name == "ignore")
			return false;
		const int above_def = pushCoreTableValue(L, "registered_nodes",
				(lua_getfield(L, above_node, "name"), absoluteIndex(L, -1)));
		if (!lua_toboolean(L, above_def) || !lua_istable(L, above_def) ||
				truthyField(L, above_def, "walkable") ||
				numberOrZeroField(L, above_def, "damage_per_second") > 0 ||
				defLiquidBad(L, above_def) ||
				coreItemGroupValue(L, above_name, "water") > 0 ||
				coreItemGroupValue(L, above_name, "lava") > 0)
			return false;
	}
	lua_pushvalue(L, node);
	*out_node = absoluteIndex(L, -1);
	return true;
}

int startSurfaceRepair(
		lua_State *L, int api, int village_id, int village, int surface, int current)
{
	lua_getfield(L, surface, "area_id");
	const int surface_area_id = absoluteIndex(L, -1);
	lua_getfield(L, surface, "actor");
	const int surface_actor = absoluteIndex(L, -1);
	if (!pushRoadArea(L, village, surface_area_id, surface_actor)) {
		lua_pushnil(L);
		return 1;
	}
	const int area = absoluteIndex(L, -1);
	lua_getfield(L, village, "next_project");
	const std::string project_id = lua_toboolean(L, -1) ? luaValueString(L, -1) : "1";
	lua_pop(L, 1);
	lua_pushlstring(L, project_id.data(), project_id.size());
	const int project_id_index = absoluteIndex(L, -1);
	RoadRepairState &state = repairState(L);
	state.template_sequence += 1;
	const std::string template_id =
			"road_fix_" + project_id + "_" + std::to_string(state.template_sequence);
	lua_getfield(L, surface, "node");
	const int surface_node = absoluteIndex(L, -1);
	const double surface_param2 = numberOrZeroField(L, surface, "param2");
	lua_getfield(L, current, "name");
	const int current_name = absoluteIndex(L, -1);
	const double current_param2 = numberOrZeroField(L, current, "param2");
	lua_createtable(L, 0, 3);
	const int definition = absoluteIndex(L, -1);
	setNumberField(L, definition, "version", 1);
	setStringField(L, definition, "title", "Approved road surface repair");
	lua_createtable(L, 1, 0);
	const int steps = absoluteIndex(L, -1);
	lua_createtable(L, 0, 5);
	const int step = absoluteIndex(L, -1);
	pushPosition(L, 0, 0, 0);
	lua_setfield(L, step, "pos");
	pushPosition(L, 0, -1, 0);
	lua_setfield(L, step, "support");
	lua_pushvalue(L, surface_node);
	lua_setfield(L, step, "item");
	lua_createtable(L, 0, 2);
	const int node_def = absoluteIndex(L, -1);
	lua_pushvalue(L, surface_node);
	lua_setfield(L, node_def, "name");
	setNumberField(L, node_def, "param2", surface_param2);
	lua_setfield(L, step, "node");
	lua_createtable(L, 0, 2);
	const int expected = absoluteIndex(L, -1);
	lua_pushvalue(L, current_name);
	lua_setfield(L, expected, "name");
	setNumberField(L, expected, "param2", current_param2);
	lua_setfield(L, step, "expected");
	lua_rawseti(L, steps, 1);
	lua_setfield(L, definition, "steps");
	lua_getfield(L, surface, "key");
	const int surface_key = absoluteIndex(L, -1);
	lua_getfield(L, surface, "pos");
	const int surface_pos = absoluteIndex(L, -1);
	lua_getfield(L, area, "actor");
	const int area_actor = absoluteIndex(L, -1);
	lua_createtable(L, 0, 3);
	const int payload = absoluteIndex(L, -1);
	lua_pushvalue(L, project_id_index);
	lua_setfield(L, payload, "project_id");
	lua_pushvalue(L, surface_key);
	lua_setfield(L, payload, "surface_key");
	lua_pushvalue(L, surface_area_id);
	lua_setfield(L, payload, "area_id");
	lua_pushvalue(L, payload);
	lua_pushcclosure(
			L,
			[](lua_State *state) -> int {
				const int payload_idx = lua_upvalueindex(1);
				if (lua_gettop(state) < 2)
					lua_settop(state, 2);
				lua_getfield(state, payload_idx, "project_id");
				lua_pushvalue(state, 2);
				const bool same = luaValuesEqual(state, -1, -2);
				lua_pop(state, 2);
				if (!same) {
					lua_pushboolean(state, 0);
					return 1;
				}
				lua_getfield(state, 1, "projects");
				const int projects = absoluteIndex(state, -1);
				int project = 0;
				if (lua_istable(state, projects)) {
					lua_pushvalue(state, 2);
					lua_gettable(state, projects);
					if (lua_toboolean(state, -1) && lua_istable(state, -1))
						project = absoluteIndex(state, -1);
					else
						lua_pop(state, 1);
				}
				if (!project)
					return 0;
				lua_getfield(state, payload_idx, "surface_key");
				lua_setfield(state, project, "road_surface_key");
				lua_getfield(state, payload_idx, "area_id");
				lua_setfield(state, project, "road_surface_area_id");
				lua_getfield(state, 1, "road_repair_projects");
				if (!lua_toboolean(state, -1) || !lua_istable(state, -1)) {
					lua_pop(state, 1);
					lua_newtable(state);
				}
				const int repair_map = absoluteIndex(state, -1);
				lua_pushvalue(state, repair_map);
				lua_setfield(state, 1, "road_repair_projects");
				lua_getfield(state, payload_idx, "surface_key");
				lua_pushvalue(state, 2);
				lua_settable(state, repair_map);
				lua_pushboolean(state, 1);
				return 1;
			},
			1);
	const int callback = absoluteIndex(L, -1);
	lua_pushlstring(L, template_id.data(), template_id.size());
	const int template_name = absoluteIndex(L, -1);
	lua_pushnumber(L, 0);
	const int zero = absoluteIndex(L, -1);
	lua_pushliteral(L, "road_repair");
	const int adapter = absoluteIndex(L, -1);
	callApiResults(L, api, "add_build_project",
			{village_id, template_name, surface_pos, area_actor, zero, callback, adapter,
					definition},
			1);
	const int result = absoluteIndex(L, -1);
	lua_pushliteral(L, "projects");
	const int field = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_field", {village_id, field}, 1);
	const int projects = absoluteIndex(L, -1);
	int saved = 0;
	if (lua_toboolean(L, projects) && lua_istable(L, projects)) {
		lua_pushvalue(L, project_id_index);
		lua_gettable(L, projects);
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			saved = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	if (saved && fieldEqualsValue(L, saved, "road_surface_key", surface_key)) {
		lua_pushvalue(L, project_id_index);
		return 1;
	}
	lua_pushvalue(L, result);
	return 1;
}

int planRoadSurfaceRepairs(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village_id = 1;
	if (lua_isnoneornil(L, 2))
		lua_pushnumber(L, 16);
	else
		lua_pushvalue(L, 2);
	const int budget_input = absoluteIndex(L, -1);
	if (lua_type(L, budget_input) != LUA_TNUMBER) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid road repair scan budget");
		lua_pushnumber(L, 0);
		return 3;
	}
	const double raw_budget = lua_tonumber(L, budget_input);
	if (!std::isfinite(raw_budget) || std::floor(raw_budget) != raw_budget ||
			raw_budget < 1) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid road repair scan budget");
		lua_pushnumber(L, 0);
		return 3;
	}
	const int budget = static_cast<int>(std::min(32.0, raw_budget));
	const int village = pushVillageView(L, api, village_id,
			{"alarm", "jobs", "projects", "resource_areas", "road_repair_projects",
					"road_surfaces"});
	if (!lua_toboolean(L, village) || !lua_istable(L, village) ||
			truthyField(L, village, "alarm")) {
		lua_pushnil(L);
		lua_pushliteral(L, "no registered road surfaces");
		lua_pushnumber(L, 0);
		return 3;
	}
	const int surfaces = pushRecordsField(L, village, "road_surfaces");
	const std::size_t surface_count = lua_objlen(L, surfaces);
	if (surface_count == 0) {
		lua_pushnil(L);
		lua_pushliteral(L, "no registered road surfaces");
		lua_pushnumber(L, 0);
		return 3;
	}
	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			const bool match = lua_istable(L, -1) &&
							   stringFieldEquals(L, -1, "managed_adapter", "road_repair");
			lua_pop(L, 1);
			if (match) {
				lua_pushnil(L);
				lua_pushliteral(L, "road surface repair already queued");
				lua_pushnumber(L, 0);
				return 3;
			}
		}
	}
	RoadRepairState &state = repairState(L);
	const std::string village_key = luaValueString(L, village_id);
	const long long count =
			std::min<long long>(kMaxSurfaces, static_cast<long long>(surface_count));
	long long cursor = 1;
	auto cursor_it = state.cursors.find(village_key);
	if (cursor_it != state.cursors.end())
		cursor = cursor_it->second;
	if (cursor < 1 || cursor > count)
		cursor = 1;
	int examined = 0;
	const int passes = static_cast<int>(std::min<long long>(budget, count));
	for (int offset = 0; offset < passes; ++offset) {
		const int loop_top = lua_gettop(L);
		const long long index = ((cursor + offset - 1) % count) + 1;
		lua_rawgeti(L, surfaces, static_cast<lua_Integer>(index));
		const int surface = absoluteIndex(L, -1);
		++examined;
		int area = 0;
		bool area_ok = false;
		if (lua_istable(L, surface)) {
			lua_getfield(L, surface, "area_id");
			const int area_id = absoluteIndex(L, -1);
			lua_getfield(L, surface, "actor");
			const int actor = absoluteIndex(L, -1);
			area_ok = pushRoadArea(L, village, area_id, actor);
			if (area_ok)
				area = absoluteIndex(L, -1);
		}
		lua_getfield(L, surface, "key");
		const int surface_key = absoluteIndex(L, -1);
		if (area_ok && !hasActiveRepair(L, village, surface_key, false)) {
			int node = 0;
			if (surfaceChanged(L, api, village, surface, area, &node)) {
				const int result_count =
						startSurfaceRepair(L, api, village_id, village, surface, node);
				const int result = absoluteIndex(L, -1);
				state.cursors[village_key] = (index % count) + 1;
				if (result_count > 0 && lua_toboolean(L, result)) {
					lua_pushvalue(L, result);
					lua_pushnil(L);
					lua_pushnumber(L, examined);
					return 3;
				}
				lua_pushnil(L);
				lua_pushliteral(L, "road repair project could not start");
				lua_pushnumber(L, examined);
				return 3;
			}
		}
		lua_settop(L, loop_top);
	}
	state.cursors[village_key] = ((cursor + examined - 1) % count) + 1;
	lua_pushnil(L);
	lua_pushliteral(L, "no repairable declared road surface found");
	lua_pushnumber(L, examined);
	return 3;
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_road_repair_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	RoadRepairState &state = repairState(L);
	state.cursors.clear();
	state.template_sequence = 0;
	setClosureField(L, api, "_validate_road_repair_areas", validateRoadRepairAreas);
	setClosureField(L, api, "set_road_surface", setRoadSurface);
	setClosureField(L, api, "_road_surface_project_valid", roadSurfaceProjectValid);
	setClosureField(L, api, "plan_road_surface_repairs", planRoadSurfaceRepairs);
	return 0;
}
