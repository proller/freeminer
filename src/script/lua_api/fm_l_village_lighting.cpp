// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
using namespace FmVillageLua;

constexpr const char *kCeilingTemplate = "gallery_ceiling_light";
constexpr const char *kFloorTemplate = "gallery_floor_light";

struct LightingCursor
{
	std::string signature;
	long long cursor = 0;
};

struct LightingState
{
	bool ceiling_registered = false;
	bool floor_registered = false;
	std::unordered_set<std::string> known_villages;
	std::vector<std::string> village_ids;
	std::unordered_map<std::string, LightingCursor> cursors;
	long long village_cursor = 0;
};

std::unordered_map<lua_State *, LightingState> g_lighting_states;

LightingState &lightState(lua_State *L)
{
	return g_lighting_states[L];
}

void resetLightState(LightingState &state)
{
	state.ceiling_registered = false;
	state.floor_registered = false;
	state.known_villages.clear();
	state.village_ids.clear();
	state.cursors.clear();
	state.village_cursor = 0;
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

int callApiAll(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	api = absoluteIndex(L, api);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	const int call_top = lua_gettop(L);
	const int arg_count = static_cast<int>(arguments.size());
	lua_call(L, arg_count, LUA_MULTRET);
	return lua_gettop(L) - call_top + 1 + arg_count;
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

bool lookupNodeDef(lua_State *L, int node, int *out_def)
{
	if (!lua_toboolean(L, node) || !lua_istable(L, node))
		return false;
	lua_getfield(L, node, "name");
	const int name = absoluteIndex(L, -1);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	lua_pushvalue(L, name);
	lua_gettable(L, nodes);
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		*out_def = absoluteIndex(L, -1);
		return true;
	}
	lua_pop(L, 1);
	return false;
}

bool lookupNodeDefByName(lua_State *L, const std::string &name, int *out_def)
{
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, nodes);
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		*out_def = absoluteIndex(L, -1);
		return true;
	}
	lua_pop(L, 1);
	return false;
}

bool rememberVillageString(LightingState &state, const std::string &id)
{
	if (id.empty() || state.known_villages.count(id))
		return false;
	for (unsigned char c : id) {
		if (!std::isalnum(c) && c != '_' && c != '-')
			return false;
	}
	state.known_villages.insert(id);
	state.village_ids.push_back(id);
	std::sort(state.village_ids.begin(), state.village_ids.end());
	return true;
}

int rememberVillageCallback(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	if (lua_type(L, 1) == LUA_TSTRING)
		rememberVillageString(lightState(L), stringValue(L, 1));
	return 0;
}

bool nearPlayer(lua_State *L, int village, int players)
{
	double mx = 0, my = 0, mz = 0;
	lua_getfield(L, village, "meeting");
	const int meeting = absoluteIndex(L, -1);
	const bool have_meeting = readPosition(L, meeting, &mx, &my, &mz);
	lua_pop(L, 1);
	if (!have_meeting || !lua_istable(L, players))
		return false;
	for (std::size_t index = 1, count = lua_objlen(L, players); index <= count; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, players, static_cast<lua_Integer>(index));
		const int player = absoluteIndex(L, -1);
		bool has_pos = false;
		double px = 0, py = 0, pz = 0;
		if (callMethod(L, player, "get_pos", {}, 1)) {
			has_pos = readPosition(L, -1, &px, &py, &pz);
			lua_pop(L, 1);
		}
		lua_settop(L, loop_top);
		if (has_pos) {
			const double dx = px - mx, dy = py - my, dz = pz - mz;
			if (dx * dx + dz * dz <= 96.0 * 96.0 && std::fabs(dy) <= 48.0)
				return true;
		}
	}
	return false;
}

double nightTargetValue(lua_State *L)
{
	double value = 8.0;
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "settings");
	const int settings = absoluteIndex(L, -1);
	if (lua_toboolean(L, settings)) {
		lua_getfield(L, settings, "get");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, settings);
			lua_pushliteral(L, "fm_village_night_light_target");
			lua_call(L, 2, 1);
			if (lua_isnumber(L, -1))
				value = lua_tonumber(L, -1);
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}
	if (std::floor(value) != value)
		return 8.0;
	return std::max(0.0, std::min(14.0, value));
}

int getVillageNightLightTarget(lua_State *L)
{
	lua_pushnumber(L, nightTargetValue(L));
	return 1;
}

LightingCursor &cursorFor(
		lua_State *L, LightingState &state, const std::string &village_id, int area)
{
	lua_getfield(L, area, "id");
	const std::string area_id = luaValueString(L, -1);
	lua_pop(L, 1);
	const std::string key = village_id + ":" + area_id;
	lua_getfield(L, area, "actor");
	std::string actor = luaValueString(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, area, "min");
	const int min = absoluteIndex(L, -1);
	lua_getfield(L, area, "max");
	const int max = absoluteIndex(L, -1);
	double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
	readPosition(L, min, &min_x, &min_y, &min_z);
	readPosition(L, max, &max_x, &max_y, &max_z);
	lua_pop(L, 2);
	const std::string signature = actor + ":" + numberText(min_x) + ":" +
								  numberText(min_y) + ":" + numberText(min_z) + ":" +
								  numberText(max_x) + ":" + numberText(max_y) + ":" +
								  numberText(max_z);
	LightingCursor &cursor = state.cursors[key];
	if (cursor.signature != signature) {
		cursor.signature = signature;
		cursor.cursor = 0;
	}
	return cursor;
}

bool hasLightProject(lua_State *L, int village, int position)
{
	lua_getfield(L, village, "projects");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int projects = absoluteIndex(L, -1);
	double cx = 0, cy = 0, cz = 0;
	readPosition(L, position, &cx, &cy, &cz);
	bool found = false;
	lua_pushnil(L);
	while (lua_next(L, projects) != 0) {
		const int value_top = lua_gettop(L);
		const int project = absoluteIndex(L, -1);
		if (lua_istable(L, project) &&
				stringFieldEquals(L, project, "template", "road_light")) {
			lua_getfield(L, project, "origin");
			const int origin = absoluteIndex(L, -1);
			double x = 0, y = 0, z = 0;
			found = readPosition(L, origin, &x, &y, &z) && x == cx && y == cy && z == cz;
			lua_pop(L, 1);
		}
		lua_settop(L, value_top - 1);
		if (found)
			break;
	}
	lua_pop(L, 1);
	return found;
}

int perimeterCreateCallback(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int payload = lua_upvalueindex(2);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	lua_getfield(L, 1, "projects");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int projects = absoluteIndex(L, -1);
	lua_pushvalue(L, 2);
	lua_gettable(L, projects);
	const int project = absoluteIndex(L, -1);
	if (!lua_toboolean(L, project) || !lua_istable(L, project)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, payload, "perimeter_area");
	lua_setfield(L, project, "perimeter_area");
	lua_getfield(L, payload, "actor");
	lua_setfield(L, project, "perimeter_owner");
	(void)api;
	return 0;
}

int addTorch(lua_State *L, int api, int village_id, int village, int surface, int actor,
		int perimeter_area)
{
	const double offsets[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	double sx = 0, sy = 0, sz = 0;
	if (!readPosition(L, surface, &sx, &sy, &sz))
		return 1;
	for (const auto &offset : offsets) {
		const int loop_top = lua_gettop(L);
		pushPosition(L, sx + offset[0], sy + 1, sz + offset[1]);
		const int position = absoluteIndex(L, -1);
		pushPosition(L, sx + offset[0], sy, sz + offset[1]);
		const int support = absoluteIndex(L, -1);
		const bool safe = apiCallTruthy(L, api, "is_safe_node_position", {position}) &&
						  apiCallTruthy(L, api, "is_safe_node_position", {support}) &&
						  !isProtected(L, position, actor) &&
						  !isProtected(L, support, actor) &&
						  !hasLightProject(L, village, position);
		if (!safe) {
			lua_settop(L, loop_top);
			continue;
		}
		callCoreResults(L, "get_node_or_nil", {position}, 1);
		const int node = absoluteIndex(L, -1);
		callCoreResults(L, "get_node_or_nil", {support}, 1);
		const int below = absoluteIndex(L, -1);
		const bool have_node = lua_toboolean(L, node) && lua_istable(L, node);
		const bool have_below = lua_toboolean(L, below) && lua_istable(L, below);
		const std::string node_name = have_node ? stringField(L, node, "name") : "";
		const std::string below_name = have_below ? stringField(L, below, "name") : "";
		int node_def = 0;
		int below_def = 0;
		const bool have_node_def = have_node && lookupNodeDef(L, node, &node_def);
		const bool have_below_def = have_below && lookupNodeDef(L, below, &below_def);
		bool liquid_ok = true;
		if (have_below_def) {
			lua_getfield(L, below_def, "liquidtype");
			liquid_ok = !lua_toboolean(L, -1) ||
						(lua_type(L, -1) == LUA_TSTRING && stringValue(L, -1) == "none");
			lua_pop(L, 1);
		}
		const bool valid = have_node && node_name != "ignore" && have_node_def &&
						   truthyField(L, node_def, "buildable_to") && have_below &&
						   below_name != "ignore" && have_below_def &&
						   truthyField(L, below_def, "walkable") &&
						   numberFieldOr(L, below_def, "damage_per_second", 0.0) <= 0 &&
						   liquid_ok && !truthyField(L, below_def, "on_rightclick");
		if (!valid) {
			lua_settop(L, loop_top);
			continue;
		}
		int callback = 0;
		int nil_arg = 0;
		if (perimeter_area) {
			lua_createtable(L, 0, 2);
			const int payload = absoluteIndex(L, -1);
			lua_pushvalue(L, perimeter_area);
			lua_setfield(L, payload, "perimeter_area");
			lua_pushvalue(L, actor);
			lua_setfield(L, payload, "actor");
			lua_pushvalue(L, api);
			lua_pushvalue(L, payload);
			lua_pushcclosure(L, perimeterCreateCallback, 2);
			callback = absoluteIndex(L, -1);
		} else {
			lua_pushnil(L);
			nil_arg = absoluteIndex(L, -1);
		}
		lua_pushliteral(L, "road_light");
		const int template_name = absoluteIndex(L, -1);
		lua_pushnumber(L, 0);
		const int rotation = absoluteIndex(L, -1);
		lua_pushliteral(L, "lighting");
		const int adapter = absoluteIndex(L, -1);
		if (callback) {
			callApiResults(L, api, "add_build_project",
					{village_id, template_name, position, actor, rotation, callback,
							adapter},
					1);
		} else {
			callApiResults(L, api, "add_build_project",
					{village_id, template_name, position, actor, rotation, nil_arg,
							adapter},
					1);
		}
		const int job = absoluteIndex(L, -1);
		if (lua_toboolean(L, job)) {
			lua_pushvalue(L, job);
			return 1;
		}
		lua_settop(L, loop_top);
	}
	return 0;
}

int galleryCreateCallback(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int payload = lua_upvalueindex(2);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int record = 1;
	const int project_id = 2;
	lua_getfield(L, record, "quarry_gallery");
	const int current = absoluteIndex(L, -1);
	lua_getfield(L, record, "projects");
	const int projects = absoluteIndex(L, -1);
	int project = 0;
	if (lua_istable(L, projects)) {
		lua_pushvalue(L, project_id);
		lua_gettable(L, projects);
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			project = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	lua_getfield(L, payload, "area_id");
	const int area_id = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {record, area_id}, 1);
	const int current_area = absoluteIndex(L, -1);
	lua_getfield(L, payload, "plan_id");
	const int plan_id = absoluteIndex(L, -1);
	lua_getfield(L, payload, "plan_actor");
	const int plan_actor = absoluteIndex(L, -1);
	lua_getfield(L, payload, "pos");
	const int pos = absoluteIndex(L, -1);
	bool ok = lua_toboolean(L, current) && lua_istable(L, current) && project &&
			  lua_toboolean(L, current_area) && lua_istable(L, current_area);
	if (ok)
		ok = fieldEqualsField(L, current, "id", payload, "plan_id") &&
			 stringFieldEquals(L, current_area, "kind", "stone") &&
			 fieldEqualsValue(L, current_area, "actor", plan_actor) &&
			 apiCallTruthy(L, api, "in_approved_area", {record, pos, area_id});
	if (!ok) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_pushvalue(L, area_id);
	lua_setfield(L, project, "gallery_area");
	lua_pushvalue(L, plan_id);
	lua_setfield(L, project, "gallery_plan_id");
	lua_pushboolean(L, 1);
	return 1;
}

int queueGalleryTorch(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	const int village_id = 1;
	const int plan = 2;
	const int sample = 3;
	LightingState &state = lightState(L);
	if (!hasApiFunction(L, api, "gallery_plan_return_position")) {
		lua_pushnil(L);
		lua_pushliteral(L, "gallery lighting unavailable");
		return 2;
	}
	const bool have_village = pushVillageView(L, api, village_id,
			{"boundary", "jobs", "meeting", "projects", "resource_areas",
					"sector_approach_bounds", "sectors", "stockpile"});
	const int village = absoluteIndex(L, -1);
	if (!have_village || !lua_toboolean(L, village) || !lua_istable(L, village)) {
		lua_pushnil(L);
		lua_pushliteral(L, "gallery plan unavailable");
		return 2;
	}
	callApiResults(L, api, "gallery_plan_return_position", {village, plan}, 1);
	const bool have_return = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!have_return) {
		lua_pushnil(L);
		lua_pushliteral(L, "gallery plan unavailable");
		return 2;
	}
	lua_getfield(L, plan, "area_id");
	const int plan_area_id = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, plan_area_id}, 1);
	const int area = absoluteIndex(L, -1);
	lua_getfield(L, plan, "actor");
	const int plan_actor = absoluteIndex(L, -1);
	if (!lua_toboolean(L, area) || !lua_istable(L, area) ||
			!stringFieldEquals(L, area, "kind", "stone") ||
			!fieldEqualsField(L, area, "actor", plan, "actor")) {
		lua_pushnil(L);
		lua_pushliteral(L, "approved gallery area changed");
		return 2;
	}
	lua_getfield(L, village, "setup_actor");
	// Torch stock target.
	{
		lua_getglobal(L, "core");
		const int core = absoluteIndex(L, -1);
		lua_getfield(L, core, "registered_items");
		const int items = absoluteIndex(L, -1);
		lua_pushliteral(L, "default:torch");
		lua_gettable(L, items);
		const bool has_torch = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (has_torch) {
			if (!hasCoreFunction(L, "native_village_store_ensure_stock_target")) {
				lua_pushnil(L);
				lua_pushliteral(L, "native village storage unavailable");
				return 2;
			}
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_village_store_ensure_stock_target");
			lua_remove(L, -2);
			lua_pushvalue(L, village_id);
			lua_pushliteral(L, "default:torch");
			lua_pushnumber(L, 1);
			const bool pcall_ok = lua_pcall(L, 3, 2, 0) == 0;
			if (!pcall_ok) {
				lua_pop(L, 1); // error object
				lua_pushnil(L);
				lua_pushliteral(L, "torch stock target could not be saved");
				return 2;
			}
			const int save_error = absoluteIndex(L, -1);
			const int saved = absoluteIndex(L, -2);
			if (!lua_toboolean(L, saved)) {
				lua_pushnil(L);
				if (lua_toboolean(L, save_error))
					lua_pushvalue(L, save_error);
				else
					lua_pushliteral(L, "torch stock target could not be saved");
				return 2;
			}
		}
	}
	callApiResults(L, api, "_position", {sample}, 1);
	const int dark = absoluteIndex(L, -1);
	if (!lua_toboolean(L, dark) || !lua_istable(L, dark)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid dark gallery position");
		return 2;
	}
	double dx = 0, dy = 0, dz = 0;
	readPosition(L, dark, &dx, &dy, &dz);
	double start_x = 0, start_y = 0, start_z = 0, direction_x = 0, direction_z = 0;
	double column = 0;
	lua_getfield(L, plan, "start");
	const int plan_start = absoluteIndex(L, -1);
	readPosition(L, plan_start, &start_x, &start_y, &start_z);
	lua_pop(L, 1);
	numberField(L, plan, "direction_x", &direction_x);
	numberField(L, plan, "direction_z", &direction_z);
	numberField(L, plan, "column", &column);
	const double along = (dx - start_x) * direction_x + (dz - start_z) * direction_z;
	const double cross = (dx - start_x) * direction_z - (dz - start_z) * direction_x;
	if (cross == 0 && along >= 0 && along < column && dy >= start_y + 1 &&
			dy <= start_y + 2) {
		dy = start_y + 2;
		setNumberField(L, dark, "y", dy);
	}
	struct Option
	{
		const char *tpl;
		bool registered;
		int support_offset;
		bool has_foundation;
		int foundation_offset;
	};
	const Option options[2] = {{kCeilingTemplate, state.ceiling_registered, 1, true, -2},
			{kFloorTemplate, state.floor_registered, -1, false, 0}};
	int selected_pos = 0;
	const char *selected_template = nullptr;
	for (int option_index = 0; option_index < 2 && !selected_pos; ++option_index) {
		const Option &option = options[option_index];
		if (!option.registered)
			continue;
		const int loop_top = lua_gettop(L);
		pushPosition(L, dx, dy - (option_index == 1 ? 1.0 : 0.0), dz);
		const int pos = absoluteIndex(L, -1);
		pushPosition(
				L, dx, dy - (option_index == 1 ? 1.0 : 0.0) + option.support_offset, dz);
		const int support = absoluteIndex(L, -1);
		int foundation = support;
		if (option.has_foundation) {
			pushPosition(L, dx,
					dy - (option_index == 1 ? 1.0 : 0.0) + option.foundation_offset, dz);
			foundation = absoluteIndex(L, -1);
		}
		const int checks[3] = {pos, support, foundation};
		bool allowed = true;
		for (int check : checks) {
			if (!apiCallTruthy(L, api, "is_safe_node_position", {check}) ||
					!apiCallTruthy(L, api, "inside_village", {village, check}) ||
					!apiCallTruthy(
							L, api, "in_approved_area", {village, check, plan_area_id}) ||
					isProtected(L, check, plan_actor) || isProtectedEmpty(L, check)) {
				allowed = false;
				break;
			}
		}
		bool option_ok = allowed;
		if (option_ok) {
			const int checks_pos[3] = {pos, support, foundation};
			int node = 0, support_node = 0, foundation_node = 0;
			bool have_node = false, have_support = false, have_foundation = false;
			callCoreResults(L, "get_node_or_nil", {checks_pos[0]}, 1);
			node = absoluteIndex(L, -1);
			have_node = lua_toboolean(L, node) && lua_istable(L, node);
			callCoreResults(L, "get_node_or_nil", {checks_pos[1]}, 1);
			support_node = absoluteIndex(L, -1);
			have_support = lua_toboolean(L, support_node) && lua_istable(L, support_node);
			callCoreResults(L, "get_node_or_nil", {checks_pos[2]}, 1);
			foundation_node = absoluteIndex(L, -1);
			have_foundation =
					lua_toboolean(L, foundation_node) && lua_istable(L, foundation_node);
			int node_def = 0, support_def = 0, foundation_def = 0;
			const bool have_node_def = have_node && lookupNodeDef(L, node, &node_def);
			const bool have_support_def =
					have_support && lookupNodeDef(L, support_node, &support_def);
			const bool have_foundation_def =
					have_foundation && lookupNodeDef(L, foundation_node, &foundation_def);
			option_ok = have_node && !stringFieldEquals(L, node, "name", "ignore") &&
						have_node_def && truthyField(L, node_def, "buildable_to") &&
						have_support_def && have_foundation_def;
			if (option_ok) {
				option_ok = apiCallTruthy(L, api, "is_stable_build_support",
									{support_node, support_def, support}) &&
							apiCallTruthy(L, api, "is_stable_build_support",
									{foundation_node, foundation_def, foundation});
			}
		}
		if (option_ok) {
			lua_pushvalue(L, pos);
			selected_pos = absoluteIndex(L, -1);
			selected_template = option.tpl;
		} else {
			lua_settop(L, loop_top);
		}
	}
	if (!selected_pos || !selected_template) {
		lua_pushnil(L);
		lua_pushliteral(L, "gallery light needs clear space and stable support");
		return 2;
	}
	double px = 0, py = 0, pz = 0;
	readPosition(L, selected_pos, &px, &py, &pz);
	// Existing gallery light project check.
	{
		lua_getfield(L, village, "projects");
		if (lua_istable(L, -1)) {
			const int projects = absoluteIndex(L, -1);
			lua_pushnil(L);
			while (lua_next(L, projects) != 0) {
				const int value_top = lua_gettop(L);
				const int project = absoluteIndex(L, -1);
				const int project_key = absoluteIndex(L, value_top - 1);
				if (lua_istable(L, project)) {
					const bool is_light =
							stringFieldEquals(L, project, "template", kCeilingTemplate) ||
							stringFieldEquals(L, project, "template", kFloorTemplate);
					if (is_light) {
						lua_getfield(L, project, "origin");
						const int origin = absoluteIndex(L, -1);
						double ox = 0, oy = 0, oz = 0;
						const bool same_origin = readPosition(L, origin, &ox, &oy, &oz) &&
												 ox == px && oy == py && oz == pz;
						lua_pop(L, 1);
						if (same_origin &&
								fieldEqualsField(
										L, project, "gallery_area", area, "id") &&
								fieldEqualsField(
										L, project, "gallery_plan_id", plan, "id")) {
							if (truthyField(L, project, "complete")) {
								callApiResults(L, api, "repair_build",
										{village_id, project_key}, 2);
								const int repair_error = absoluteIndex(L, -1);
								const int repaired = absoluteIndex(L, -2);
								if (lua_toboolean(L, repaired))
									lua_pushvalue(L, project_key);
								else
									lua_pushnil(L);
								if (lua_toboolean(L, repair_error))
									lua_pushvalue(L, repair_error);
								else
									lua_pushliteral(L, "gallery light already exists");
								return 2;
							}
							lua_pushnil(L);
							lua_pushliteral(L, "gallery light is already queued");
							return 2;
						}
					}
				}
				lua_settop(L, value_top - 1);
			}
			lua_pop(L, 1);
		}
	}
	// Existing lighting job check.
	{
		lua_getfield(L, village, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
					++index) {
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				if (lua_istable(L, -1) &&
						stringFieldEquals(L, -1, "managed_adapter", "lighting")) {
					lua_pushnil(L);
					lua_pushliteral(L, "another lighting job is in progress");
					return 2;
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	// Project callback payload.
	lua_createtable(L, 0, 4);
	const int payload = absoluteIndex(L, -1);
	lua_getfield(L, area, "id");
	lua_setfield(L, payload, "area_id");
	lua_getfield(L, plan, "id");
	lua_setfield(L, payload, "plan_id");
	lua_pushvalue(L, plan_actor);
	lua_setfield(L, payload, "plan_actor");
	lua_pushvalue(L, selected_pos);
	lua_setfield(L, payload, "pos");
	lua_pushvalue(L, api);
	lua_pushvalue(L, payload);
	lua_pushcclosure(L, galleryCreateCallback, 2);
	const int callback = absoluteIndex(L, -1);
	lua_pushstring(L, selected_template);
	const int template_name = absoluteIndex(L, -1);
	lua_pushnumber(L, 0);
	const int rotation = absoluteIndex(L, -1);
	lua_pushliteral(L, "lighting");
	const int adapter = absoluteIndex(L, -1);
	const int result_count = callApiAll(L, api, "add_build_project",
			{village_id, template_name, selected_pos, plan_actor, rotation, callback,
					adapter});
	return result_count;
}

int planDefaultVillageLighting(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_settop(L, 1);
	const int village_id = 1;
	const double target = nightTargetValue(L);
	if (target == 0) {
		lua_pushnil(L);
		lua_pushliteral(L, "night lighting disabled");
		return 2;
	}
	callApiResults(L, api, "get", {village_id}, 1);
	const int village = absoluteIndex(L, -1);
	if (!lua_toboolean(L, village) || !lua_istable(L, village) ||
			truthyField(L, village, "alarm")) {
		lua_pushnil(L);
		lua_pushliteral(L, "village unavailable");
		return 2;
	}
	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			if (lua_istable(L, -1) &&
					stringFieldEquals(L, -1, "managed_adapter", "lighting")) {
				lua_pushnil(L);
				lua_pushliteral(L, "road light already queued");
				return 2;
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	LightingState &state = lightState(L);
	const std::string village_id_text = luaValueString(L, village_id);
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int resource_areas = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, resource_areas); index <= count;
				++index) {
			const int area_loop_top = lua_gettop(L);
			lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			const bool is_kind = lua_istable(L, area) &&
								 (stringFieldEquals(L, area, "kind", "road") ||
										 stringFieldEquals(L, area, "kind", "square") ||
										 stringFieldEquals(L, area, "kind", "perimeter"));
			if (is_kind) {
				lua_getfield(L, area, "min");
				const int min = absoluteIndex(L, -1);
				lua_getfield(L, area, "max");
				const int max = absoluteIndex(L, -1);
				double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
				readPosition(L, min, &min_x, &min_y, &min_z);
				readPosition(L, max, &max_x, &max_y, &max_z);
				const double size_x = max_x - min_x + 1.0;
				const double size_y = max_y - min_y + 1.0;
				const double size_z = max_z - min_z + 1.0;
				const double volume = size_x * size_y * size_z;
				if (size_x > 0 && size_y > 0 && size_z > 0 && volume <= 8192.0) {
					LightingCursor &cursor = cursorFor(L, state, village_id_text, area);
					const long long sx = static_cast<long long>(size_x);
					const long long sy = static_cast<long long>(size_y);
					const long long volume_int = static_cast<long long>(volume);
					const long long count_cells = std::min<long long>(32, volume_int);
					lua_getfield(L, area, "actor");
					const int area_actor = absoluteIndex(L, -1);
					lua_getfield(L, area, "id");
					const int area_id = absoluteIndex(L, -1);
					const bool is_perimeter =
							stringFieldEquals(L, area, "kind", "perimeter");
					for (long long step = 0; step < count_cells; ++step) {
						const int loop_top = lua_gettop(L);
						const long long cell_index = cursor.cursor % volume_int;
						cursor.cursor = (cursor.cursor + 1) % volume_int;
						const double x = static_cast<double>(cell_index % sx);
						const double y = static_cast<double>((cell_index / sx) % sy);
						const double z = static_cast<double>(cell_index / (sx * sy));
						pushPosition(L, min_x + x, min_y + y, min_z + z);
						const int sample = absoluteIndex(L, -1);
						bool has_surface = false;
						int surface = 0;
						int light_sample = 0;
						if (apiCallTruthy(L, api, "is_safe_node_position", {sample})) {
							if (is_perimeter) {
								callCoreResults(L, "get_node_or_nil", {sample}, 1);
								const int node = absoluteIndex(L, -1);
								bool fence = false;
								if (lua_toboolean(L, node) &&
										apiCallTruthy(
												L, api, "is_safe_road_surface", {node}) &&
										hasCoreFunction(L, "get_item_group")) {
									lua_getfield(L, node, "name");
									const int node_name = absoluteIndex(L, -1);
									lua_pushliteral(L, "fence");
									const int group = absoluteIndex(L, -1);
									callCoreResults(
											L, "get_item_group", {node_name, group}, 1);
									fence = lua_isnumber(L, -1) &&
											lua_tonumber(L, -1) > 0;
									lua_pop(L, 1);
								}
								if (fence) {
									surface = sample;
									has_surface = true;
									pushPosition(
											L, min_x + x, min_y + y + 1.0, min_z + z);
									light_sample = absoluteIndex(L, -1);
								}
							} else {
								pushPosition(L, min_x + x, min_y + y - 1.0, min_z + z);
								const int ground = absoluteIndex(L, -1);
								if (apiCallTruthy(
											L, api, "is_safe_node_position", {ground})) {
									callCoreResults(L, "get_node_or_nil", {ground}, 1);
									const int node = absoluteIndex(L, -1);
									if (lua_toboolean(L, node) &&
											apiCallTruthy(L, api, "is_safe_road_surface",
													{node})) {
										surface = ground;
										has_surface = true;
										light_sample = sample;
									}
								}
							}
						}
						if (has_surface && apiCallTruthy(L, api, "is_safe_node_position",
												   {light_sample})) {
							lua_pushnumber(L, 0);
							const int timeofday = absoluteIndex(L, -1);
							callCoreResults(
									L, "get_node_light", {light_sample, timeofday}, 1);
							const bool dark = lua_type(L, -1) == LUA_TNUMBER &&
											  lua_tonumber(L, -1) < target;
							lua_pop(L, 1);
							if (dark) {
								int perimeter = 0;
								if (is_perimeter)
									perimeter = area_id;
								if (addTorch(L, api, village_id, village, surface,
											area_actor, perimeter) > 0)
									return 1;
							}
						}
						lua_settop(L, loop_top);
					}
				}
			}
			lua_settop(L, area_loop_top);
		}
	}
	// Occupied beds.
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int setup_actor = absoluteIndex(L, -1);
	lua_getfield(L, village, "beds");
	if (lua_istable(L, -1)) {
		const int beds = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, beds) != 0) {
			const int value_top = lua_gettop(L);
			const int bed = absoluteIndex(L, -1);
			if (lua_istable(L, bed) && truthyField(L, bed, "resident")) {
				callApiResults(L, api, "inspect_bed", {village, bed, setup_actor}, 1);
				const bool usable = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (usable) {
					const int loop_top = lua_gettop(L);
					lua_getfield(L, bed, "pos");
					const int pos = absoluteIndex(L, -1);
					double x = 0, y = 0, z = 0;
					if (readPosition(L, pos, &x, &y, &z)) {
						pushPosition(L, x, y + 1.0, z);
						const int sample = absoluteIndex(L, -1);
						bool dark = false;
						if (apiCallTruthy(L, api, "is_safe_node_position", {sample})) {
							lua_pushnumber(L, 0);
							const int timeofday = absoluteIndex(L, -1);
							callCoreResults(L, "get_node_light", {sample, timeofday}, 1);
							dark = lua_type(L, -1) == LUA_TNUMBER &&
								   lua_tonumber(L, -1) < target;
							lua_pop(L, 1);
						}
						if (dark) {
							pushPosition(L, x, y - 1.0, z);
							const int surface = absoluteIndex(L, -1);
							if (addTorch(L, api, village_id, village, surface,
										setup_actor, 0) > 0)
								return 1;
						}
					}
					lua_settop(L, loop_top);
				}
			}
			lua_settop(L, value_top - 1);
		}
	}
	lua_pushnil(L);
	lua_pushliteral(L, "village lighting meets target or no supported site");
	return 2;
}

int maintainVillageLighting(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	LightingState &state = lightState(L);
	if (state.village_ids.empty())
		return 0;
	callCoreResults(L, "get_connected_players", {}, 1);
	const int players = absoluteIndex(L, -1);
	if (!lua_istable(L, players) || lua_objlen(L, players) == 0)
		return 0;
	const long long visits =
			std::min<long long>(8, static_cast<long long>(state.village_ids.size()));
	for (long long visit = 0; visit < visits; ++visit) {
		const int loop_top = lua_gettop(L);
		state.village_cursor =
				state.village_cursor % static_cast<long long>(state.village_ids.size()) +
				1;
		const std::string &id =
				state.village_ids[static_cast<std::size_t>(state.village_cursor - 1)];
		lua_pushlstring(L, id.data(), id.size());
		const int village_id = absoluteIndex(L, -1);
		callApiResults(L, api, "get", {village_id}, 1);
		const int village = absoluteIndex(L, -1);
		if (lua_toboolean(L, village) && nearPlayer(L, village, players))
			callApiResults(L, api, "plan_default_village_lighting", {village_id}, 0);
		lua_settop(L, loop_top);
	}
	return 0;
}

void pushTemplateDefinition(lua_State *L, const char *title, const char *item,
		const char *node_name, double node_param2, double support_y, bool has_foundation)
{
	lua_createtable(L, 0, 3);
	const int def = absoluteIndex(L, -1);
	setNumberField(L, def, "version", 1);
	setStringField(L, def, "title", title);
	lua_createtable(L, 1, 0);
	const int steps = absoluteIndex(L, -1);
	lua_createtable(L, 0, 5);
	const int step = absoluteIndex(L, -1);
	pushPosition(L, 0, 0, 0);
	lua_setfield(L, step, "pos");
	pushPosition(L, 0, support_y, 0);
	lua_setfield(L, step, "support");
	if (has_foundation) {
		pushPosition(L, 0, -2, 0);
		lua_setfield(L, step, "foundation");
	}
	lua_pushstring(L, item);
	lua_setfield(L, step, "item");
	lua_createtable(L, 0, 2);
	const int node = absoluteIndex(L, -1);
	lua_pushstring(L, node_name);
	lua_setfield(L, node, "name");
	setNumberField(L, node, "param2", node_param2);
	lua_setfield(L, step, "node");
	lua_rawseti(L, steps, 1);
	lua_setfield(L, def, "steps");
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_lighting_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	LightingState &state = lightState(L);
	resetLightState(state);
	pushTemplateDefinition(L, "Gallery ceiling torch", "default:torch",
			"default:torch_ceiling", 0, 1, true);
	const int ceiling_def = absoluteIndex(L, -1);
	lua_pushstring(L, kCeilingTemplate);
	const int ceiling_name = absoluteIndex(L, -1);
	callApiResults(L, api, "register_build_template", {ceiling_name, ceiling_def}, 1);
	state.ceiling_registered = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	pushTemplateDefinition(
			L, "Gallery floor torch", "default:torch", "default:torch", 1, -1, false);
	const int floor_def = absoluteIndex(L, -1);
	lua_pushstring(L, kFloorTemplate);
	const int floor_name = absoluteIndex(L, -1);
	callApiResults(L, api, "register_build_template", {floor_name, floor_def}, 1);
	state.floor_registered = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!state.ceiling_registered || !state.floor_registered) {
		lua_pushliteral(L, "warning");
		lua_pushliteral(L, "[fm_villagers] gallery ceiling light template unavailable");
		callCoreResults(L, "log", {-2, -1}, 0);
		lua_pop(L, 2);
	}
	lua_pushcfunction(L, getVillageNightLightTarget);
	lua_setfield(L, api, "get_village_night_light_target");
	setClosureField(L, api, "queue_gallery_torch", queueGalleryTorch);
	setClosureField(L, api, "plan_default_village_lighting", planDefaultVillageLighting);
	// Restore known villages from mod storage.
	if (hasCoreFunction(L, "get_mod_storage")) {
		callCoreResults(L, "get_mod_storage", {}, 1);
		const int storage = absoluteIndex(L, -1);
		if (lua_toboolean(L, storage) && callMethod(L, storage, "to_table", {}, 1)) {
			const int stored = absoluteIndex(L, -1);
			if (lua_istable(L, stored)) {
				lua_getfield(L, stored, "fields");
				if (lua_istable(L, -1)) {
					const int fields = absoluteIndex(L, -1);
					lua_pushnil(L);
					while (lua_next(L, fields) != 0) {
						const int value_top = lua_gettop(L);
						if (lua_type(L, value_top - 1) == LUA_TSTRING) {
							const std::string key = stringValue(L, value_top - 1);
							const std::string prefix = "village:";
							if (key.size() > prefix.size() &&
									key.compare(0, prefix.size(), prefix) == 0)
								rememberVillageString(state, key.substr(prefix.size()));
						}
						lua_settop(L, value_top - 1);
					}
				}
			}
		}
	}
	if (hasApiFunction(L, api, "_register_village_created_callback")) {
		lua_getfield(L, api, "_register_village_created_callback");
		lua_pushcfunction(L, rememberVillageCallback);
		lua_call(L, 1, 0);
	}
	if (hasCoreFunction(L, "register_native_periodic_step")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_native_periodic_step");
		lua_remove(L, -2);
		lua_pushnumber(L, 30);
		lua_pushvalue(L, api);
		lua_pushcclosure(L, maintainVillageLighting, 1);
		lua_pushnumber(L, 30);
		lua_call(L, 3, 1);
		const bool registered = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!registered)
			return luaL_error(L, "could not register native lighting maintenance");
	}
	return 0;
}
