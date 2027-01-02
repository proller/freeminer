// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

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

struct SnowCursorState
{
	std::string signature;
	double cursor = 0;
};

struct SnowState
{
	std::vector<std::string> snow_nodes;
	std::vector<std::string> village_ids;
	std::unordered_set<std::string> known_villages;
	std::unordered_map<std::string, SnowCursorState> cursors;
	long long village_cursor = 0;
};

std::unordered_map<lua_State *, SnowState> g_snow_states;

SnowState &snowState(lua_State *L)
{
	return g_snow_states[L];
}

void resetSnowState(SnowState &state)
{
	state.snow_nodes.clear();
	state.village_ids.clear();
	state.known_villages.clear();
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

std::string numberText(double value)
{
	if (std::isfinite(value) && std::floor(value) == value &&
			std::fabs(value) < 9007199254740992.0)
		return std::to_string(static_cast<long long>(value));
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "%.14g", value);
	return std::string(buffer);
}

std::string snowPositionKey(double x, double y, double z)
{
	return numberText(x) + ":" + numberText(y) + ":" + numberText(z);
}

double numberOrZero(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	return lua_isnumber(L, index) ? lua_tonumber(L, index) : 0.0;
}

bool isFreshSnowName(lua_State *L, int name_index)
{
	name_index = absoluteIndex(L, name_index);
	const bool is_default_name =
			lua_type(L, name_index) == LUA_TSTRING &&
			(stringValue(L, name_index) == "default:snow" ||
					stringValue(L, name_index) == "default:snowblock");
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	if (!lua_istable(L, nodes))
		return false;
	lua_pushvalue(L, name_index);
	lua_gettable(L, nodes);
	if (is_default_name)
		return !lua_isnil(L, -1);
	if (!lua_toboolean(L, -1) || !lua_istable(L, -1))
		return false;
	lua_getfield(L, -1, "groups");
	bool fresh = false;
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		lua_getfield(L, -1, "fm_snow_fresh");
		const double layer = numberOrZero(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "snow_layer");
		const double snow = numberOrZero(L, -1);
		lua_pop(L, 1);
		fresh = layer > 0 || snow > 0;
	}
	return fresh;
}

int isFreshSnowNode(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	lua_pushboolean(L, isFreshSnowName(L, 1) ? 1 : 0);
	return 1;
}

void collectSnowNodes(lua_State *L, SnowState &state)
{
	state.snow_nodes.clear();
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	if (lua_istable(L, nodes)) {
		lua_pushnil(L);
		while (lua_next(L, nodes) != 0) {
			const int value_top = lua_gettop(L);
			if (lua_type(L, value_top - 1) == LUA_TSTRING &&
					isFreshSnowName(L, value_top - 1)) {
				state.snow_nodes.push_back(stringValue(L, value_top - 1));
			}
			lua_settop(L, value_top - 1);
		}
	}
	std::sort(state.snow_nodes.begin(), state.snow_nodes.end());
	lua_settop(L, core - 1);
}

bool rememberVillageString(SnowState &state, const std::string &id)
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
		rememberVillageString(snowState(L), stringValue(L, 1));
	return 0;
}

int onModsLoadedSnow(lua_State *L)
{
	collectSnowNodes(L, snowState(L));
	return 0;
}

bool pushSnowNodesArray(lua_State *L, SnowState &state)
{
	lua_createtable(L, static_cast<int>(state.snow_nodes.size()), 0);
	const int array = absoluteIndex(L, -1);
	int index = 1;
	for (const std::string &name : state.snow_nodes) {
		lua_pushlstring(L, name.data(), name.size());
		lua_rawseti(L, array, index++);
	}
	return true;
}

bool playerNearVillage(lua_State *L, int village, int players)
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

SnowCursorState &areaCursor(
		lua_State *L, SnowState &state, const std::string &village_id, int area)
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
	SnowCursorState &cursor = state.cursors[key];
	if (cursor.signature != signature) {
		cursor.signature = signature;
		cursor.cursor = 0;
	}
	return cursor;
}

bool itemGroupPositiveByName(lua_State *L, int name_index, const char *group)
{
	if (!hasCoreFunction(L, "get_item_group"))
		return false;
	lua_pushvalue(L, name_index);
	lua_pushstring(L, group);
	const int group_index = absoluteIndex(L, -1);
	const int name = absoluteIndex(L, -2);
	callCoreResults(L, "get_item_group", {name, group_index}, 1);
	const bool positive = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
	lua_pop(L, 1);
	return positive;
}

bool liquidHazardAt(lua_State *L, int name_index, int def)
{
	(void)def;
	lua_pushvalue(L, name_index);
	lua_getfield(L, def, "liquidtype");
	const bool bad_liquid = lua_toboolean(L, -1) && !(lua_type(L, -1) == LUA_TSTRING &&
															stringValue(L, -1) == "none");
	lua_pop(L, 1);
	if (bad_liquid)
		return true;
	const int name = absoluteIndex(L, -1);
	return itemGroupPositiveByName(L, name, "water") ||
		   itemGroupPositiveByName(L, name, "lava");
}

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool pushStandingPosition(lua_State *L, int api, int work, int actor)
{
	double wx = 0, wy = 0, wz = 0;
	if (!readPosition(L, work, &wx, &wy, &wz))
		return false;
	const double offsets[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	for (const auto &offset : offsets) {
		const int loop_top = lua_gettop(L);
		pushPosition(L, wx + offset[0], wy, wz + offset[1]);
		const int feet = absoluteIndex(L, -1);
		pushPosition(L, wx + offset[0], wy - 1, wz + offset[1]);
		const int floor = absoluteIndex(L, -1);
		pushPosition(L, wx + offset[0], wy + 1, wz + offset[1]);
		const int head = absoluteIndex(L, -1);
		const bool safe = apiCallTruthy(L, api, "is_safe_node_position", {feet}) &&
						  apiCallTruthy(L, api, "is_safe_node_position", {floor}) &&
						  apiCallTruthy(L, api, "is_safe_node_position", {head});
		bool protected_pos = false;
		if (safe) {
			callCoreResults(L, "is_protected", {feet, actor}, 1);
			protected_pos = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!protected_pos) {
				callCoreResults(L, "is_protected", {floor, actor}, 1);
				protected_pos = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
		}
		if (!safe || protected_pos) {
			lua_settop(L, loop_top);
			continue;
		}
		callCoreResults(L, "get_node_or_nil", {feet}, 1);
		const int node_a = absoluteIndex(L, -1);
		callCoreResults(L, "get_node_or_nil", {floor}, 1);
		const int node_b = absoluteIndex(L, -1);
		callCoreResults(L, "get_node_or_nil", {head}, 1);
		const int node_c = absoluteIndex(L, -1);
		const bool have_all = lua_toboolean(L, node_a) && lua_toboolean(L, node_b) &&
							  lua_toboolean(L, node_c) && lua_istable(L, node_a) &&
							  lua_istable(L, node_b) && lua_istable(L, node_c);
		bool valid = have_all;
		if (valid) {
			const std::string name_a = stringField(L, node_a, "name");
			const std::string name_b = stringField(L, node_b, "name");
			const std::string name_c = stringField(L, node_c, "name");
			valid = name_a != "ignore" && name_b != "ignore" && name_c != "ignore";
			if (valid) {
				lua_getglobal(L, "core");
				const int core = absoluteIndex(L, -1);
				lua_getfield(L, core, "registered_nodes");
				const int nodes = absoluteIndex(L, -1);
				lua_pushlstring(L, name_a.data(), name_a.size());
				lua_gettable(L, nodes);
				const int def_a = absoluteIndex(L, -1);
				lua_pushlstring(L, name_b.data(), name_b.size());
				lua_gettable(L, nodes);
				const int def_b = absoluteIndex(L, -1);
				lua_pushlstring(L, name_c.data(), name_c.size());
				lua_gettable(L, nodes);
				const int def_c = absoluteIndex(L, -1);
				valid = lua_toboolean(L, def_a) && lua_toboolean(L, def_b) &&
						lua_toboolean(L, def_c) && lua_istable(L, def_a) &&
						lua_istable(L, def_b) && lua_istable(L, def_c);
				if (valid) {
					const bool walk_a = truthyField(L, def_a, "walkable");
					const bool walk_b = truthyField(L, def_b, "walkable");
					const bool walk_c = truthyField(L, def_c, "walkable");
					valid = !walk_a && walk_b && !walk_c;
					if (valid) {
						lua_pushlstring(L, name_a.data(), name_a.size());
						const int name_a_index = absoluteIndex(L, -1);
						lua_pushlstring(L, name_b.data(), name_b.size());
						const int name_b_index = absoluteIndex(L, -1);
						lua_pushlstring(L, name_c.data(), name_c.size());
						const int name_c_index = absoluteIndex(L, -1);
						valid = !liquidHazardAt(L, name_a_index, def_a) &&
								!liquidHazardAt(L, name_b_index, def_b) &&
								!liquidHazardAt(L, name_c_index, def_c) &&
								numberFieldOr(L, def_b, "damage_per_second", 0.0) <= 0 &&
								numberFieldOr(L, def_a, "damage_per_second", 0.0) <= 0 &&
								numberFieldOr(L, def_c, "damage_per_second", 0.0) <= 0;
						(void)name_b_index;
						(void)name_c_index;
					}
				}
			}
		}
		if (valid)
			valid = apiCallTruthy(L, api, "line_to_node_clear", {feet, work});
		if (valid) {
			lua_pushvalue(L, feet);
			return true;
		}
		lua_settop(L, loop_top);
	}
	return false;
}

bool preservedSnowCandidate(lua_State *L, int village, int pos, const std::string &name)
{
	if (name == "default:snowblock") {
		lua_getfield(L, village, "snow_preserve_all_snowblocks");
		const bool preserve_all = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (preserve_all)
			return true;
	}
	lua_getfield(L, village, "snow_permanent_supports");
	const bool have_table = lua_toboolean(L, -1) && lua_istable(L, -1);
	bool preserved = false;
	if (have_table) {
		double x = 0, y = 0, z = 0;
		if (readPosition(L, pos, &x, &y, &z)) {
			const std::string key = snowPositionKey(x, y, z);
			lua_pushlstring(L, key.data(), key.size());
			lua_gettable(L, -2);
			preserved = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	return preserved;
}

bool preserveSnowSupports(lua_State *L, int api, int village, int matches)
{
	lua_getfield(L, village, "snow_permanent_supports");
	int permanent = 0;
	bool have_table = lua_toboolean(L, -1) && lua_istable(L, -1);
	const bool changed_initial = lua_type(L, -1) != LUA_TTABLE;
	if (have_table) {
		permanent = absoluteIndex(L, -1);
	} else {
		lua_pop(L, 1);
		lua_newtable(L);
		permanent = absoluteIndex(L, -1);
	}
	bool changed = changed_initial;
	lua_pushvalue(L, permanent);
	lua_setfield(L, village, "snow_permanent_supports");
	int count = 0;
	lua_pushnil(L);
	while (lua_next(L, permanent) != 0) {
		++count;
		lua_pop(L, 1);
	}
	if (lua_istable(L, matches)) {
		for (std::size_t index = 1, total = lua_objlen(L, matches); index <= total;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, matches, static_cast<lua_Integer>(index));
			const int match = absoluteIndex(L, -1);
			lua_getfield(L, match, "pos");
			const int pos = absoluteIndex(L, -1);
			double x = 0, y = 0, z = 0;
			if (!readPosition(L, pos, &x, &y, &z)) {
				lua_settop(L, loop_top);
				continue;
			}
			pushPosition(L, x, y - 1, z);
			const int road_pos = absoluteIndex(L, -1);
			bool has_road = false;
			if (apiCallTruthy(L, api, "is_safe_node_position", {road_pos})) {
				callCoreResults(L, "get_node_or_nil", {road_pos}, 1);
				const int road = absoluteIndex(L, -1);
				has_road = lua_toboolean(L, road) && lua_istable(L, road) &&
						   stringFieldEquals(L, road, "name", "default:snowblock");
			}
			if (has_road) {
				const std::string key = snowPositionKey(x, y - 1, z);
				lua_getfield(L, permanent, key.c_str());
				const bool absent = lua_toboolean(L, -1) == 0;
				lua_pop(L, 1);
				if (absent) {
					if (count < 256) {
						setBoolField(L, permanent, key.c_str(), true);
						++count;
					} else {
						setBoolField(L, village, "snow_preserve_all_snowblocks", true);
					}
					changed = true;
				}
			}
			lua_settop(L, loop_top);
		}
	}
	lua_pop(L, 1); // permanent table copy on stack
	if (changed) {
		callApiResults(L, api, "_save", {village}, 1);
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saved)
			return false;
	}
	return true;
}

int planDefaultSnowClear(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village_id = 1;
	if (lua_isnoneornil(L, 2))
		lua_pushnumber(L, 128);
	else
		lua_pushvalue(L, 2);
	const int budget_input = absoluteIndex(L, -1);
	if (lua_type(L, budget_input) != LUA_TNUMBER) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid snow survey budget");
		lua_pushnumber(L, 0);
		return 3;
	}
	double scan_budget = lua_tonumber(L, budget_input);
	if (!std::isfinite(scan_budget) || std::floor(scan_budget) != scan_budget ||
			scan_budget < 1) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid snow survey budget");
		lua_pushnumber(L, 0);
		return 3;
	}
	scan_budget = std::min(scan_budget, 256.0);
	{
		SnowState &state = snowState(L);
		if (state.snow_nodes.empty()) {
			lua_pushnil(L);
			lua_pushliteral(L, "no fresh snow nodes are registered");
			lua_pushnumber(L, 0);
			return 3;
		}
		callApiResults(L, api, "get", {village_id}, 1);
		const int village = absoluteIndex(L, -1);
		if (!lua_toboolean(L, village) || !lua_istable(L, village) ||
				truthyField(L, village, "alarm")) {
			lua_pushnil(L);
			lua_pushliteral(L, "village unavailable");
			lua_pushnumber(L, 0);
			return 3;
		}
		lua_getfield(L, village, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
					++index) {
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				if (lua_istable(L, -1) &&
						stringFieldEquals(L, -1, "managed_adapter", "snow")) {
					lua_pushnil(L);
					lua_pushliteral(L, "snow clearing already queued");
					lua_pushnumber(L, 0);
					return 3;
				}
				lua_pop(L, 1);
			}
		}
		pushSnowNodesArray(L, state);
		const int snow_nodes_array = absoluteIndex(L, -1);
		const std::string village_id_text = luaValueString(L, village_id);
		double examined_total = 0;
		lua_getfield(L, village, "resource_areas");
		if (lua_istable(L, -1)) {
			const int resource_areas = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, resource_areas);
					index <= count; ++index) {
				const int area_loop_top = lua_gettop(L);
				lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
				const int area = absoluteIndex(L, -1);
				if (!lua_istable(L, area) ||
						!stringFieldEquals(L, area, "kind", "road")) {
					lua_settop(L, area_loop_top);
					continue;
				}
				SnowCursorState &cursor = areaCursor(L, state, village_id_text, area);
				lua_getfield(L, area, "id");
				const int area_id = absoluteIndex(L, -1);
				lua_pushnumber(L, cursor.cursor);
				const int cursor_index = absoluteIndex(L, -1);
				lua_pushnumber(L, std::min(32.0, scan_budget - examined_total));
				const int budget_index = absoluteIndex(L, -1);
				callApiResults(L, api, "survey_resource_area",
						{village_id, area_id, snow_nodes_array, cursor_index,
								budget_index},
						2);
				const int survey_err = absoluteIndex(L, -1);
				const int survey = absoluteIndex(L, -2);
				if (!lua_toboolean(L, survey) || !lua_istable(L, survey)) {
					lua_pushnil(L);
					lua_pushvalue(L, survey_err);
					lua_pushnumber(L, examined_total);
					return 3;
				}
				lua_getfield(L, survey, "examined");
				examined_total += lua_toboolean(L, -1) && lua_isnumber(L, -1)
										  ? lua_tonumber(L, -1)
										  : 0.0;
				lua_pop(L, 1);
				lua_getfield(L, survey, "next_cursor");
				cursor.cursor = lua_toboolean(L, -1) && lua_isnumber(L, -1)
										? lua_tonumber(L, -1)
										: 0.0;
				lua_pop(L, 1);
				lua_getfield(L, survey, "matches");
				const int matches = absoluteIndex(L, -1);
				if (!lua_toboolean(L, matches)) {
					lua_pop(L, 1);
					lua_newtable(L);
				}
				const int matches_table = absoluteIndex(L, -1);
				if (!preserveSnowSupports(L, api, village, matches_table)) {
					lua_pushnil(L);
					lua_pushliteral(L, "could not save permanent snow-road supports");
					lua_pushnumber(L, examined_total);
					return 3;
				}
				lua_getfield(L, area, "actor");
				const int area_actor = absoluteIndex(L, -1);
				if (lua_istable(L, matches_table)) {
					for (std::size_t m = 1, mc = lua_objlen(L, matches_table); m <= mc;
							++m) {
						const int match_loop_top = lua_gettop(L);
						lua_rawgeti(L, matches_table, static_cast<lua_Integer>(m));
						const int match = absoluteIndex(L, -1);
						if (!lua_istable(L, match)) {
							lua_settop(L, match_loop_top);
							continue;
						}
						lua_getfield(L, match, "pos");
						const int match_pos = absoluteIndex(L, -1);
						lua_getfield(L, match, "name");
						const int match_name = absoluteIndex(L, -1);
						const std::string name_text = luaValueString(L, match_name);
						if (!preservedSnowCandidate(L, village, match_pos, name_text)) {
							double mx = 0, my = 0, mz = 0;
							readPosition(L, match_pos, &mx, &my, &mz);
							pushPosition(L, mx, my - 1, mz);
							const int road_pos = absoluteIndex(L, -1);
							int road = 0;
							bool has_road = false;
							if (apiCallTruthy(
										L, api, "is_safe_node_position", {road_pos})) {
								callCoreResults(L, "get_node_or_nil", {road_pos}, 1);
								road = absoluteIndex(L, -1);
								has_road = lua_toboolean(L, road) != 0;
							}
							bool have_standing = false;
							if (has_road && apiCallTruthy(L, api, "is_safe_road_surface",
													{road})) {
								have_standing = pushStandingPosition(
										L, api, match_pos, area_actor);
							}
							if (have_standing) {
								const int standing = absoluteIndex(L, -1);
								if (!apiCallTruthy(L, api, "is_gather_site_avoided",
											{village_id, match_pos})) {
									lua_createtable(L, 0, 3);
									const int options = absoluteIndex(L, -1);
									lua_pushliteral(L, "snow");
									lua_setfield(L, options, "adapter");
									lua_pushliteral(L, "farmer");
									lua_setfield(L, options, "role");
									lua_createtable(L, 0, 2);
									const int fields = absoluteIndex(L, -1);
									lua_pushvalue(L, road_pos);
									lua_setfield(L, fields, "road_pos");
									double road_param2 = 0;
									if (has_road && lua_istable(L, road))
										road_param2 =
												numberFieldOr(L, road, "param2", 0.0);
									setNumberField(
											L, fields, "road_expected", road_param2);
									lua_setfield(L, options, "fields");
									lua_pushboolean(L, 1);
									const int planned = absoluteIndex(L, -1);
									callApiResults(L, api, "queue_gather",
											{village_id, area_id, match_pos, standing,
													match_name, planned, match_name,
													options},
											1);
									const int job_id = absoluteIndex(L, -1);
									if (lua_toboolean(L, job_id)) {
										lua_pushvalue(L, job_id);
										lua_pushnil(L);
										lua_pushnumber(L, examined_total);
										return 3;
									}
								}
							}
						}
						lua_settop(L, match_loop_top);
					}
				}
				lua_settop(L, area_loop_top);
				if (examined_total >= scan_budget)
					break;
			}
		}
		lua_pushnil(L);
		lua_pushliteral(L, "no fresh snow on approved roads");
		lua_pushnumber(L, examined_total);
		return 3;
	}
}

int maintainVillageSnow(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	SnowState &state = snowState(L);
	if (state.village_ids.empty())
		return 0;
	callCoreResults(L, "get_connected_players", {}, 1);
	const int players = absoluteIndex(L, -1);
	if (!lua_istable(L, players) || lua_objlen(L, players) == 0)
		return 0;
	const long long visits =
			std::min<long long>(8, static_cast<long long>(state.village_ids.size()));
	double remaining_budget = 128.0;
	for (long long visit = 1; visit <= visits; ++visit) {
		const int loop_top = lua_gettop(L);
		const long long visits_left = visits - visit + 1;
		const double visit_budget =
				std::max(1.0, std::floor(remaining_budget / visits_left));
		state.village_cursor =
				state.village_cursor % static_cast<long long>(state.village_ids.size()) +
				1;
		const std::string &id =
				state.village_ids[static_cast<std::size_t>(state.village_cursor - 1)];
		lua_pushlstring(L, id.data(), id.size());
		const int village_id = absoluteIndex(L, -1);
		callApiResults(L, api, "get", {village_id}, 1);
		const int village = absoluteIndex(L, -1);
		if (lua_toboolean(L, village) && playerNearVillage(L, village, players)) {
			lua_pushnumber(L, visit_budget);
			const int budget = absoluteIndex(L, -1);
			callApiResults(L, api, "plan_default_snow_clear", {village_id, budget}, 0);
		}
		lua_settop(L, loop_top);
		remaining_budget = std::max(0.0, remaining_budget - visit_budget);
		if (remaining_budget == 0)
			break;
	}
	return 0;
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_snow_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	SnowState &state = snowState(L);
	resetSnowState(state);
	lua_pushcfunction(L, isFreshSnowNode);
	lua_setfield(L, api, "is_fresh_snow_node");
	bool has_default = false;
	if (hasCoreFunction(L, "get_modpath")) {
		lua_pushliteral(L, "default");
		const int default_name = absoluteIndex(L, -1);
		callCoreResults(L, "get_modpath", {default_name}, 1);
		has_default = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	if (!has_default)
		return 0;
	setClosureField(L, api, "plan_default_snow_clear", planDefaultSnowClear);
	if (hasCoreFunction(L, "register_on_mods_loaded")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_on_mods_loaded");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushcfunction(L, onModsLoadedSnow);
			lua_call(L, 1, 0);
		} else {
			lua_pop(L, 1);
		}
	} else {
		collectSnowNodes(L, state);
	}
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
									key.compare(0, prefix.size(), prefix) == 0) {
								rememberVillageString(state, key.substr(prefix.size()));
							}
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
		lua_pushcclosure(L, maintainVillageSnow, 1);
		lua_pushnumber(L, 30);
		lua_call(L, 3, 1);
		const bool registered = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!registered)
			return luaL_error(L, "could not register native snow maintenance");
	}
	return 0;
}
