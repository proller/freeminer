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

struct BootstrapClearState
{
	std::unordered_map<std::string, double> flooded_avoid;
};

std::unordered_map<lua_State *, BootstrapClearState> g_bootstrap_clear_states;

BootstrapClearState &clearState(lua_State *L)
{
	return g_bootstrap_clear_states[L];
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

bool fieldIsTrue(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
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

std::string numberText(double value)
{
	if (std::isfinite(value) && std::floor(value) == value &&
			std::fabs(value) < 9007199254740992.0)
		return std::to_string(static_cast<long long>(value));
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "%.14g", value);
	return std::string(buffer);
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

std::string clearanceDropName(lua_State *L, int api, const std::string &name)
{
	if (name == "default:stone")
		return "default:cobble";
	lua_getfield(L, api, "gallery_ore_drops");
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		lua_getfield(L, -1, name.c_str());
		if (lua_toboolean(L, -1)) {
			const std::string drop = luaValueString(L, -1);
			lua_pop(L, 2);
			return drop;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	if (hasCoreFunction(L, "get_node_drops")) {
		lua_pushlstring(L, name.data(), name.size());
		const int name_index = absoluteIndex(L, -1);
		pushCoreFunction(L, "get_node_drops");
		lua_pushvalue(L, name_index);
		const bool ok = lua_pcall(L, 1, 1, 0) == 0;
		if (ok) {
			const int drops = absoluteIndex(L, -1);
			bool found = false;
			std::string item;
			if (lua_istable(L, drops)) {
				lua_rawgeti(L, drops, 1);
				if (lua_type(L, -1) == LUA_TSTRING) {
					const std::string first = stringValue(L, -1);
					const std::size_t space = first.find_first_of(" \t\r\n");
					item = space == std::string::npos ? first : first.substr(0, space);
					found = !item.empty();
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1); // drops/value
			if (found)
				return item;
		} else {
			lua_pop(L, 1); // error
		}
	}
	return name;
}

bool isBootstrapClearableImpl(lua_State *L, int api, int node)
{
	if (!lua_toboolean(L, node) || !lua_istable(L, node))
		return false;
	const std::string name = stringField(L, node, "name");
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, nodes);
	const int def = absoluteIndex(L, -1);
	if (!lua_toboolean(L, def) || !lua_istable(L, def))
		return false;
	lua_getfield(L, def, "groups");
	const bool have_groups = lua_toboolean(L, -1) && lua_istable(L, -1);
	const int groups = have_groups ? absoluteIndex(L, -1) : 0;
	auto group = [&](const char *group_name) {
		if (have_groups) {
			lua_getfield(L, groups, group_name);
			if (lua_type(L, -1) == LUA_TNUMBER) {
				const double value = lua_tonumber(L, -1);
				lua_pop(L, 1);
				return value;
			}
			lua_pop(L, 1);
		}
		if (hasCoreFunction(L, "get_item_group")) {
			lua_pushlstring(L, name.data(), name.size());
			const int name_index = absoluteIndex(L, -1);
			lua_pushstring(L, group_name);
			const int group_index = absoluteIndex(L, -1);
			callCoreResults(L, "get_item_group", {name_index, group_index}, 1);
			const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			return value;
		}
		return 0.0;
	};
	lua_getfield(L, def, "liquidtype");
	const bool liquid_ok = !lua_toboolean(L, -1) || (lua_type(L, -1) == LUA_TSTRING &&
															stringValue(L, -1) == "none");
	lua_pop(L, 1);
	if (numberFieldOr(L, def, "damage_per_second", 0.0) > 0 || !liquid_ok)
		return false;
	const bool buildable = truthyField(L, def, "buildable_to");
	const bool walkable = truthyField(L, def, "walkable");
	if (buildable && !walkable && group("flora") > 0)
		return true;
	return group("tree") > 0 || group("leaves") > 0 || group("crumbly") > 0 ||
		   group("cracky") > 0 || group("choppy") > 0;
}

int isBootstrapClearableApi(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	lua_pushboolean(L, isBootstrapClearableImpl(L, api, 1) ? 1 : 0);
	return 1;
}

bool inspectPlot(lua_State *L, int api, int village, int origin, int bounds,
		bool allow_water, int *out_first, bool *out_water, std::string *error)
{
	*out_first = 0;
	*out_water = false;
	double min_x = 0, max_x = 0, min_y = 0, max_y = 0, min_z = 0, max_z = 0;
	if (!numberField(L, bounds, "min_x", &min_x) ||
			!numberField(L, bounds, "max_x", &max_x) ||
			!numberField(L, bounds, "min_y", &min_y) ||
			!numberField(L, bounds, "max_y", &max_y) ||
			!numberField(L, bounds, "min_z", &min_z) ||
			!numberField(L, bounds, "max_z", &max_z)) {
		*error = "invalid plot bounds";
		return false;
	}
	double ox = 0, oy = 0, oz = 0;
	readPosition(L, origin, &ox, &oy, &oz);
	lua_getfield(L, village, "setup_actor");
	const int actor = absoluteIndex(L, -1);
	lua_newtable(L);
	const int holder = absoluteIndex(L, -1);
	bool have_first = false;
	for (double x = min_x; x <= max_x; x += 1.0) {
		for (double z = min_z; z <= max_z; z += 1.0) {
			const int ground_top = lua_gettop(L);
			pushPosition(L, ox + x, oy + min_y - 1.0, oz + z);
			const int ground = absoluteIndex(L, -1);
			bool has_floor = false;
			int floor = 0;
			int def = 0;
			bool valid = false;
			if (apiCallTruthy(L, api, "is_safe_node_position", {ground})) {
				callCoreResults(L, "get_node_or_nil", {ground}, 1);
				floor = absoluteIndex(L, -1);
				has_floor = lua_toboolean(L, floor) && lua_istable(L, floor);
			}
			if (has_floor) {
				const std::string floor_name = stringField(L, floor, "name");
				lua_getglobal(L, "core");
				const int core = absoluteIndex(L, -1);
				lua_getfield(L, core, "registered_nodes");
				const int nodes = absoluteIndex(L, -1);
				lua_pushlstring(L, floor_name.data(), floor_name.size());
				lua_gettable(L, nodes);
				if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
					def = absoluteIndex(L, -1);
					valid = true;
				}
			}
			bool stable = false;
			if (valid && hasApiFunction(L, api, "is_stable_build_support"))
				stable = apiCallTruthy(
						L, api, "is_stable_build_support", {floor, def, ground});
			if (!valid || !stable ||
					!apiCallTruthy(L, api, "inside_village", {village, ground}) ||
					isProtected(L, ground, actor) || isProtectedEmpty(L, ground)) {
				*error = "plot foundation is unsafe or protected";
				return false;
			}
			for (double y = min_y; y <= max_y; y += 1.0) {
				const int point_top = lua_gettop(L);
				pushPosition(L, ox + x, oy + y, oz + z);
				const int position = absoluteIndex(L, -1);
				bool has_node = false;
				int node = 0;
				int node_def = 0;
				std::string node_name;
				if (apiCallTruthy(L, api, "is_safe_node_position", {position})) {
					callCoreResults(L, "get_node_or_nil", {position}, 1);
					node = absoluteIndex(L, -1);
					has_node = lua_toboolean(L, node) && lua_istable(L, node);
				}
				if (has_node) {
					node_name = stringField(L, node, "name");
					lua_getglobal(L, "core");
					const int core = absoluteIndex(L, -1);
					lua_getfield(L, core, "registered_nodes");
					const int nodes = absoluteIndex(L, -1);
					lua_pushlstring(L, node_name.data(), node_name.size());
					lua_gettable(L, nodes);
					if (lua_toboolean(L, -1) && lua_istable(L, -1))
						node_def = absoluteIndex(L, -1);
				}
				if (!node_def || node_name == "ignore" ||
						!apiCallTruthy(L, api, "inside_village", {village, position}) ||
						isProtected(L, position, actor) ||
						isProtectedEmpty(L, position)) {
					*error = "plot footprint is unsafe or protected";
					return false;
				}
				if (node_name != "air") {
					const bool is_water_source =
							allow_water &&
							(node_name == "default:water_source" ||
									node_name == "default:water_flowing" ||
									node_name == "default:river_water_source" ||
									node_name == "default:river_water_flowing");
					if (is_water_source) {
						*out_water = true;
					} else if (!isBootstrapClearableImpl(L, api, node)) {
						lua_getfield(L, node_def, "groups");
						if (!lua_toboolean(L, -1)) {
							lua_pop(L, 1);
							lua_newtable(L);
						}
						callCoreResults(L, "serialize", {absoluteIndex(L, -1)}, 1);
						std::string groups_text = luaValueString(L, -1);
						lua_pop(L, 2);
						lua_getfield(L, node_def, "damage_per_second");
						const std::string dps = luaValueString(L, -1);
						lua_pop(L, 1);
						lua_getfield(L, node_def, "liquidtype");
						const std::string liquid = luaValueString(L, -1);
						lua_pop(L, 1);
						*error = "plot contains a non-clearable obstruction: " +
								 node_name + " groups=" + groups_text + " dps=" + dps +
								 " liquid=" + liquid;
						return false;
					}
					if (!have_first) {
						lua_createtable(L, 0, 2);
						const int first = absoluteIndex(L, -1);
						lua_pushvalue(L, position);
						lua_setfield(L, first, "pos");
						lua_pushvalue(L, node);
						lua_setfield(L, first, "node");
						lua_pushvalue(L, first);
						lua_setfield(L, holder, "first");
						have_first = true;
					}
				}
				lua_settop(L, point_top);
			}
			lua_settop(L, ground_top);
		}
	}
	lua_getfield(L, holder, "first");
	*out_first = lua_toboolean(L, -1) ? absoluteIndex(L, -1) : 0;
	return true;
}

bool matchingProject(lua_State *L, int village, int plan, int actor)
{
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	if (!lua_istable(L, projects))
		return false;
	lua_getfield(L, plan, "origin");
	const int plan_origin = absoluteIndex(L, -1);
	double pcx = 0, pcy = 0, pcz = 0;
	const bool have_plan_origin = readPosition(L, plan_origin, &pcx, &pcy, &pcz);
	lua_pushnil(L);
	while (lua_next(L, projects) != 0) {
		const int value_top = lua_gettop(L);
		const int project = absoluteIndex(L, -1);
		bool matched = false;
		if (lua_istable(L, project) && have_plan_origin &&
				fieldEqualsField(L, project, "template", plan, "template") &&
				fieldEqualsValue(L, project, "actor", actor)) {
			lua_getfield(L, project, "origin");
			const int project_origin = absoluteIndex(L, -1);
			double x = 0, y = 0, z = 0;
			matched = readPosition(L, project_origin, &x, &y, &z) && x == pcx &&
					  y == pcy && z == pcz;
			lua_pop(L, 1);
		}
		lua_settop(L, value_top - 1);
		if (matched)
			return true;
	}
	return false;
}

bool finishClearance(lua_State *L, int api, int id, int plan, int actor)
{
	if (!pushVillageView(L, api, id,
				{"bootstrap_clearance", "boundary", "id", "meeting", "pending_house_plot",
						"projects", "resource_areas", "sector_approach_bounds", "sectors",
						"setup_actor", "stockpile"}))
		return false;
	const int village = absoluteIndex(L, -1);
	if (!lua_toboolean(L, village) || !lua_istable(L, village))
		return false;
	if (stringFieldEquals(L, plan, "template", "bootstrap_cistern")) {
		if (!hasCoreFunction(L, "native_village_store_set_village_fields"))
			return false;
		lua_createtable(L, 0, 1);
		const int updates = absoluteIndex(L, -1);
		setBoolField(L, updates, "bootstrap_clearance", false);
		callCoreResults(L, "native_village_store_set_village_fields", {id, updates}, 1);
		return lua_toboolean(L, -1) != 0;
	}
	lua_getfield(L, village, "pending_house_plot");
	const int previous_pending = absoluteIndex(L, -1);
	const bool have_pending =
			lua_toboolean(L, previous_pending) != 0 && lua_istable(L, previous_pending);
	if (truthyField(L, plan, "sector_id")) {
		if (!hasApiFunction(L, api, "sector_for_origin"))
			return false;
		lua_getfield(L, plan, "origin");
		const int plan_origin = absoluteIndex(L, -1);
		lua_getfield(L, plan, "sector_id");
		const int sector_id = absoluteIndex(L, -1);
		callApiResults(L, api, "sector_for_origin", {village, plan_origin, sector_id}, 2);
		const int sector = absoluteIndex(L, -1);
		const int found = absoluteIndex(L, -2);
		if (!lua_toboolean(L, found) || !lua_toboolean(L, sector) ||
				!lua_istable(L, sector) || !fieldIsTrue(L, sector, "road_ready"))
			return false;
	}
	if (have_pending) {
		if (!fieldEqualsField(L, previous_pending, "template", plan, "template"))
			return false;
		lua_getfield(L, previous_pending, "origin");
		const int previous_origin = absoluteIndex(L, -1);
		lua_getfield(L, plan, "origin");
		const int plan_origin = absoluteIndex(L, -1);
		lua_pushnumber(L, 0.01);
		const int radius = absoluteIndex(L, -1);
		const bool near =
				apiCallTruthy(L, api, "near", {previous_origin, plan_origin, radius});
		if (!near)
			return false;
	}
	lua_createtable(L, 0, 2);
	const int updates = absoluteIndex(L, -1);
	setBoolField(L, updates, "bootstrap_clearance", false);
	if (!matchingProject(L, village, plan, actor)) {
		lua_createtable(L, 0, 6);
		const int pending = absoluteIndex(L, -1);
		lua_getfield(L, plan, "template");
		lua_setfield(L, pending, "template");
		lua_getfield(L, plan, "origin");
		const int plan_origin = absoluteIndex(L, -1);
		callApiResults(L, api, "_copy", {plan_origin}, 1);
		lua_setfield(L, pending, "origin");
		lua_pushvalue(L, actor);
		lua_setfield(L, pending, "actor");
		lua_getfield(L, plan, "sector_id");
		lua_setfield(L, pending, "sector_id");
		if (truthyField(L, plan, "sector_id"))
			setBoolField(L, pending, "road_ready", true);
		setBoolField(L, pending, "clearance_ready", true);
		setBoolField(L, pending, "for_existing_residents",
				fieldIsTrue(L, plan, "for_existing_residents"));
		lua_setfield(L, updates, "pending_house_plot");
	}
	if (!hasCoreFunction(L, "native_village_store_set_village_fields"))
		return false;
	callCoreResults(L, "native_village_store_set_village_fields", {id, updates}, 1);
	return lua_toboolean(L, -1) != 0;
}

int startBootstrapClearance(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 6)
		lua_settop(L, 6);
	const int id = 1;
	const int origin = 2;
	const int template_arg = 3;
	const int bounds = 4;
	const int sector_id = 5;
	const int for_existing = 6;
	const bool have_village = pushVillageView(L, api, id,
			{"bootstrap_clearance", "boundary", "jobs", "meeting", "pending_house_plot",
					"resource_areas", "sector_approach_bounds", "sectors", "setup_actor",
					"stockpile", "stockpile_start"});
	const int village = absoluteIndex(L, -1);
	if (!have_village || !lua_toboolean(L, village) || !lua_istable(L, village) ||
			!truthyField(L, village, "stockpile_start") ||
			truthyField(L, village, "bootstrap_clearance") ||
			truthyField(L, village, "pending_house_plot") || !lua_istable(L, bounds)) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "invalid or unavailable starter clearance request");
		return 2;
	}
	double min_x = 0, max_x = 0, min_y = 0, max_y = 0, min_z = 0, max_z = 0;
	if (!numberField(L, bounds, "min_x", &min_x) ||
			!numberField(L, bounds, "max_x", &max_x) ||
			!numberField(L, bounds, "min_y", &min_y) ||
			!numberField(L, bounds, "max_y", &max_y) ||
			!numberField(L, bounds, "min_z", &min_z) ||
			!numberField(L, bounds, "max_z", &max_z) || max_x - min_x > 8 ||
			max_z - min_z > 8 || max_y - min_y > 8) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "invalid or unavailable starter clearance request");
		return 2;
	}
	if (lua_toboolean(L, sector_id)) {
		if (!hasApiFunction(L, api, "sector_for_origin")) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "sector house plot has no verified road");
			return 2;
		}
		callApiResults(L, api, "sector_for_origin", {village, origin, sector_id}, 2);
		const int sector = absoluteIndex(L, -1);
		const int found = absoluteIndex(L, -2);
		if (!lua_toboolean(L, found) || !lua_toboolean(L, sector) ||
				!lua_istable(L, sector) || !fieldIsTrue(L, sector, "road_ready")) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "sector house plot has no verified road");
			return 2;
		}
	}
	BootstrapClearState &state = clearState(L);
	double ox = 0, oy = 0, oz = 0;
	readPosition(L, origin, &ox, &oy, &oz);
	const std::string id_text = luaValueString(L, id);
	const std::string key =
			id_text + ":" + numberText(ox) + ":" + numberText(oy) + ":" + numberText(oz);
	auto avoid_it = state.flooded_avoid.find(key);
	if (avoid_it != state.flooded_avoid.end()) {
		callCoreResults(L, "get_us_time", {}, 1);
		const double now = (lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0) / 1000000.0;
		lua_pop(L, 1);
		if (avoid_it->second > now) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "plot is temporarily avoided");
			return 2;
		}
		state.flooded_avoid.erase(avoid_it);
	}
	int first = 0;
	bool water = false;
	std::string error;
	const bool clear =
			inspectPlot(L, api, village, origin, bounds, true, &first, &water, &error);
	if (!clear) {
		lua_pushboolean(L, 0);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	if (!first && !water) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "plot has no clearable obstruction");
		return 2;
	}
	lua_createtable(L, 0, 0);
	const int areas = absoluteIndex(L, -1);
	lua_getfield(L, village, "resource_areas");
	const int village_areas = absoluteIndex(L, -1);
	if (lua_istable(L, village_areas)) {
		for (std::size_t index = 1, count = lua_objlen(L, village_areas); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, village_areas, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			const bool is_area = lua_istable(L, area) &&
								 stringFieldEquals(L, area, "id", "bootstrap_clearance");
			if (is_area) {
				lua_getfield(L, village, "jobs");
				if (lua_istable(L, -1)) {
					const int jobs = absoluteIndex(L, -1);
					for (std::size_t j = 1, jc = lua_objlen(L, jobs); j <= jc; ++j) {
						lua_rawgeti(L, jobs, static_cast<lua_Integer>(j));
						if (lua_istable(L, -1) && stringFieldEquals(L, -1, "area_id",
														  "bootstrap_clearance")) {
							lua_pushboolean(L, 0);
							lua_pushliteral(L, "previous plot cleanup still has jobs");
							return 2;
						}
						lua_pop(L, 1);
					}
				}
			} else {
				rawArrayAppend(L, areas, area);
			}
			lua_settop(L, loop_top);
		}
	}
	lua_getfield(L, api, "MAX_RESOURCE_AREAS");
	double limit = 32;
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		limit = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (static_cast<double>(lua_objlen(L, areas)) >= limit) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "village resource area limit reached");
		return 2;
	}
	double omx = 0, omy = 0, omz = 0;
	readPosition(L, origin, &omx, &omy, &omz);
	lua_createtable(L, 0, 5);
	const int area = absoluteIndex(L, -1);
	lua_pushliteral(L, "bootstrap_clearance");
	lua_setfield(L, area, "id");
	lua_pushliteral(L, "bootstrap_clearance");
	lua_setfield(L, area, "kind");
	lua_getfield(L, village, "setup_actor");
	lua_setfield(L, area, "actor");
	pushPosition(L, omx + min_x - 2, omy + min_y - 1, omz + min_z - 2);
	lua_setfield(L, area, "min");
	pushPosition(L, omx + max_x + 2, omy + max_y + 2, omz + max_z + 2);
	lua_setfield(L, area, "max");
	rawArrayAppend(L, areas, area);
	callApiResults(L, api, "set_resource_areas", {id, areas}, 1);
	const bool reserved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!reserved) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "could not reserve plot clearance area");
		return 2;
	}
	lua_createtable(L, 0, 5);
	const int plan = absoluteIndex(L, -1);
	lua_pushliteral(L, "bootstrap_clearance");
	lua_setfield(L, plan, "area_id");
	callApiResults(L, api, "_copy", {origin}, 1);
	lua_setfield(L, plan, "origin");
	lua_pushvalue(L, template_arg);
	lua_setfield(L, plan, "template");
	callApiResults(L, api, "_copy", {bounds}, 1);
	lua_setfield(L, plan, "bounds");
	lua_pushvalue(L, sector_id);
	lua_setfield(L, plan, "sector_id");
	setBoolField(L, plan, "for_existing_residents",
			lua_type(L, for_existing) == LUA_TBOOLEAN && lua_toboolean(L, for_existing));
	if (!hasCoreFunction(L, "native_village_store_set_village_fields")) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "could not save plot clearance plan");
		return 2;
	}
	lua_createtable(L, 0, 1);
	const int updates = absoluteIndex(L, -1);
	lua_pushvalue(L, plan);
	lua_setfield(L, updates, "bootstrap_clearance");
	callCoreResults(L, "native_village_store_set_village_fields", {id, updates}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "could not save plot clearance plan");
		return 2;
	}
	lua_pushboolean(L, 1);
	return 1;
}

int acceptFeetCallback(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	lua_getfield(L, 2, "name");
	const bool air = lua_type(L, -1) == LUA_TSTRING && stringValue(L, -1) == "air";
	lua_pushboolean(L, air ? 1 : 0);
	return 1;
}

int acceptCandidateCallback(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int payload = lua_upvalueindex(2);
	if (lua_gettop(L) < 1)
		lua_settop(L, 1);
	const int position = 1;
	lua_getfield(L, payload, "old");
	const int old = absoluteIndex(L, -1);
	bool same_as_old = false;
	if (lua_toboolean(L, old) && lua_istable(L, old)) {
		double px = 0, py = 0, pz = 0, ox = 0, oy = 0, oz = 0;
		same_as_old = readPosition(L, position, &px, &py, &pz) &&
					  readPosition(L, old, &ox, &oy, &oz) && px == ox && py == oy &&
					  pz == oz;
	}
	lua_pop(L, 1);
	if (same_as_old) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, payload, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	if (!apiCallTruthy(L, api, "line_to_node_clear", {position, work_pos})) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, payload, "village");
	const int village = absoluteIndex(L, -1);
	lua_getfield(L, payload, "area_id");
	const int area_id = absoluteIndex(L, -1);
	lua_getfield(L, payload, "expected");
	const int expected = absoluteIndex(L, -1);
	callApiResults(L, api, "inspect_resource_site",
			{village, area_id, work_pos, position, expected}, 1);
	bool matches = false;
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		lua_getfield(L, -1, "actor");
		lua_getfield(L, payload, "actor");
		const bool equal = luaValuesEqual(L, -1, -2);
		lua_pop(L, 2);
		matches = equal;
	}
	lua_pushboolean(L, matches ? 1 : 0);
	return 1;
}

int refreshBootstrapStanding(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int travel = 1;
	const int object = 2;
	if (!lua_toboolean(L, travel) || !lua_istable(L, travel)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, travel, "job");
	const int travel_job = absoluteIndex(L, -1);
	if (!lua_istable(L, travel_job) ||
			!stringFieldEquals(L, travel_job, "managed_adapter", "bootstrap_flora")) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, travel_job, "id");
	const int travel_job_id = absoluteIndex(L, -1);
	lua_getfield(L, travel, "village");
	const int travel_village = absoluteIndex(L, -1);
	lua_getfield(L, travel, "resident");
	const int travel_resident = absoluteIndex(L, -1);
	lua_getfield(L, travel, "token");
	const int travel_token = absoluteIndex(L, -1);
	pushCoreFields(L, {"managed_adapter", "harvest_phase", "work_pos", "expected",
							  "resident", "target", "actor", "area_id"});
	const int job_fields = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_job_fields",
			{travel_village, travel_job_id, job_fields}, 1);
	const int job = absoluteIndex(L, -1);
	bool valid = lua_toboolean(L, job) && lua_istable(L, job) &&
				 stringFieldEquals(L, job, "managed_adapter", "bootstrap_flora") &&
				 !truthyField(L, job, "harvest_phase") &&
				 truthyField(L, job, "work_pos") && truthyField(L, job, "expected");
	if (valid && truthyField(L, job, "resident"))
		valid = fieldEqualsField(L, job, "resident", travel, "resident");
	if (valid) {
		lua_getfield(L, job, "id");
		const int job_id = absoluteIndex(L, -1);
		valid = apiCallTruthy(L, api, "has_job_lease",
				{travel_village, travel_resident, job_id, travel_token});
	}
	if (!valid) {
		lua_pushboolean(L, 0);
		return 1;
	}
	bool have_origin = false;
	if (callMethod(L, object, "get_pos", {}, 1))
		have_origin = lua_toboolean(L, -1) != 0;
	if (!have_origin) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int origin = absoluteIndex(L, -1);
	lua_getfield(L, job, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	lua_getfield(L, job, "actor");
	const int job_actor = absoluteIndex(L, -1);
	lua_getfield(L, job, "area_id");
	const int job_area_id = absoluteIndex(L, -1);
	lua_getfield(L, job, "expected");
	const int job_expected = absoluteIndex(L, -1);
	lua_getfield(L, job, "target");
	const int old_target = absoluteIndex(L, -1);
	lua_createtable(L, 0, 7);
	const int payload = absoluteIndex(L, -1);
	if (lua_toboolean(L, old_target))
		lua_pushvalue(L, old_target);
	else
		lua_pushnil(L);
	lua_setfield(L, payload, "old");
	lua_pushvalue(L, work_pos);
	lua_setfield(L, payload, "work_pos");
	lua_pushvalue(L, travel_village);
	lua_setfield(L, payload, "village");
	lua_pushvalue(L, job_area_id);
	lua_setfield(L, payload, "area_id");
	lua_pushvalue(L, job_expected);
	lua_setfield(L, payload, "expected");
	lua_pushvalue(L, job_actor);
	lua_setfield(L, payload, "actor");
	lua_pushcfunction(L, acceptFeetCallback);
	const int feet_cb = absoluteIndex(L, -1);
	lua_pushvalue(L, api);
	lua_pushvalue(L, payload);
	lua_pushcclosure(L, acceptCandidateCallback, 2);
	const int candidate_cb = absoluteIndex(L, -1);
	lua_pushnil(L);
	const int nil_arg = absoluteIndex(L, -1);
	lua_pushnumber(L, 1);
	const int jump = absoluteIndex(L, -1);
	lua_pushnumber(L, 1);
	const int drop = absoluteIndex(L, -1);
	callApiResults(L, api, "find_reachable_standing",
			{origin, work_pos, job_actor, nil_arg, feet_cb, candidate_cb, jump, drop}, 1);
	const int target = absoluteIndex(L, -1);
	if (!lua_toboolean(L, target) || !lua_istable(L, target)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_createtable(L, 0, 1);
	const int update = absoluteIndex(L, -1);
	callApiResults(L, api, "_copy", {target}, 1);
	lua_setfield(L, update, "target");
	lua_getfield(L, job, "id");
	const int job_id = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_set_job_fields",
			{travel_village, job_id, update}, 1);
	const bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stored) {
		lua_pushboolean(L, 0);
		return 1;
	}
	if (apiCallTruthy(L, api, "retarget_work",
				{object, target, travel_village, travel_resident})) {
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_createtable(L, 0, 1);
	const int restore = absoluteIndex(L, -1);
	if (lua_toboolean(L, old_target))
		lua_pushvalue(L, old_target);
	else
		lua_pushnil(L);
	lua_setfield(L, restore, "target");
	callCoreResults(L, "native_village_store_set_job_fields",
			{travel_village, job_id, restore}, 1);
	lua_pushboolean(L, 0);
	return 1;
}

bool inspectFlooded(lua_State *L, int api, int plan)
{
	lua_getfield(L, plan, "origin");
	const int origin = absoluteIndex(L, -1);
	lua_getfield(L, plan, "bounds");
	const int bounds = absoluteIndex(L, -1);
	double min_x = 0, max_x = 0, min_y = 0, max_y = 0, min_z = 0, max_z = 0;
	double ox = 0, oy = 0, oz = 0;
	if (!numberField(L, bounds, "min_x", &min_x) ||
			!numberField(L, bounds, "max_x", &max_x) ||
			!numberField(L, bounds, "min_y", &min_y) ||
			!numberField(L, bounds, "max_y", &max_y) ||
			!numberField(L, bounds, "min_z", &min_z) ||
			!numberField(L, bounds, "max_z", &max_z) ||
			!readPosition(L, origin, &ox, &oy, &oz))
		return false;
	for (double x = min_x; x <= max_x; x += 1.0) {
		for (double y = min_y; y <= max_y; y += 1.0) {
			for (double z = min_z; z <= max_z; z += 1.0) {
				const int loop_top = lua_gettop(L);
				pushPosition(L, ox + x, oy + y, oz + z);
				const int position = absoluteIndex(L, -1);
				bool flooded = false;
				if (apiCallTruthy(L, api, "is_safe_node_position", {position})) {
					callCoreResults(L, "get_node_or_nil", {position}, 1);
					if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
						const std::string name = stringField(L, -1, "name");
						flooded = name == "default:water_source" ||
								  name == "default:water_flowing" ||
								  name == "default:river_water_source" ||
								  name == "default:river_water_flowing";
					}
				}
				lua_settop(L, loop_top);
				if (flooded)
					return true;
			}
		}
	}
	return false;
}

int advanceBootstrapClearance(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_settop(L, 1);
	const int id = 1;
	if (!pushVillageView(L, api, id,
				{"bootstrap_clearance", "boundary", "initial_house_cursor", "jobs",
						"meeting", "pending_house_plot", "projects", "residents",
						"resource_areas", "sector_approach_bounds", "sectors",
						"setup_actor", "stockpile"}) ||
			!lua_toboolean(L, -1) || !lua_istable(L, -1)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int village = absoluteIndex(L, -1);
	lua_getfield(L, village, "bootstrap_clearance");
	const int plan = absoluteIndex(L, -1);
	if (!lua_toboolean(L, plan) || !lua_istable(L, plan)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, plan, "area_id");
	const int plan_area_id = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, plan_area_id}, 1);
	const int area = absoluteIndex(L, -1);
	lua_getfield(L, village, "jobs");
	const int jobs = absoluteIndex(L, -1);
	if (lua_istable(L, jobs)) {
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			const int job = absoluteIndex(L, -1);
			if (lua_istable(L, job) &&
					fieldEqualsField(L, job, "area_id", plan, "area_id")) {
				if (stringFieldEquals(L, job, "kind", "gather") &&
						stringFieldEquals(L, job, "managed_adapter", "bootstrap_flora") &&
						!truthyField(L, job, "harvest_phase") &&
						truthyField(L, job, "expected")) {
					lua_getfield(L, job, "expected");
					const int expected = absoluteIndex(L, -1);
					if (lua_istable(L, expected)) {
						lua_getfield(L, expected, "name");
						const int expected_name = absoluteIndex(L, -1);
						if (lua_type(L, expected_name) == LUA_TSTRING) {
							const std::string drop_name = clearanceDropName(
									L, api, stringValue(L, expected_name));
							lua_pushlstring(L, drop_name.data(), drop_name.size());
							const int drop_index = absoluteIndex(L, -1);
							if (!fieldEqualsValue(L, job, "drop_name", drop_index)) {
								lua_createtable(L, 0, 1);
								const int update = absoluteIndex(L, -1);
								lua_pushvalue(L, drop_index);
								lua_setfield(L, update, "drop_name");
								lua_getfield(L, job, "id");
								const int job_id = absoluteIndex(L, -1);
								callCoreResults(L, "native_village_store_set_job_fields",
										{id, job_id, update}, 0);
							}
						}
					}
				}
				lua_pushboolean(L, 1);
				return 1;
			}
			lua_settop(L, loop_top);
		}
	}
	if (!lua_toboolean(L, area) || !lua_istable(L, area)) {
		lua_getfield(L, village, "setup_actor");
		const int actor = absoluteIndex(L, -1);
		finishClearance(L, api, id, plan, actor);
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_getfield(L, village, "setup_actor");
	const int actor = absoluteIndex(L, -1);
	if (!stringFieldEquals(L, area, "kind", "bootstrap_clearance") ||
			!fieldEqualsField(L, area, "actor", village, "setup_actor")) {
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_getfield(L, plan, "origin");
	const int plan_origin = absoluteIndex(L, -1);
	lua_getfield(L, plan, "bounds");
	const int plan_bounds = absoluteIndex(L, -1);
	int first = 0;
	bool water = false;
	std::string inspect_error;
	const bool clear = inspectPlot(L, api, village, plan_origin, plan_bounds, false,
			&first, &water, &inspect_error);
	if (!clear) {
		const bool flooded = inspectFlooded(L, api, plan);
		if (flooded) {
			callCoreResults(L, "get_us_time", {}, 1);
			const double now =
					(lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0) / 1000000.0;
			lua_pop(L, 1);
			lua_getfield(L, plan, "water_blocked_since");
			const bool has_blocked = lua_toboolean(L, -1) && lua_isnumber(L, -1);
			const double blocked_since = has_blocked ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			if (!has_blocked || now < blocked_since) {
				setNumberField(L, plan, "water_blocked_since", now);
				lua_createtable(L, 0, 1);
				const int update = absoluteIndex(L, -1);
				lua_pushvalue(L, plan);
				lua_setfield(L, update, "bootstrap_clearance");
				callCoreResults(
						L, "native_village_store_set_village_fields", {id, update}, 0);
				lua_pushboolean(L, 1);
				return 1;
			}
			if (now - blocked_since < 60.0) {
				lua_pushboolean(L, 1);
				return 1;
			}
			if (lua_istable(L, jobs)) {
				for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
						++index) {
					lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
					const int job = absoluteIndex(L, -1);
					bool waiting = false;
					if (lua_istable(L, job)) {
						const std::string kind = stringField(L, job, "kind");
						const std::string output = stringField(L, job, "output");
						waiting =
								kind == "clear_water" ||
								(kind == "process" &&
										(output == "freeminer_villagers:absorbent_pad" ||
												output == "bucket:bucket_empty")) ||
								(kind == "cook" &&
										output == "freeminer_villagers:absorbent_pad");
					}
					lua_pop(L, 1);
					if (waiting) {
						lua_pushboolean(L, 1);
						return 1;
					}
				}
			}
			lua_getfield(L, village, "residents");
			if (lua_istable(L, -1)) {
				const int residents = absoluteIndex(L, -1);
				lua_pushnil(L);
				while (lua_next(L, residents) != 0) {
					const int value_top = lua_gettop(L);
					const int resident = absoluteIndex(L, value_top);
					bool carrying = false;
					if (lua_istable(L, resident)) {
						lua_getfield(L, resident, "carried");
						if (!lua_toboolean(L, -1)) {
							lua_pop(L, 1);
							lua_pushliteral(L, "");
						}
						const int carried = absoluteIndex(L, -1);
						if (pushLuaItemStack(L, carried)) {
							const std::string name = luaItemStackName(L, -1);
							carrying = name == "freeminer_villagers:absorbent_pad" ||
									   name == "freeminer_villagers:wet_absorbent_pad" ||
									   name == "bucket:bucket_empty" ||
									   name == "bucket:bucket_water";
						}
					}
					lua_settop(L, value_top - 1);
					if (carrying) {
						lua_pushboolean(L, 1);
						return 1;
					}
				}
			}
			lua_getfield(L, village, "initial_house_cursor");
			const double previous_cursor = lua_toboolean(L, -1) && lua_isnumber(L, -1)
												   ? lua_tonumber(L, -1)
												   : 0.0;
			lua_pop(L, 1);
			if (!hasCoreFunction(L, "native_village_store_set_village_fields")) {
				lua_pushboolean(L, 1);
				return 1;
			}
			lua_createtable(L, 0, 2);
			const int update = absoluteIndex(L, -1);
			setBoolField(L, update, "bootstrap_clearance", false);
			setNumberField(L, update, "initial_house_cursor", previous_cursor + 2.0);
			callCoreResults(
					L, "native_village_store_set_village_fields", {id, update}, 1);
			const bool saved = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!saved) {
				lua_pushboolean(L, 1);
				return 1;
			}
			BootstrapClearState &state = clearState(L);
			double px = 0, py = 0, pz = 0;
			readPosition(L, plan_origin, &px, &py, &pz);
			const std::string id_text = luaValueString(L, id);
			state.flooded_avoid[id_text + ":" + numberText(px) + ":" + numberText(py) +
								":" + numberText(pz)] = now + 300.0;
			lua_createtable(L, 0, 0);
			const int areas = absoluteIndex(L, -1);
			lua_getfield(L, village, "resource_areas");
			if (lua_istable(L, -1)) {
				const int resource_areas = absoluteIndex(L, -1);
				for (std::size_t index = 1, count = lua_objlen(L, resource_areas);
						index <= count; ++index) {
					lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
					if (!(lua_istable(L, -1) &&
								fieldEqualsField(L, -1, "id", plan, "area_id")))
						rawArrayAppend(L, areas, -1);
					lua_pop(L, 1);
				}
			}
			callApiResults(L, api, "set_resource_areas", {id, areas}, 0);
		}
		lua_pushboolean(L, 1);
		return 1;
	}
	if (truthyField(L, plan, "water_blocked_since")) {
		lua_pushnil(L);
		lua_setfield(L, plan, "water_blocked_since");
		lua_createtable(L, 0, 1);
		const int update = absoluteIndex(L, -1);
		lua_pushvalue(L, plan);
		lua_setfield(L, update, "bootstrap_clearance");
		callCoreResults(L, "native_village_store_set_village_fields", {id, update}, 0);
	}
	if (first) {
		lua_getfield(L, first, "pos");
		const int flora_pos = absoluteIndex(L, -1);
		lua_getfield(L, first, "node");
		const int flora_node = absoluteIndex(L, -1);
		lua_getfield(L, area, "actor");
		const int area_actor = absoluteIndex(L, -1);
		callApiResults(L, api, "find_standing", {flora_pos, area_actor}, 1);
		const int standing = absoluteIndex(L, -1);
		if (!lua_toboolean(L, standing)) {
			lua_pushboolean(L, 1);
			return 1;
		}
		if (hasApiFunction(L, api, "is_gather_site_avoided") &&
				apiCallTruthy(L, api, "is_gather_site_avoided", {id, flora_pos})) {
			lua_pushboolean(L, 1);
			return 1;
		}
		lua_getfield(L, area, "id");
		const int area_id = absoluteIndex(L, -1);
		callApiResults(
				L, api, "inspect_resource_site", {id, area_id, flora_pos, standing}, 1);
		const int site = absoluteIndex(L, -1);
		const bool site_ok = lua_toboolean(L, site) && lua_istable(L, site) &&
							 fieldEqualsField(L, site, "name", flora_node, "name") &&
							 fieldEqualsField(L, site, "actor", area, "actor");
		if (!site_ok) {
			lua_pushboolean(L, 1);
			return 1;
		}
		if (lua_istable(L, jobs)) {
			for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
					++index) {
				const int loop_top = lua_gettop(L);
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				const int job = absoluteIndex(L, -1);
				bool near = false;
				if (lua_istable(L, job) && truthyField(L, job, "work_pos")) {
					lua_getfield(L, job, "work_pos");
					const int job_pos = absoluteIndex(L, -1);
					lua_pushnumber(L, 0.01);
					const int radius = absoluteIndex(L, -1);
					near = apiCallTruthy(L, api, "near", {job_pos, flora_pos, radius});
				}
				lua_settop(L, loop_top);
				if (near) {
					lua_pushboolean(L, 1);
					return 1;
				}
			}
		}
		lua_createtable(L, 0, 12);
		const int job = absoluteIndex(L, -1);
		setStringField(L, job, "kind", "gather");
		setStringField(L, job, "role", "builder");
		setNumberField(L, job, "priority", 50);
		callApiResults(L, api, "_copy", {standing}, 1);
		lua_setfield(L, job, "target");
		callApiResults(L, api, "_copy", {flora_pos}, 1);
		lua_setfield(L, job, "work_pos");
		lua_pushvalue(L, area_id);
		lua_setfield(L, job, "area_id");
		lua_createtable(L, 0, 2);
		const int expected = absoluteIndex(L, -1);
		lua_getfield(L, site, "name");
		lua_setfield(L, expected, "name");
		lua_getfield(L, site, "param2");
		lua_setfield(L, expected, "param2");
		lua_setfield(L, job, "expected");
		lua_getfield(L, area, "actor");
		lua_setfield(L, job, "actor");
		setNumberField(L, job, "reach", 1.6);
		setBoolField(L, job, "planned", true);
		lua_getfield(L, site, "name");
		const std::string site_name = luaValueString(L, -1);
		const std::string drop_name = clearanceDropName(L, api, site_name);
		lua_pushlstring(L, drop_name.data(), drop_name.size());
		lua_setfield(L, job, "drop_name");
		setStringField(L, job, "managed_adapter", "bootstrap_flora");
		callCoreResults(L, "native_village_store_append_job", {id, job}, 0);
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_createtable(L, 0, 0);
	const int areas = absoluteIndex(L, -1);
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int resource_areas = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, resource_areas); index <= count;
				++index) {
			lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
			if (!(lua_istable(L, -1) && fieldEqualsField(L, -1, "id", plan, "area_id")))
				rawArrayAppend(L, areas, -1);
			lua_pop(L, 1);
		}
	}
	callApiResults(L, api, "set_resource_areas", {id, areas}, 1);
	const bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (stored)
		finishClearance(L, api, id, plan, actor);
	lua_pushboolean(L, 1);
	return 1;
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_bootstrap_clear_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	g_bootstrap_clear_states[L].flooded_avoid.clear();
	setClosureField(L, api, "is_bootstrap_clearable", isBootstrapClearableApi);
	setClosureField(L, api, "start_bootstrap_clearance", startBootstrapClearance);
	setClosureField(L, api, "refresh_bootstrap_standing", refreshBootstrapStanding);
	setClosureField(L, api, "advance_bootstrap_clearance", advanceBootstrapClearance);
	return 0;
}
