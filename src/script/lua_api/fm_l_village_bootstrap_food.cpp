// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
using namespace FmVillageLua;

constexpr const char *kFieldClearArea = "bootstrap_field_clear";

struct BootstrapFoodState
{
	std::unordered_map<std::string, double> field_water_cursors;
	std::unordered_map<std::string, double> furnace_bind_log_at;
};

std::unordered_map<lua_State *, BootstrapFoodState> g_bootstrap_food_states;

BootstrapFoodState &foodState(lua_State *L)
{
	return g_bootstrap_food_states[L];
}

bool isSiteClearanceError(const std::string &error)
{
	static const std::string kOccupied = "construction clearance is occupied";
	return error == "construction site changed or protected" ||
		   error.compare(0, kOccupied.size(), kOccupied) == 0;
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

int pushFoodVillage(lua_State *L, int api, int id)
{
	return pushVillageView(L, api, id,
			{"alarm", "bootstrap_field_anchor", "bootstrap_field_clearance",
					"bootstrap_field_cursor", "boundary", "id", "jobs", "meeting",
					"projects", "resource_areas", "sector_approach_bounds", "sectors",
					"setup_actor", "stockpile"});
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

const std::vector<std::pair<int, int>> &ringOffsets()
{
	static const std::vector<std::pair<int, int>> offsets = [] {
		std::vector<std::pair<int, int>> result;
		for (int radius = 1; radius <= 16; ++radius) {
			for (int x = -radius; x <= radius; ++x) {
				for (int z = -radius; z <= radius; ++z) {
					if (std::max(std::abs(x), std::abs(z)) == radius)
						result.emplace_back(x, z);
				}
			}
		}
		return result;
	}();
	return offsets;
}

void setStep(lua_State *L, int steps, int index, double pos_x, double pos_y, double pos_z,
		double support_x, double support_y, double support_z, const char *item,
		const char *node_name, double param2)
{
	lua_createtable(L, 0, 5);
	const int step = absoluteIndex(L, -1);
	pushPosition(L, pos_x, pos_y, pos_z);
	lua_setfield(L, step, "pos");
	pushPosition(L, support_x, support_y, support_z);
	lua_setfield(L, step, "support");
	lua_pushstring(L, item);
	lua_setfield(L, step, "item");
	lua_createtable(L, 0, 2);
	const int node = absoluteIndex(L, -1);
	lua_pushstring(L, node_name);
	lua_setfield(L, node, "name");
	setNumberField(L, node, "param2", param2);
	lua_setfield(L, step, "node");
	lua_rawseti(L, steps, index);
}

void registerBootstrapTemplates(lua_State *L, int api)
{
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_items");
	const int items = absoluteIndex(L, -1);
	lua_pushliteral(L, "default:furnace");
	lua_gettable(L, nodes);
	const bool have_furnace_node = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushliteral(L, "default:furnace");
	lua_gettable(L, items);
	const bool have_furnace_item = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (have_furnace_node && have_furnace_item) {
		lua_createtable(L, 0, 3);
		const int def = absoluteIndex(L, -1);
		setNumberField(L, def, "version", 1);
		setStringField(L, def, "title", "Village furnace");
		lua_createtable(L, 1, 0);
		const int steps = absoluteIndex(L, -1);
		setStep(L, steps, 1, 0, 0, 0, 0, -1, 0, "default:furnace", "default:furnace", 0);
		lua_setfield(L, def, "steps");
		lua_pushliteral(L, "bootstrap_furnace");
		const int name = absoluteIndex(L, -1);
		callApiResults(L, api, "register_build_template", {name, def}, 0);
	}
	lua_pushliteral(L, "default:stone");
	lua_gettable(L, items);
	const bool have_stone = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushliteral(L, "default:water_source");
	lua_gettable(L, items);
	const bool have_water = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (have_stone && have_water) {
		lua_createtable(L, 0, 3);
		const int def = absoluteIndex(L, -1);
		setNumberField(L, def, "version", 1);
		setStringField(L, def, "title", "Small irrigation cistern");
		lua_createtable(L, 5, 0);
		const int steps = absoluteIndex(L, -1);
		setStep(L, steps, 1, -1, 0, 0, -1, -1, 0, "default:stone", "default:stone", 0);
		setStep(L, steps, 2, 1, 0, 0, 1, -1, 0, "default:stone", "default:stone", 0);
		setStep(L, steps, 3, 0, 0, -1, 0, -1, -1, "default:stone", "default:stone", 0);
		setStep(L, steps, 4, 0, 0, 0, 0, -1, 0, "default:water_source",
				"default:water_source", 0);
		setStep(L, steps, 5, 0, 0, 1, 0, -1, 1, "default:stone", "default:stone", 0);
		lua_setfield(L, def, "steps");
		lua_pushliteral(L, "bootstrap_cistern");
		const int name = absoluteIndex(L, -1);
		callApiResults(L, api, "register_build_template", {name, def}, 0);
	}
}

int onModsLoadedFood(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	registerBootstrapTemplates(L, api);
	return 0;
}

bool projectTemplateIs(lua_State *L, int project, const char *name)
{
	return lua_istable(L, project) && stringFieldEquals(L, project, "template", name);
}

void planFurnace(lua_State *L, int api, int village)
{
	BootstrapFoodState &state = foodState(L);
	if (truthyField(L, village, "furnace"))
		return;
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	if (lua_istable(L, projects)) {
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, -1);
			if (projectTemplateIs(L, project, "bootstrap_furnace")) {
				if (truthyField(L, project, "complete")) {
					lua_getfield(L, village, "id");
					const int village_id = absoluteIndex(L, -1);
					lua_getfield(L, village, "setup_actor");
					const int actor = absoluteIndex(L, -1);
					lua_getfield(L, project, "origin");
					const int origin = absoluteIndex(L, -1);
					callApiResults(L, api, "set_default_furnace",
							{village_id, origin, actor}, 2);
					const int bind_error = absoluteIndex(L, -1);
					const int ok = absoluteIndex(L, -2);
					if (!lua_toboolean(L, ok)) {
						double now = 0;
						if (hasCoreFunction(L, "get_us_time")) {
							callCoreResults(L, "get_us_time", {}, 1);
							now = (lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0) /
								  1000000.0;
							lua_pop(L, 1);
						}
						const std::string id_text = luaValueString(L, village_id);
						const double log_at = state.furnace_bind_log_at[id_text];
						if (now >= log_at) {
							state.furnace_bind_log_at[id_text] = now + 60.0;
							const std::string reason = luaValueString(L, bind_error);
							const std::string message =
									"[fm_villagers] furnace bind failed village=" +
									id_text + " reason=" + reason;
							lua_pushliteral(L, "warning");
							lua_pushlstring(L, message.data(), message.size());
							callCoreResults(L, "log", {-2, -1}, 0);
							lua_pop(L, 2);
						}
					}
				}
				return;
			}
			lua_settop(L, value_top - 1);
		}
	}
	lua_pushliteral(L, "bootstrap_furnace");
	const int furnace_template = absoluteIndex(L, -1);
	callApiResults(L, api, "get_template_materials", {furnace_template}, 1);
	if (!lua_toboolean(L, -1))
		return;
	lua_pop(L, 1);
	lua_getfield(L, village, "meeting");
	const int meeting = absoluteIndex(L, -1);
	double mx = 0, my = 0, mz = 0;
	readPosition(L, meeting, &mx, &my, &mz);
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	lua_getfield(L, village, "setup_actor");
	const int actor = absoluteIndex(L, -1);
	const int sites[8][2] = {
			{3, 0}, {-3, 0}, {0, 3}, {0, -3}, {3, 3}, {-3, 3}, {3, -3}, {-3, -3}};
	for (const auto &site : sites) {
		const int loop_top = lua_gettop(L);
		pushPosition(L, mx + site[0], my, mz + site[1]);
		const int pos = absoluteIndex(L, -1);
		lua_pushliteral(L, "bootstrap_furnace");
		const int template_name = absoluteIndex(L, -1);
		lua_pushnumber(L, 0);
		const int rotation = absoluteIndex(L, -1);
		callApiResults(L, api, "add_build_project",
				{village_id, template_name, pos, actor, rotation}, 0);
		lua_pushliteral(L, "projects");
		const int field = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_field", {village_id, field}, 1);
		const int stored_projects = absoluteIndex(L, -1);
		if (lua_toboolean(L, stored_projects) && lua_istable(L, stored_projects)) {
			bool incomplete = false;
			lua_pushnil(L);
			while (lua_next(L, stored_projects) != 0) {
				const int value_top = lua_gettop(L);
				if (lua_istable(L, -1) && !truthyField(L, -1, "complete")) {
					incomplete = true;
					lua_settop(L, value_top - 1);
					break;
				}
				lua_settop(L, value_top - 1);
			}
			if (incomplete)
				return;
		}
		lua_settop(L, loop_top);
	}
}

// Returns 1 (true), 0 (false), -1 (nil).
int fieldHasIrrigation(lua_State *L, int api, int village)
{
	BootstrapFoodState &state = foodState(L);
	if (!hasApiFunction(L, api, "default_wheat_irrigation_near"))
		return -1;
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	const std::string id_text = luaValueString(L, village_id);
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int resources = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, resources); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, resources, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			if (!lua_istable(L, area) || !stringFieldEquals(L, area, "kind", "field")) {
				lua_settop(L, loop_top);
				continue;
			}
			lua_getfield(L, area, "id");
			const int area_id = absoluteIndex(L, -1);
			const std::string key = id_text + ":" + luaValueString(L, area_id);
			const double cursor = state.field_water_cursors[key];
			lua_pushlstring(L, key.data(), key.size());
			const int group = absoluteIndex(L, -1);
			lua_createtable(L, 1, 0);
			lua_pushliteral(L, "group:soil");
			lua_rawseti(L, -2, 1);
			const int groups = absoluteIndex(L, -1);
			lua_pushnumber(L, cursor);
			const int cursor_index = absoluteIndex(L, -1);
			lua_pushnumber(L, 64);
			const int budget = absoluteIndex(L, -1);
			(void)group;
			callApiResults(L, api, "survey_resource_area",
					{village_id, area_id, groups, cursor_index, budget}, 1);
			const int survey = absoluteIndex(L, -1);
			if (!lua_toboolean(L, survey) || !lua_istable(L, survey)) {
				state.field_water_cursors[key] = 0;
				return -1;
			}
			lua_getfield(L, survey, "matches");
			const int matches = absoluteIndex(L, -1);
			if (lua_istable(L, matches)) {
				for (std::size_t m = 1, mc = lua_objlen(L, matches); m <= mc; ++m) {
					lua_rawgeti(L, matches, static_cast<lua_Integer>(m));
					const int match = absoluteIndex(L, -1);
					lua_getfield(L, match, "pos");
					const int pos = absoluteIndex(L, -1);
					if (apiCallTruthy(L, api, "default_wheat_irrigation_near", {pos})) {
						state.field_water_cursors[key] = 0;
						return 1;
					}
					lua_pop(L, 2);
				}
			}
			lua_getfield(L, survey, "next_cursor");
			if (lua_toboolean(L, -1)) {
				const double next = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
				state.field_water_cursors[key] = next;
				return -1;
			}
			state.field_water_cursors[key] = 0;
			lua_settop(L, loop_top);
		}
	}
	return 0;
}

bool projectOriginMatches(lua_State *L, int project, double x, double y, double z)
{
	lua_getfield(L, project, "origin");
	const int origin = absoluteIndex(L, -1);
	double ox = 0, oy = 0, oz = 0;
	const bool matches = lua_toboolean(L, origin) &&
						 readPosition(L, origin, &ox, &oy, &oz) && ox == x && oy == y &&
						 oz == z;
	lua_pop(L, 1);
	return matches;
}

int planCistern(lua_State *L, int api, int village)
{
	lua_createtable(L, 0, 0);
	const int fields = absoluteIndex(L, -1);
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int resources = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, resources); index <= count;
				++index) {
			lua_rawgeti(L, resources, static_cast<lua_Integer>(index));
			if (lua_istable(L, -1) && stringFieldEquals(L, -1, "kind", "field"))
				rawArrayAppend(L, fields, -1);
			lua_pop(L, 1);
		}
	}
	const std::size_t field_count = lua_objlen(L, fields);
	int irrigated = 0;
	if (field_count > 0) {
		irrigated = fieldHasIrrigation(L, api, village);
		if (irrigated == 1) {
			lua_pushnil(L);
			lua_pushliteral(L, "registered field has irrigated soil");
			return 2;
		}
		if (irrigated == -1) {
			lua_pushnil(L);
			lua_pushliteral(L, "field irrigation survey is still running");
			return 2;
		}
	}
	lua_getfield(L, village, "projects");
	if (lua_istable(L, -1)) {
		const int projects = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, -1);
			const bool is_cistern = projectTemplateIs(L, project, "bootstrap_cistern");
			if (is_cistern && !truthyField(L, project, "complete")) {
				lua_pushnil(L);
				lua_pushliteral(L, "cistern construction is already queued");
				return 2;
			}
			if (field_count == 0 && is_cistern && truthyField(L, project, "complete")) {
				lua_pushnil(L);
				lua_pushliteral(L, "cistern is complete; field search can continue");
				return 2;
			}
			lua_settop(L, value_top - 1);
		}
	}
	{
		lua_pushliteral(L, "bootstrap_cistern");
		const int template_name = absoluteIndex(L, -1);
		callApiResults(L, api, "get_template_materials", {template_name}, 1);
		const bool have = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!have) {
			lua_pushnil(L);
			lua_pushliteral(L, "cistern template is unavailable");
			return 2;
		}
	}
	// Candidate positions.
	lua_createtable(L, 0, 0);
	const int candidates = absoluteIndex(L, -1);
	if (lua_istable(L, fields)) {
		for (std::size_t index = 1, count = lua_objlen(L, fields); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, fields, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			lua_getfield(L, area, "min");
			const int min = absoluteIndex(L, -1);
			lua_getfield(L, area, "max");
			const int max = absoluteIndex(L, -1);
			double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
			readPosition(L, min, &min_x, &min_y, &min_z);
			readPosition(L, max, &max_x, &max_y, &max_z);
			const double cx = std::floor((min_x + max_x) / 2.0);
			const double cz = std::floor((min_z + max_z) / 2.0);
			const double y = min_y + 1.0;
			const double coords[4][2] = {
					{min_x - 2, cz}, {max_x + 2, cz}, {cx, min_z - 2}, {cx, max_z + 2}};
			for (const auto &coord : coords) {
				pushPosition(L, coord[0], y, coord[1]);
				rawArrayAppend(L, candidates, -1);
				lua_pop(L, 1);
			}
			lua_settop(L, loop_top);
		}
	}
	if (field_count == 0) {
		lua_getfield(L, village, "meeting");
		const int meeting = absoluteIndex(L, -1);
		double mx = 0, my = 0, mz = 0;
		readPosition(L, meeting, &mx, &my, &mz);
		const int offs[8][2] = {
				{8, 0}, {-8, 0}, {0, 8}, {0, -8}, {8, 8}, {-8, 8}, {8, -8}, {-8, -8}};
		for (const auto &off : offs) {
			pushPosition(L, mx + off[0], my, mz + off[1]);
			rawArrayAppend(L, candidates, -1);
			lua_pop(L, 1);
		}
	}
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	lua_getfield(L, village, "setup_actor");
	const int actor = absoluteIndex(L, -1);
	lua_pushliteral(L, "bootstrap_cistern");
	const int template_name = absoluteIndex(L, -1);
	std::string last_error_text;
	bool have_last_error = false;
	if (lua_istable(L, candidates)) {
		for (std::size_t index = 1, count = lua_objlen(L, candidates); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, candidates, static_cast<lua_Integer>(index));
			const int pos = absoluteIndex(L, -1);
			double px = 0, py = 0, pz = 0;
			readPosition(L, pos, &px, &py, &pz);
			bool already_tried = false;
			lua_getfield(L, village, "projects");
			if (lua_istable(L, -1)) {
				const int projects = absoluteIndex(L, -1);
				lua_pushnil(L);
				while (lua_next(L, projects) != 0) {
					const int value_top = lua_gettop(L);
					const int project = absoluteIndex(L, -1);
					if (projectTemplateIs(L, project, "bootstrap_cistern") &&
							projectOriginMatches(L, project, px, py, pz)) {
						already_tried = true;
						lua_settop(L, value_top - 1);
						break;
					}
					lua_settop(L, value_top - 1);
				}
			}
			if (already_tried) {
				lua_settop(L, loop_top);
				continue;
			}
			lua_pushnumber(L, 0);
			const int rotation = absoluteIndex(L, -1);
			callApiResults(L, api, "add_build_project",
					{village_id, template_name, pos, actor, rotation}, 2);
			const int add_error = absoluteIndex(L, -1);
			const int job_id = absoluteIndex(L, -2);
			if (lua_toboolean(L, job_id)) {
				lua_pushvalue(L, job_id);
				return 1;
			}
			have_last_error = lua_toboolean(L, add_error) != 0;
			if (have_last_error)
				last_error_text = luaValueString(L, add_error);
			lua_pushliteral(L, "projects");
			const int field = absoluteIndex(L, -1);
			callCoreResults(L, "native_village_store_field", {village_id, field}, 1);
			const int projects = absoluteIndex(L, -1);
			bool have_matching = false;
			std::string matching_project_id;
			if (lua_toboolean(L, projects) && lua_istable(L, projects)) {
				lua_pushnil(L);
				while (lua_next(L, projects) != 0) {
					const int value_top = lua_gettop(L);
					const int project = absoluteIndex(L, -1);
					if (lua_istable(L, project) && !truthyField(L, project, "complete")) {
						const bool same_stale =
								projectTemplateIs(L, project, "bootstrap_cistern") &&
								projectOriginMatches(L, project, px, py, pz) &&
								!truthyField(L, project, "next_step") &&
								!truthyField(L, project, "repair_scan");
						if (same_stale) {
							lua_getfield(L, project, "id");
							matching_project_id = luaValueString(L, -1);
							lua_pop(L, 1);
							have_matching = true;
							lua_settop(L, value_top - 1);
							break;
						}
						lua_getfield(L, project, "id");
						const std::string project_id = luaValueString(L, -1);
						lua_pop(L, 1);
						lua_pushnil(L);
						const std::string message = "project " + project_id +
													" is already under construction";
						lua_pushlstring(L, message.data(), message.size());
						return 2;
					}
					lua_settop(L, value_top - 1);
				}
			}
			const std::string error_text = lua_toboolean(L, add_error)
												   ? luaValueString(L, add_error)
												   : std::string();
			if (have_matching && !isSiteClearanceError(error_text)) {
				lua_pushnil(L);
				const std::string message = "project " + matching_project_id +
											" is already under construction";
				lua_pushlstring(L, message.data(), message.size());
				return 2;
			}
			if (isSiteClearanceError(error_text) &&
					hasApiFunction(L, api, "start_bootstrap_clearance") &&
					hasApiFunction(L, api, "get_template_bounds")) {
				lua_pushliteral(L, "bootstrap_cistern");
				const int tname = absoluteIndex(L, -1);
				lua_pushnumber(L, 0);
				const int zero = absoluteIndex(L, -1);
				callApiResults(L, api, "get_template_bounds", {tname, zero}, 1);
				const int bounds = absoluteIndex(L, -1);
				if (lua_toboolean(L, bounds)) {
					callApiResults(L, api, "start_bootstrap_clearance",
							{village_id, pos, tname, bounds}, 2);
					const bool started = lua_toboolean(L, -2) != 0;
					if (started) {
						lua_pushnil(L);
						lua_pushliteral(L, "cistern site clearance queued");
						return 2;
					}
				}
			}
			lua_settop(L, loop_top);
		}
	}
	std::string reason = field_count > 0 ? "no clear cistern site beside the field"
										 : "no clear cistern site near the village";
	if (have_last_error)
		reason += ": " + last_error_text;
	lua_pushnil(L);
	lua_pushlstring(L, reason.data(), reason.size());
	return 2;
}

bool projectOriginMatchesPosition(lua_State *L, int project, double x, double y, double z)
{
	lua_getfield(L, project, "origin");
	const int origin = absoluteIndex(L, -1);
	const bool have_origin = lua_toboolean(L, origin) && lua_istable(L, origin);
	bool same = false;
	if (have_origin) {
		double ox = 0, oy = 0, oz = 0;
		same = readPosition(L, origin, &ox, &oy, &oz) && ox == x && oy == y && oz == z;
	}
	lua_pop(L, 1);
	return have_origin && same;
}

void planField(lua_State *L, int api, int village)
{
	lua_getfield(L, village, "resource_areas");
	const int areas = absoluteIndex(L, -1);
	lua_getfield(L, village, "bootstrap_field_clearance");
	const int clear_plan = absoluteIndex(L, -1);
	lua_getfield(L, village, "setup_actor");
	const int actor = absoluteIndex(L, -1);
	if (lua_toboolean(L, clear_plan) && lua_istable(L, clear_plan)) {
		lua_getfield(L, village, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
					++index) {
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				const bool match = lua_istable(L, -1) &&
								   stringFieldEquals(L, -1, "area_id", kFieldClearArea);
				lua_pop(L, 1);
				if (match)
					return;
			}
		}
		lua_getfield(L, clear_plan, "soil");
		const int pos = absoluteIndex(L, -1);
		const bool have_pos = lua_toboolean(L, pos) && lua_istable(L, pos);
		int soil = 0;
		int cover = 0;
		int above = 0;
		if (have_pos) {
			double px = 0, py = 0, pz = 0;
			readPosition(L, pos, &px, &py, &pz);
			pushPosition(L, px, py + 1, pz);
			above = absoluteIndex(L, -1);
			if (apiCallTruthy(L, api, "is_safe_node_position", {pos})) {
				callCoreResults(L, "get_node_or_nil", {pos}, 1);
				soil = absoluteIndex(L, -1);
			}
			if (apiCallTruthy(L, api, "is_safe_node_position", {above})) {
				callCoreResults(L, "get_node_or_nil", {above}, 1);
				cover = absoluteIndex(L, -1);
			}
		}
		const bool have_soil = soil && lua_toboolean(L, soil) && lua_istable(L, soil);
		const bool have_cover = cover && lua_toboolean(L, cover) && lua_istable(L, cover);
		const std::string soil_name = have_soil ? stringField(L, soil, "name") : "";
		const std::string cover_name = have_cover ? stringField(L, cover, "name") : "";
		lua_pushstring(L, kFieldClearArea);
		const int area_id = absoluteIndex(L, -1);
		callApiResults(L, api, "area_for", {village, area_id}, 1);
		const int clear_area = absoluteIndex(L, -1);
		bool soil_ok = have_soil && have_cover && cover_name == "air" &&
					   apiCallTruthy(L, api, "inside_village", {village, pos}) &&
					   isProtected(L, pos, actor) == false && !isProtectedEmpty(L, pos) &&
					   apiCallTruthy(L, api, "default_wheat_irrigation_near", {pos});
		if (soil_ok) {
			lua_pushlstring(L, soil_name.data(), soil_name.size());
			const int soil_key = absoluteIndex(L, -1);
			lua_pushliteral(L, "soil");
			const int group = absoluteIndex(L, -1);
			callCoreResults(L, "get_item_group", {soil_key, group}, 1);
			soil_ok = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 1;
			lua_pop(L, 1);
		}
		if (soil_ok) {
			lua_createtable(L, 0, 0);
			const int next_areas = absoluteIndex(L, -1);
			if (lua_istable(L, areas)) {
				for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count;
						++index) {
					lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
					const int entry = absoluteIndex(L, -1);
					if (!(lua_istable(L, entry) &&
								(stringFieldEquals(L, entry, "id", kFieldClearArea) ||
										stringFieldEquals(
												L, entry, "id", "bootstrap_field"))))
						rawArrayAppend(L, next_areas, entry);
					lua_pop(L, 1);
				}
			}
			double px = 0, py = 0, pz = 0;
			readPosition(L, pos, &px, &py, &pz);
			lua_createtable(L, 0, 5);
			const int new_area = absoluteIndex(L, -1);
			lua_pushliteral(L, "bootstrap_field");
			lua_setfield(L, new_area, "id");
			lua_pushliteral(L, "field");
			lua_setfield(L, new_area, "kind");
			lua_pushvalue(L, actor);
			lua_setfield(L, new_area, "actor");
			pushPosition(L, px - 2, py, pz - 2);
			lua_setfield(L, new_area, "min");
			pushPosition(L, px + 2, py, pz + 2);
			lua_setfield(L, new_area, "max");
			rawArrayAppend(L, next_areas, new_area);
			lua_getfield(L, village, "id");
			const int village_id = absoluteIndex(L, -1);
			callApiResults(L, api, "set_resource_areas", {village_id, next_areas}, 1);
			const bool stored = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (stored) {
				lua_createtable(L, 0, 1);
				const int update = absoluteIndex(L, -1);
				setBoolField(L, update, "bootstrap_field_clearance", false);
				callCoreResults(L, "native_village_store_set_village_fields",
						{village_id, update}, 0);
			}
			return;
		}
		const std::string expected_cover = stringField(L, clear_plan, "cover");
		if (have_soil && have_cover && cover_name == expected_cover &&
				hasApiFunction(L, api, "is_bootstrap_clearable") &&
				apiCallTruthy(L, api, "is_bootstrap_clearable", {cover})) {
			if (!lua_toboolean(L, clear_area) || !lua_istable(L, clear_area)) {
				lua_createtable(L, 0, 0);
				const int restored = absoluteIndex(L, -1);
				if (lua_istable(L, areas)) {
					for (std::size_t index = 1, count = lua_objlen(L, areas);
							index <= count; ++index) {
						lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
						rawArrayAppend(L, restored, -1);
						lua_pop(L, 1);
					}
				}
				lua_createtable(L, 0, 5);
				const int new_area = absoluteIndex(L, -1);
				lua_pushstring(L, kFieldClearArea);
				lua_setfield(L, new_area, "id");
				lua_pushliteral(L, "field_clearance");
				lua_setfield(L, new_area, "kind");
				lua_pushvalue(L, actor);
				lua_setfield(L, new_area, "actor");
				callApiResults(L, api, "_copy", {above}, 1);
				lua_setfield(L, new_area, "min");
				callApiResults(L, api, "_copy", {above}, 1);
				lua_setfield(L, new_area, "max");
				rawArrayAppend(L, restored, new_area);
				lua_getfield(L, village, "id");
				const int village_id = absoluteIndex(L, -1);
				callApiResults(L, api, "set_resource_areas", {village_id, restored}, 1);
				const bool stored = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!stored)
					return;
				lua_pushvalue(L, restored);
				lua_setfield(L, village, "resource_areas");
			}
			callApiResults(L, api, "find_standing", {above, actor}, 1);
			const int standing = absoluteIndex(L, -1);
			int site = 0;
			if (lua_toboolean(L, standing)) {
				lua_getfield(L, village, "id");
				const int village_id = absoluteIndex(L, -1);
				callApiResults(L, api, "inspect_resource_site",
						{village_id, area_id, above, standing}, 1);
				site = absoluteIndex(L, -1);
			}
			if (!lua_toboolean(L, standing) || !site || !lua_toboolean(L, site) ||
					!lua_istable(L, site) ||
					stringField(L, site, "name") != expected_cover ||
					!fieldEqualsField(L, site, "actor", village, "setup_actor"))
				return;
			lua_getfield(L, village, "id");
			const int village_id = absoluteIndex(L, -1);
			lua_createtable(L, 0, 12);
			const int job = absoluteIndex(L, -1);
			setStringField(L, job, "kind", "gather");
			setStringField(L, job, "role", "builder");
			setNumberField(L, job, "priority", 50);
			callApiResults(L, api, "_copy", {standing}, 1);
			lua_setfield(L, job, "target");
			callApiResults(L, api, "_copy", {above}, 1);
			lua_setfield(L, job, "work_pos");
			lua_pushstring(L, kFieldClearArea);
			lua_setfield(L, job, "area_id");
			lua_createtable(L, 0, 2);
			const int expected = absoluteIndex(L, -1);
			lua_getfield(L, site, "name");
			lua_setfield(L, expected, "name");
			lua_getfield(L, site, "param2");
			lua_setfield(L, expected, "param2");
			lua_setfield(L, job, "expected");
			lua_pushvalue(L, actor);
			lua_setfield(L, job, "actor");
			setNumberField(L, job, "reach", 1.6);
			setBoolField(L, job, "planned", true);
			lua_getfield(L, site, "name");
			lua_setfield(L, job, "drop_name");
			setStringField(L, job, "managed_adapter", "field_flora");
			callCoreResults(L, "native_village_store_append_job", {village_id, job}, 0);
		}
		return;
	}
	if (lua_istable(L, areas)) {
		for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count;
				++index) {
			lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
			const bool is_field =
					lua_istable(L, -1) && stringFieldEquals(L, -1, "kind", "field");
			lua_pop(L, 1);
			if (is_field)
				return;
		}
	}
	{
		const std::size_t area_count = lua_istable(L, areas) ? lua_objlen(L, areas) : 0;
		lua_getfield(L, api, "MAX_RESOURCE_AREAS");
		double limit = 32;
		if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
			limit = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (static_cast<double>(area_count) >= limit ||
				!hasApiFunction(L, api, "default_wheat_irrigation_near"))
			return;
	}
	lua_getfield(L, village, "bootstrap_field_cursor");
	long long cursor = 0;
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		cursor = static_cast<long long>(lua_tonumber(L, -1));
	lua_pop(L, 1);
	lua_getfield(L, village, "meeting");
	const int meeting = absoluteIndex(L, -1);
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	int anchor = meeting;
	if (lua_istable(L, projects)) {
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, -1);
			if (lua_istable(L, project) &&
					projectTemplateIs(L, project, "bootstrap_cistern") &&
					truthyField(L, project, "complete") &&
					truthyField(L, project, "origin")) {
				lua_getfield(L, project, "origin");
				anchor = absoluteIndex(L, -1);
				lua_getfield(L, village, "bootstrap_field_anchor");
				lua_getfield(L, project, "id");
				const bool same = luaValuesEqual(L, -1, -2);
				lua_pop(L, 2);
				if (!same) {
					cursor = 0;
					lua_getfield(L, village, "id");
					const int village_id = absoluteIndex(L, -1);
					setNumberField(L, village, "bootstrap_field_cursor", 0);
					lua_getfield(L, project, "id");
					lua_setfield(L, village, "bootstrap_field_anchor");
					lua_createtable(L, 0, 2);
					const int update = absoluteIndex(L, -1);
					setNumberField(L, update, "bootstrap_field_cursor", 0);
					lua_getfield(L, project, "id");
					lua_setfield(L, update, "bootstrap_field_anchor");
					callCoreResults(L, "native_village_store_set_village_fields",
							{village_id, update}, 0);
				}
				break;
			}
			lua_settop(L, value_top - 1);
		}
	}
	double ax = 0, ay = 0, az = 0;
	readPosition(L, anchor, &ax, &ay, &az);
	lua_getfield(L, village, "stockpile");
	const int stockpile = absoluteIndex(L, -1);
	double sx = 0, sy = 0, sz = 0;
	readPosition(L, stockpile, &sx, &sy, &sz);
	const auto &offsets = ringOffsets();
	const long long total = static_cast<long long>(offsets.size()) * 5;
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	for (int step = 0; step < 32; ++step) {
		const long long index = cursor % total;
		const auto &offset = offsets[static_cast<std::size_t>(index / 5)];
		const double px = ax + offset.first;
		const double py = ay - 1.0 + static_cast<double>(index % 5) - 2.0;
		const double pz = az + offset.second;
		cursor = (cursor + 1) % total;
		const double min_x = px - 2, min_z = pz - 2;
		const double max_x = px + 2, max_z = pz + 2;
		const int loop_top = lua_gettop(L);
		pushPosition(L, px, py, pz);
		const int pos = absoluteIndex(L, -1);
		pushPosition(L, px, py + 1.0, pz);
		const int above = absoluteIndex(L, -1);
		int node = 0, air = 0;
		if (apiCallTruthy(L, api, "is_safe_node_position", {pos})) {
			callCoreResults(L, "get_node_or_nil", {pos}, 1);
			node = absoluteIndex(L, -1);
		}
		if (apiCallTruthy(L, api, "is_safe_node_position", {above})) {
			callCoreResults(L, "get_node_or_nil", {above}, 1);
			air = absoluteIndex(L, -1);
		}
		const bool have_node = node && lua_toboolean(L, node) && lua_istable(L, node);
		const bool have_air = air && lua_toboolean(L, air) && lua_istable(L, air);
		bool free = true;
		pushPosition(L, min_x, py, min_z);
		const int minp = absoluteIndex(L, -1);
		pushPosition(L, max_x, py, max_z);
		const int maxp = absoluteIndex(L, -1);
		if (!apiCallTruthy(L, api, "is_safe_node_position", {minp}) ||
				!apiCallTruthy(L, api, "is_safe_node_position", {maxp}) ||
				(sx >= min_x && sx <= max_x && sz >= min_z && sz <= max_z))
			free = false;
		if (free && lua_istable(L, areas)) {
			for (std::size_t i = 1, ac = lua_objlen(L, areas); i <= ac; ++i) {
				lua_rawgeti(L, areas, static_cast<lua_Integer>(i));
				const int area = absoluteIndex(L, -1);
				bool overlap = false;
				if (lua_istable(L, area)) {
					lua_getfield(L, area, "max");
					const int area_max = absoluteIndex(L, -1);
					lua_getfield(L, area, "min");
					const int area_min = absoluteIndex(L, -1);
					double amin_x = 0, amin_y = 0, amin_z = 0;
					double amax_x = 0, amax_y = 0, amax_z = 0;
					const bool valid =
							readPosition(L, area_min, &amin_x, &amin_y, &amin_z) &&
							readPosition(L, area_max, &amax_x, &amax_y, &amax_z);
					lua_pop(L, 2);
					if (valid && amax_x >= min_x && amin_x <= max_x && amax_z >= min_z &&
							amin_z <= max_z && amax_y >= py && amin_y <= py + 1.0) {
						bool stone_soil = false;
						if (stringFieldEquals(L, area, "kind", "stone") && have_node) {
							lua_getfield(L, node, "name");
							const int node_name = absoluteIndex(L, -1);
							lua_pushliteral(L, "soil");
							const int group = absoluteIndex(L, -1);
							callCoreResults(L, "get_item_group", {node_name, group}, 1);
							stone_soil = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 1;
							lua_pop(L, 1);
						}
						overlap = !stone_soil;
					}
				}
				lua_pop(L, 1);
				if (overlap) {
					free = false;
					break;
				}
			}
		}
		if (free && lua_istable(L, projects)) {
			lua_pushnil(L);
			while (lua_next(L, projects) != 0) {
				const int value_top = lua_gettop(L);
				const int project = absoluteIndex(L, -1);
				bool overlap = false;
				if (lua_istable(L, project) &&
						!stringFieldEquals(L, project, "template", "bootstrap_cistern") &&
						truthyField(L, project, "origin")) {
					lua_getfield(L, project, "template");
					const int tpl = absoluteIndex(L, -1);
					lua_getfield(L, project, "rotation");
					if (!lua_toboolean(L, -1)) {
						lua_pop(L, 1);
						lua_pushnumber(L, 0);
					}
					const int rot = absoluteIndex(L, -1);
					lua_getfield(L, project, "template_definition");
					const int tdef = absoluteIndex(L, -1);
					callApiResults(L, api, "get_template_bounds", {tpl, rot, tdef}, 1);
					const int bounds = absoluteIndex(L, -1);
					if (lua_toboolean(L, bounds) && lua_istable(L, bounds)) {
						lua_getfield(L, project, "origin");
						const int origin = absoluteIndex(L, -1);
						double ox = 0, oy = 0, oz = 0;
						readPosition(L, origin, &ox, &oy, &oz);
						const double bmin_x = numberFieldOr(L, bounds, "min_x", 0.0);
						const double bmin_y = numberFieldOr(L, bounds, "min_y", 0.0);
						const double bmin_z = numberFieldOr(L, bounds, "min_z", 0.0);
						const double bmax_x = numberFieldOr(L, bounds, "max_x", 0.0);
						const double bmax_y = numberFieldOr(L, bounds, "max_y", 0.0);
						const double bmax_z = numberFieldOr(L, bounds, "max_z", 0.0);
						overlap = ox + bmax_x >= min_x && ox + bmin_x <= max_x &&
								  oz + bmax_z >= min_z && oz + bmin_z <= max_z &&
								  oy + bmax_y >= py && oy + bmin_y <= py + 1.0;
					}
				}
				lua_settop(L, value_top - 1);
				if (overlap) {
					free = false;
					break;
				}
			}
		}
		const std::string air_name = have_air ? stringField(L, air, "name") : "";
		const std::string node_name = have_node ? stringField(L, node, "name") : "";
		bool clearable_cover = false;
		if (have_air && air_name != "air" &&
				hasApiFunction(L, api, "is_bootstrap_clearable"))
			clearable_cover = apiCallTruthy(L, api, "is_bootstrap_clearable", {air});
		bool soil_ok = false;
		if (have_node) {
			lua_pushlstring(L, node_name.data(), node_name.size());
			const int node_key = absoluteIndex(L, -1);
			lua_pushliteral(L, "soil");
			const int group = absoluteIndex(L, -1);
			callCoreResults(L, "get_item_group", {node_key, group}, 1);
			soil_ok = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 1;
			lua_pop(L, 1);
		}
		const bool candidate_ok =
				free && have_node && have_air && (air_name == "air" || clearable_cover) &&
				soil_ok && apiCallTruthy(L, api, "inside_village", {village, pos}) &&
				!isProtectedEmpty(L, pos) && !isProtected(L, pos, actor) &&
				!isProtectedEmpty(L, above) && !isProtected(L, above, actor) &&
				apiCallTruthy(L, api, "default_wheat_irrigation_near", {pos});
		if (candidate_ok) {
			if (clearable_cover) {
				callApiResults(L, api, "find_standing", {above, actor}, 1);
				const int standing = absoluteIndex(L, -1);
				if (!lua_toboolean(L, standing)) {
					lua_settop(L, loop_top);
					break;
				}
				lua_createtable(L, 0, 5);
				const int new_area = absoluteIndex(L, -1);
				lua_pushstring(L, kFieldClearArea);
				lua_setfield(L, new_area, "id");
				lua_pushliteral(L, "field_clearance");
				lua_setfield(L, new_area, "kind");
				lua_pushvalue(L, actor);
				lua_setfield(L, new_area, "actor");
				callApiResults(L, api, "_copy", {above}, 1);
				lua_setfield(L, new_area, "min");
				callApiResults(L, api, "_copy", {above}, 1);
				lua_setfield(L, new_area, "max");
				lua_createtable(L, 0, 0);
				const int reserved = absoluteIndex(L, -1);
				if (lua_istable(L, areas)) {
					for (std::size_t i = 1, ac = lua_objlen(L, areas); i <= ac; ++i) {
						lua_rawgeti(L, areas, static_cast<lua_Integer>(i));
						rawArrayAppend(L, reserved, -1);
						lua_pop(L, 1);
					}
				}
				rawArrayAppend(L, reserved, new_area);
				callApiResults(L, api, "set_resource_areas", {village_id, reserved}, 1);
				const bool reserved_ok = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!reserved_ok)
					return;
				lua_createtable(L, 0, 3);
				const int clearance = absoluteIndex(L, -1);
				callApiResults(L, api, "_copy", {pos}, 1);
				lua_setfield(L, clearance, "soil");
				lua_pushlstring(L, air_name.data(), air_name.size());
				lua_setfield(L, clearance, "cover");
				lua_pushstring(L, kFieldClearArea);
				lua_setfield(L, clearance, "area_id");
				if (!hasCoreFunction(L, "native_village_store_set_village_fields")) {
					lua_createtable(L, 0, 0);
					const int rollback = absoluteIndex(L, -1);
					for (std::size_t i = 1, rc = lua_objlen(L, reserved); i <= rc; ++i) {
						lua_rawgeti(L, reserved, static_cast<lua_Integer>(i));
						if (!(lua_istable(L, -1) &&
									stringFieldEquals(L, -1, "id", kFieldClearArea)))
							rawArrayAppend(L, rollback, -1);
						lua_pop(L, 1);
					}
					callApiResults(
							L, api, "set_resource_areas", {village_id, rollback}, 0);
					return;
				}
				lua_createtable(L, 0, 1);
				const int update = absoluteIndex(L, -1);
				lua_pushvalue(L, clearance);
				lua_setfield(L, update, "bootstrap_field_clearance");
				callCoreResults(L, "native_village_store_set_village_fields",
						{village_id, update}, 1);
				const bool saved = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!saved) {
					lua_createtable(L, 0, 0);
					const int rollback = absoluteIndex(L, -1);
					for (std::size_t i = 1, rc = lua_objlen(L, reserved); i <= rc; ++i) {
						lua_rawgeti(L, reserved, static_cast<lua_Integer>(i));
						if (!(lua_istable(L, -1) &&
									stringFieldEquals(L, -1, "id", kFieldClearArea)))
							rawArrayAppend(L, rollback, -1);
						lua_pop(L, 1);
					}
					callApiResults(
							L, api, "set_resource_areas", {village_id, rollback}, 0);
					return;
				}
				lua_pushstring(L, kFieldClearArea);
				const int clear_area_id = absoluteIndex(L, -1);
				callApiResults(L, api, "inspect_resource_site",
						{village_id, clear_area_id, above, standing}, 1);
				const int site = absoluteIndex(L, -1);
				if (!lua_toboolean(L, site) || !lua_istable(L, site) ||
						stringField(L, site, "name") != air_name ||
						!fieldEqualsField(L, site, "actor", village, "setup_actor"))
					return;
				lua_createtable(L, 0, 12);
				const int job = absoluteIndex(L, -1);
				setStringField(L, job, "kind", "gather");
				setStringField(L, job, "role", "builder");
				setNumberField(L, job, "priority", 50);
				callApiResults(L, api, "_copy", {standing}, 1);
				lua_setfield(L, job, "target");
				callApiResults(L, api, "_copy", {above}, 1);
				lua_setfield(L, job, "work_pos");
				lua_pushstring(L, kFieldClearArea);
				lua_setfield(L, job, "area_id");
				lua_createtable(L, 0, 2);
				const int expected = absoluteIndex(L, -1);
				lua_getfield(L, site, "name");
				lua_setfield(L, expected, "name");
				lua_getfield(L, site, "param2");
				lua_setfield(L, expected, "param2");
				lua_setfield(L, job, "expected");
				lua_pushvalue(L, actor);
				lua_setfield(L, job, "actor");
				setNumberField(L, job, "reach", 1.6);
				setBoolField(L, job, "planned", true);
				lua_getfield(L, site, "name");
				lua_setfield(L, job, "drop_name");
				setStringField(L, job, "managed_adapter", "field_flora");
				callCoreResults(
						L, "native_village_store_append_job", {village_id, job}, 0);
				return;
			}
			lua_createtable(L, 0, 5);
			const int new_area = absoluteIndex(L, -1);
			lua_pushliteral(L, "bootstrap_field");
			lua_setfield(L, new_area, "id");
			lua_pushliteral(L, "field");
			lua_setfield(L, new_area, "kind");
			lua_pushvalue(L, actor);
			lua_setfield(L, new_area, "actor");
			pushPosition(L, min_x, py, min_z);
			lua_setfield(L, new_area, "min");
			pushPosition(L, max_x, py, max_z);
			lua_setfield(L, new_area, "max");
			if (lua_istable(L, areas)) {
				rawArrayAppend(L, areas, new_area);
				callApiResults(L, api, "set_resource_areas", {village_id, areas}, 0);
			} else {
				lua_createtable(L, 1, 0);
				const int fresh = absoluteIndex(L, -1);
				rawArrayAppend(L, fresh, new_area);
				callApiResults(L, api, "set_resource_areas", {village_id, fresh}, 0);
			}
			return;
		}
		lua_settop(L, loop_top);
	}
	setNumberField(L, village, "bootstrap_field_cursor", static_cast<double>(cursor));
	lua_createtable(L, 0, 1);
	const int update = absoluteIndex(L, -1);
	setNumberField(L, update, "bootstrap_field_cursor", static_cast<double>(cursor));
	callCoreResults(
			L, "native_village_store_set_village_fields", {village_id, update}, 0);
}

int planBootstrapFood(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_settop(L, 1);
	const int id = 1;
	int village = pushFoodVillage(L, api, id);
	if (!lua_toboolean(L, village) || !lua_istable(L, village) ||
			truthyField(L, village, "alarm"))
		return 0;
	lua_getfield(L, village, "setup_actor");
	const bool actor_string = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	if (!actor_string)
		return 0;
	planField(L, api, village);
	village = pushFoodVillage(L, api, id);
	planFurnace(L, api, village);
	village = pushFoodVillage(L, api, id);
	return planCistern(L, api, village);
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_bootstrap_food_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	BootstrapFoodState &state = foodState(L);
	state.field_water_cursors.clear();
	state.furnace_bind_log_at.clear();
	setClosureField(L, api, "plan_bootstrap_food", planBootstrapFood);
	if (hasCoreFunction(L, "register_on_mods_loaded")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_on_mods_loaded");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, api);
			lua_pushcclosure(L, onModsLoadedFood, 1);
			lua_call(L, 1, 0);
		} else {
			lua_pop(L, 1);
		}
	}
	return 0;
}
