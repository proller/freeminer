// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
using namespace FmVillageLua;

struct Vec3
{
	double x, y, z;
};

struct Box
{
	Vec3 mn;
	Vec3 mx;
};

constexpr int kMaxExpansions = 2;
constexpr int kLowReserveChecks = 3;
constexpr double kExpansionCooldown = 1800.0;
constexpr int kMaxFieldDistance = 16;
constexpr int kCandidatesPerPass = 16;
constexpr int kDirectionCount = 4;
constexpr int kHeightCount = 7;
constexpr int kCandidateCount = kDirectionCount * kHeightCount * kMaxFieldDistance;
const int kDirections[kDirectionCount][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
const double kFieldHeights[kHeightCount] = {0, 1, -1, 2, -2, 3, -3};

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

bool readBox(lua_State *L, int table, Box *box)
{
	table = absoluteIndex(L, table);
	if (!lua_istable(L, table))
		return false;
	lua_getfield(L, table, "min");
	const bool min_valid = readPosition(L, -1, &box->mn.x, &box->mn.y, &box->mn.z);
	lua_getfield(L, table, "max");
	const bool max_valid = readPosition(L, -1, &box->mx.x, &box->mx.y, &box->mx.z);
	lua_pop(L, 2);
	return min_valid && max_valid;
}

bool overlaps(const Box &a, const Box &b, double y_max)
{
	return a.mn.x <= b.mx.x && a.mx.x >= b.mn.x && a.mn.z <= b.mx.z && a.mx.z >= b.mn.z &&
		   b.mn.y <= y_max && b.mx.y >= a.mn.y;
}

Box candidateAt(const Box &source, int dir_x, int dir_z, double distance, double height)
{
	const double width = std::min(2.0, source.mx.x - source.mn.x + 1.0);
	const double depth = std::min(2.0, source.mx.z - source.mn.z + 1.0);
	Box candidate;
	candidate.mn = {source.mn.x, source.mn.y + height, source.mn.z};
	candidate.mx = {
			candidate.mn.x + width - 1.0, candidate.mn.y, candidate.mn.z + depth - 1.0};
	if (dir_x > 0) {
		candidate.mn.x = source.mx.x + distance;
		candidate.mx.x = candidate.mn.x + width - 1.0;
	} else if (dir_x < 0) {
		candidate.mx.x = source.mn.x - distance;
		candidate.mn.x = candidate.mx.x - width + 1.0;
	} else if (dir_z > 0) {
		candidate.mn.z = source.mx.z + distance;
		candidate.mx.z = candidate.mn.z + depth - 1.0;
	} else if (dir_z < 0) {
		candidate.mx.z = source.mn.z - distance;
		candidate.mn.z = candidate.mx.z - depth + 1.0;
	}
	return candidate;
}

std::string luaNumberString(double value)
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
		if (lua_toboolean(L, -1)) {
			return true;
		}
		lua_pop(L, 1);
	}
	callApiResults(L, api, "_load", {id}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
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

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool getItemGroup(lua_State *L, const std::string &name, const char *group, int *result)
{
	if (!hasCoreFunction(L, "get_item_group"))
		return false;
	lua_pushlstring(L, name.data(), name.size());
	const int name_index = absoluteIndex(L, -1);
	lua_pushstring(L, group);
	const int group_index = absoluteIndex(L, -1);
	callCoreResults(L, "get_item_group", {name_index, group_index}, 1);
	*result = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : 0;
	lua_pop(L, 1);
	return true;
}

bool parsePlantStage(const std::string &name, std::string *plant, bool *has_digits)
{
	*has_digits = false;
	plant->clear();
	std::size_t colon = name.find(':');
	if (colon == std::string::npos || colon == 0)
		return false;
	for (std::size_t i = 0; i < colon; ++i) {
		const unsigned char c = static_cast<unsigned char>(name[i]);
		if (!std::isalnum(c) && c != '_' && c != '-')
			return false;
	}
	std::size_t underscore = name.rfind('_');
	if (underscore == std::string::npos || underscore <= colon + 1 ||
			underscore + 1 >= name.size())
		return false;
	for (std::size_t i = colon + 1; i < underscore; ++i) {
		const unsigned char c = static_cast<unsigned char>(name[i]);
		if (!std::isalnum(c) && c != '_' && c != '-')
			return false;
	}
	for (std::size_t i = underscore + 1; i < name.size(); ++i) {
		if (!std::isdigit(static_cast<unsigned char>(name[i])))
			return false;
	}
	*plant = name.substr(colon + 1, underscore - colon - 1);
	*has_digits = true;
	return true;
}

bool occupiedCrop(lua_State *L, const std::string &above_name)
{
	std::string plant;
	bool has_digits = false;
	if (!parsePlantStage(above_name, &plant, &has_digits) || !has_digits)
		return false;
	lua_pushliteral(L, "farming");
	lua_rawget(L, LUA_GLOBALSINDEX);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, "registered_plants");
	bool occupied = false;
	if (lua_istable(L, -1)) {
		lua_pushlstring(L, plant.data(), plant.size());
		lua_gettable(L, -2);
		occupied = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	lua_pop(L, 2);
	return occupied;
}

bool nodeClearable(
		lua_State *L, int api, int above, const std::string &above_name, int cover_def)
{
	if (!lua_toboolean(L, above) || above_name == "air" || !lua_toboolean(L, cover_def))
		return false;
	if (!boolField(L, cover_def, "buildable_to") || boolField(L, cover_def, "walkable"))
		return false;
	int flora = 0;
	getItemGroup(L, above_name, "flora", &flora);
	if (flora <= 0)
		return false;
	if (!hasApiFunction(L, api, "is_bootstrap_clearable"))
		return false;
	return apiCallTruthy(L, api, "is_bootstrap_clearable", {above});
}

bool footprintAvailable(lua_State *L, int api, int village, const Box &candidate,
		const Box &source, int actor)
{
	// Resource area overlap.
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int areas = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count;
				++index) {
			lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
			Box occupied;
			const bool valid = readBox(L, -1, &occupied);
			lua_pop(L, 1);
			if (valid && overlaps(candidate, occupied, candidate.mx.y + 1.0))
				return false;
		}
	}
	lua_pop(L, 1);

	// Project overlap.
	lua_getfield(L, village, "projects");
	if (lua_istable(L, -1)) {
		const int projects = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int entry_top = lua_gettop(L);
			const int project = absoluteIndex(L, -1);
			bool has_origin = false;
			double ox = 0, oy = 0, oz = 0;
			if (lua_istable(L, project)) {
				lua_getfield(L, project, "origin");
				has_origin = lua_toboolean(L, -1) && lua_istable(L, -1);
				if (has_origin)
					readPosition(L, -1, &ox, &oy, &oz);
				lua_pop(L, 1);
			}
			if (has_origin) {
				lua_getfield(L, project, "template");
				const int template_index = absoluteIndex(L, -1);
				lua_getfield(L, project, "rotation");
				if (!lua_toboolean(L, -1)) {
					lua_pop(L, 1);
					lua_pushnumber(L, 0);
				}
				const int rotation = absoluteIndex(L, -1);
				lua_getfield(L, project, "template_definition");
				const int definition = absoluteIndex(L, -1);
				callApiResults(L, api, "get_template_bounds",
						{template_index, rotation, definition}, 1);
				const int bounds = absoluteIndex(L, -1);
				if (lua_toboolean(L, bounds) && lua_istable(L, bounds)) {
					const double min_x = numberFieldOr(L, bounds, "min_x", 0.0);
					const double min_y = numberFieldOr(L, bounds, "min_y", 0.0);
					const double min_z = numberFieldOr(L, bounds, "min_z", 0.0);
					const double max_x = numberFieldOr(L, bounds, "max_x", 0.0);
					const double max_y = numberFieldOr(L, bounds, "max_y", 0.0);
					const double max_z = numberFieldOr(L, bounds, "max_z", 0.0);
					Box project_box{{ox + min_x, oy + min_y, oz + min_z},
							{ox + max_x, oy + max_y, oz + max_z}};
					if (overlaps(candidate, project_box, candidate.mx.y + 1.0)) {
						lua_settop(L, entry_top - 1);
						return false;
					}
				}
			}
			lua_settop(L, entry_top - 1); // remove value, keep key
		}
	}
	lua_pop(L, 1);

	pushPosition(L, source.mn.x, source.mn.y + 1, source.mn.z);
	const int source_position = absoluteIndex(L, -1);
	callApiResults(L, api, "find_standing", {source_position, actor}, 1);
	const int source_standing = absoluteIndex(L, -1);
	const bool have_standing = lua_toboolean(L, source_standing) != 0;
	const bool batch_paths = hasCoreFunction(L, "native_mob_has_ground_paths");
	const bool single_path = hasCoreFunction(L, "native_mob_has_ground_path");
	if (!have_standing || (!batch_paths && !single_path))
		return false;

	lua_createtable(L, 0, 0);
	const int path_targets = absoluteIndex(L, -1);
	for (double x = candidate.mn.x; x <= candidate.mx.x; x += 1.0) {
		for (double z = candidate.mn.z; z <= candidate.mx.z; z += 1.0) {
			pushPosition(L, x, candidate.mn.y, z);
			const int soil = absoluteIndex(L, -1);
			pushPosition(L, x, candidate.mn.y + 1.0, z);
			const int crop = absoluteIndex(L, -1);
			const bool safe = apiCallTruthy(L, api, "is_safe_node_position", {soil}) &&
							  apiCallTruthy(L, api, "is_safe_node_position", {crop}) &&
							  apiCallTruthy(L, api, "inside_village", {village, soil}) &&
							  apiCallTruthy(L, api, "inside_village", {village, crop});
			if (!safe)
				return false;
			callCoreResults(L, "get_node_or_nil", {soil}, 1);
			const int node = absoluteIndex(L, -1);
			const bool have_node = lua_toboolean(L, node) != 0;
			const std::string node_name = have_node ? stringField(L, node, "name") : "";
			callCoreResults(L, "get_node_or_nil", {crop}, 1);
			const int above = absoluteIndex(L, -1);
			const bool have_above = lua_toboolean(L, above) != 0;
			const std::string above_name =
					have_above ? stringField(L, above, "name") : "";
			int cover_def = 0;
			bool have_cover = false;
			if (have_above) {
				lua_getglobal(L, "core");
				lua_getfield(L, -1, "registered_nodes");
				if (lua_istable(L, -1)) {
					lua_pushlstring(L, above_name.data(), above_name.size());
					lua_gettable(L, -2);
					if (lua_toboolean(L, -1)) {
						cover_def = absoluteIndex(L, -1);
						have_cover = true;
					} else {
						lua_pop(L, 1);
					}
				} else {
					lua_pop(L, 1);
				}
			}
			const bool occupied = have_above && occupiedCrop(L, above_name);
			const bool clearable = !occupied && have_above && above_name != "air" &&
								   have_cover &&
								   nodeClearable(L, api, above, above_name, cover_def);
			int soil_group = 0;
			const bool have_node_group =
					have_node && getItemGroup(L, node_name, "soil", &soil_group);
			bool valid = have_node && node_name != "ignore" && have_above &&
						 (above_name == "air" || clearable) && have_node_group &&
						 soil_group > 0 && !isProtected(L, soil, actor) &&
						 !isProtectedEmpty(L, soil) && !isProtected(L, crop, actor) &&
						 !isProtectedEmpty(L, crop);
			if (valid)
				valid = apiCallTruthy(L, api, "default_wheat_irrigation_near", {soil});
			if (valid) {
				lua_pushliteral(L, "farming:seed_wheat");
				const int seed_index = absoluteIndex(L, -1);
				valid = apiCallTruthy(
						L, api, "is_default_crop_climate_suitable", {seed_index, crop});
			}
			if (!valid)
				return false;
			callApiResults(L, api, "find_standing", {soil, actor}, 1);
			const int standing = absoluteIndex(L, -1);
			if (!lua_toboolean(L, standing))
				return false;
			bool line_ok = apiCallTruthy(L, api, "line_to_node_clear", {standing, soil});
			if (!line_ok) {
				line_ok = clearable &&
						  apiCallTruthy(L, api, "line_to_node_clear", {standing, crop});
			}
			if (!line_ok)
				return false;
			rawArrayAppend(L, path_targets, standing);
		}
	}

	const std::size_t total_targets = lua_objlen(L, path_targets);
	std::size_t first_pending = 1;
	if (batch_paths) {
		while (first_pending <= total_targets) {
			const std::size_t last = std::min(total_targets, first_pending + 15);
			lua_createtable(L, static_cast<int>(last - first_pending + 1), 0);
			const int batch = absoluteIndex(L, -1);
			int batch_index = 1;
			for (std::size_t index = first_pending; index <= last; ++index) {
				lua_rawgeti(L, path_targets, static_cast<lua_Integer>(index));
				lua_rawseti(L, batch, batch_index++);
			}
			pushCoreFunction(L, "native_mob_has_ground_paths");
			lua_pushvalue(L, source_standing);
			lua_pushvalue(L, batch);
			lua_pushnumber(L, 1);
			lua_pushnumber(L, 2);
			const bool pcall_ok = lua_pcall(L, 4, 1, 0) == 0;
			bool routes_valid = pcall_ok;
			if (pcall_ok) {
				const int routes = absoluteIndex(L, -1);
				routes_valid = lua_istable(L, routes) &&
							   lua_objlen(L, routes) == lua_objlen(L, batch);
				if (routes_valid) {
					for (std::size_t index = 1, count = lua_objlen(L, routes);
							index <= count; ++index) {
						lua_rawgeti(L, routes, static_cast<lua_Integer>(index));
						if (lua_type(L, -1) != LUA_TBOOLEAN) {
							routes_valid = false;
							lua_pop(L, 1);
							break;
						}
						const bool reachable = lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
						if (!reachable)
							return false;
					}
				}
				lua_pop(L, 1); // routes
			} else {
				lua_pop(L, 1); // error object
			}
			lua_pop(L, 1); // batch
			if (!routes_valid)
				break;
			first_pending = last + 1;
		}
	}
	if (first_pending > total_targets)
		return true;
	if (!single_path)
		return false;
	for (std::size_t index = first_pending; index <= total_targets; ++index) {
		lua_rawgeti(L, path_targets, static_cast<lua_Integer>(index));
		const int target = absoluteIndex(L, -1);
		callCoreResults(
				L, "native_mob_has_ground_path", {source_standing, target, 1, 2}, 1);
		const bool reachable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!reachable)
			return false;
	}
	return true;
}

int designateFoodFieldImpl(
		lua_State *L, int api, int village_id, int source_id, int observed_at)
{
	if (!pushVillageView(L, api, village_id,
				{"boundary", "field_expansion_cursor", "field_expansions", "meeting",
						"next_field_expansion", "projects", "resource_areas",
						"sector_approach_bounds", "sectors", "setup_actor",
						"stockpile"})) {
		lua_pushnil(L);
		lua_pushliteral(L, "no authorized source field for expansion");
		return 2;
	}
	const int village = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, source_id}, 1);
	const int source = absoluteIndex(L, -1);
	bool source_ok = lua_toboolean(L, source) && lua_istable(L, source);
	Box source_box{};
	if (source_ok) {
		source_ok = stringFieldEquals(L, source, "kind", "field") &&
					fieldEqualsField(L, source, "actor", village, "setup_actor") &&
					fieldEqualsValue(L, source, "id", source_id);
	}
	if (source_ok) {
		lua_getfield(L, village, "resource_areas");
		const std::size_t area_count = lua_istable(L, -1) ? lua_objlen(L, -1) : 0;
		lua_pop(L, 1);
		double limit = 32;
		lua_getfield(L, api, "MAX_RESOURCE_AREAS");
		if (lua_isnumber(L, -1))
			limit = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, village, "setup_actor");
		const bool actor_ok = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
		lua_pop(L, 1);
		source_ok = actor_ok && hasApiFunction(L, api, "default_wheat_irrigation_near") &&
					hasApiFunction(L, api, "is_default_crop_climate_suitable") &&
					hasApiFunction(L, api, "find_standing") &&
					static_cast<double>(area_count) < limit &&
					readBox(L, source, &source_box);
	}
	if (!source_ok) {
		lua_pushnil(L);
		lua_pushliteral(L, "no authorized source field for expansion");
		return 2;
	}
	// Expansion count.
	std::size_t expansion_count = 0;
	lua_getfield(L, village, "field_expansions");
	if (lua_istable(L, -1)) {
		const int expansions = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, expansions) != 0) {
			++expansion_count;
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	if (expansion_count >= static_cast<std::size_t>(kMaxExpansions)) {
		lua_pushnil(L);
		lua_pushliteral(L, "additional field limit reached");
		return 2;
	}
	lua_getfield(L, village, "resource_areas");
	const std::size_t resource_area_count = lua_istable(L, -1) ? lua_objlen(L, -1) : 0;
	lua_pop(L, 1);
	double limit = 32;
	lua_getfield(L, api, "MAX_RESOURCE_AREAS");
	if (lua_isnumber(L, -1))
		limit = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (static_cast<double>(resource_area_count) >= limit) {
		lua_pushnil(L);
		lua_pushliteral(L, "resource area limit reached");
		return 2;
	}
	double cursor_value = 0;
	lua_getfield(L, village, "field_expansion_cursor");
	if (lua_isnumber(L, -1))
		cursor_value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	long long cursor = 0;
	if (std::isfinite(cursor_value) && std::floor(cursor_value) == cursor_value &&
			cursor_value >= 0 && cursor_value < kCandidateCount)
		cursor = static_cast<long long>(cursor_value);
	lua_getfield(L, source, "actor");
	const int actor = absoluteIndex(L, -1);
	for (int pass = 0; pass < kCandidatesPerPass; ++pass) {
		const double distance = std::floor(static_cast<double>(cursor) /
										   (kDirectionCount * kHeightCount)) +
								1.0;
		const int height_slot =
				static_cast<int>((cursor / kDirectionCount) % kHeightCount);
		const int direction_slot = static_cast<int>(cursor % kDirectionCount);
		const Box candidate = candidateAt(source_box, kDirections[direction_slot][0],
				kDirections[direction_slot][1], distance, kFieldHeights[height_slot]);
		cursor = (cursor + 1) % kCandidateCount;
		pushPosition(L, candidate.mn.x, candidate.mn.y, candidate.mn.z);
		const int min_pos = absoluteIndex(L, -1);
		const bool min_inside =
				apiCallTruthy(L, api, "inside_village", {village, min_pos});
		pushPosition(L, candidate.mx.x, candidate.mx.y, candidate.mx.z);
		const int max_pos = absoluteIndex(L, -1);
		const bool max_inside =
				apiCallTruthy(L, api, "inside_village", {village, max_pos});
		if (!min_inside || !max_inside)
			continue;
		if (!footprintAvailable(L, api, village, candidate, source_box, actor))
			continue;
		double sequence = 1;
		lua_getfield(L, village, "next_field_expansion");
		if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
			sequence = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (sequence > 2147483647.0) {
			lua_pushnil(L);
			lua_pushliteral(L, "field expansion id limit reached");
			return 2;
		}
		const std::string id = "field_ext_" + luaNumberString(sequence);
		lua_createtable(L, 0, 5);
		const int area = absoluteIndex(L, -1);
		lua_pushlstring(L, id.data(), id.size());
		lua_setfield(L, area, "id");
		lua_pushliteral(L, "field");
		lua_setfield(L, area, "kind");
		lua_getfield(L, source, "actor");
		lua_setfield(L, area, "actor");
		pushPosition(L, candidate.mn.x, candidate.mn.y, candidate.mn.z);
		lua_setfield(L, area, "min");
		pushPosition(L, candidate.mx.x, candidate.mx.y, candidate.mx.z);
		lua_setfield(L, area, "max");
		lua_getfield(L, village, "resource_areas");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		callApiResults(L, api, "_copy", {-1}, 1);
		const int areas = absoluteIndex(L, -1);
		rawArrayAppend(L, areas, area);
		lua_createtable(L, 0, 5);
		const int expansion = absoluteIndex(L, -1);
		lua_pushlstring(L, id.data(), id.size());
		lua_setfield(L, expansion, "id");
		lua_pushvalue(L, source_id);
		lua_setfield(L, expansion, "parent");
		setNumberField(L, expansion, "next_sequence", sequence + 1);
		setNumberField(L, expansion, "cursor", static_cast<double>(cursor));
		lua_pushvalue(L, observed_at);
		lua_setfield(L, expansion, "observed_at");
		callApiResults(L, api, "set_resource_areas", {village_id, areas, expansion}, 2);
		const int save_error = absoluteIndex(L, -1);
		const int saved = absoluteIndex(L, -2);
		if (!lua_toboolean(L, saved)) {
			lua_pushnil(L);
			if (lua_toboolean(L, save_error))
				lua_pushvalue(L, save_error);
			else
				lua_pushliteral(L, "cannot register additional field");
			return 2;
		}
		lua_pushlstring(L, id.data(), id.size());
		lua_pushvalue(L, area);
		return 2;
	}
	if (!hasCoreFunction(L, "native_village_store_set_village_fields")) {
		lua_pushnil(L);
		lua_pushliteral(L, "could not save field expansion search progress");
		return 2;
	}
	lua_createtable(L, 0, 1);
	const int progress = absoluteIndex(L, -1);
	setNumberField(L, progress, "field_expansion_cursor", static_cast<double>(cursor));
	callCoreResults(
			L, "native_village_store_set_village_fields", {village_id, progress}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_pushnil(L);
		lua_pushliteral(L, "could not save field expansion search progress");
		return 2;
	}
	lua_pushnil(L);
	lua_pushliteral(L, "no reachable irrigated soil for an additional field");
	return 2;
}

int designateFoodField(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	return designateFoodFieldImpl(L, api, 1, 2, 3);
}

int observeFoodReserve(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	const int village_id = 1;
	const int food = 2;
	const int observed_at = 3;
	if (!pushVillageView(
				L, api, village_id, {"alarm", "food", "resource_areas", "setup_actor"}))
		return 0;
	const int village = absoluteIndex(L, -1);
	double observed = 0;
	if (!lua_isnumber(L, observed_at))
		return 0;
	observed = lua_tonumber(L, observed_at);
	if (!std::isfinite(observed) || observed < 0)
		return 0;
	if (!lua_istable(L, food) || boolField(L, village, "alarm"))
		return 0;
	double residents = 0, daily_budget = 0, meals = 0;
	if (!numberField(L, food, "residents", &residents) ||
			!numberField(L, food, "daily_budget", &daily_budget) ||
			!numberField(L, food, "meals", &meals) || residents < 1 || daily_budget < 1)
		return 0;
	lua_getfield(L, village, "food");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int state = absoluteIndex(L, -1);
	lua_pushvalue(L, state);
	lua_setfield(L, village, "food");
	bool has_last_check = false;
	double last_check = 0;
	lua_getfield(L, state, "field_last_check");
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1)) {
		has_last_check = true;
		last_check = lua_tonumber(L, -1);
	}
	lua_pop(L, 1);
	if (has_last_check && observed < last_check + 60.0) {
		lua_pushnil(L);
		lua_pushliteral(L, "next food reserve check is not due");
		return 2;
	}
	double previous_checks = 0;
	lua_getfield(L, state, "field_low_checks");
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		previous_checks = lua_tonumber(L, -1);
	lua_pop(L, 1);
	const bool reliable = boolField(L, food, "reliable");
	double low_checks = 0;
	if (!reliable) {
		setNumberField(L, state, "field_low_checks", 0);
	} else {
		setNumberField(L, state, "field_last_check", observed);
		low_checks = meals < daily_budget ? previous_checks + 1 : 0;
		setNumberField(L, state, "field_low_checks", low_checks);
	}
	if (!hasCoreFunction(L, "native_village_store_set_village_fields")) {
		lua_pushnil(L);
		lua_pushliteral(L, "could not save food reserve observation");
		return 2;
	}
	lua_createtable(L, 0, 1);
	const int update = absoluteIndex(L, -1);
	lua_pushvalue(L, state);
	lua_setfield(L, update, "food");
	callCoreResults(
			L, "native_village_store_set_village_fields", {village_id, update}, 1);
	const bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stored) {
		lua_pushnil(L);
		lua_pushliteral(L, "could not save food reserve observation");
		return 2;
	}
	const double current_low_checks = low_checks;
	double last_expansion = -2147483648.0;
	lua_getfield(L, state, "last_field_expansion");
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		last_expansion = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (current_low_checks < kLowReserveChecks ||
			last_expansion + kExpansionCooldown > observed) {
		lua_pushnil(L);
		lua_pushliteral(L, "food reserve remains healthy or expansion is cooling down");
		return 2;
	}
	lua_createtable(L, 0, 0);
	const int fields = absoluteIndex(L, -1);
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int areas = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count;
				++index) {
			lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			const bool match = lua_istable(L, area) &&
							   stringFieldEquals(L, area, "kind", "field") &&
							   fieldEqualsField(L, area, "actor", village, "setup_actor");
			if (match) {
				lua_getfield(L, area, "id");
				rawArrayAppend(L, fields, -1);
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getglobal(L, "table");
	lua_getfield(L, -1, "sort");
	lua_remove(L, -2);
	lua_pushvalue(L, fields);
	lua_call(L, 1, 0);
	const std::size_t field_count = lua_objlen(L, fields);
	lua_rawgeti(L, fields, static_cast<lua_Integer>(field_count));
	const int source_id = absoluteIndex(L, -1);
	if (!lua_toboolean(L, source_id)) {
		lua_pushnil(L);
		lua_pushliteral(
				L, "seed and food shortages prevent growth without viable farmland");
		return 2;
	}
	callApiResults(
			L, api, "designate_food_field", {village_id, source_id, observed_at}, 2);
	return 2;
}

} // namespace

int ModApiFmMob::l_native_village_register_field_expansion_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	struct Method
	{
		const char *name;
		lua_CFunction function;
	};
	static constexpr Method methods[] = {
			{"designate_food_field", designateFoodField},
			{"observe_food_reserve", observeFoodReserve},
	};
	for (const Method &method : methods) {
		lua_pushvalue(L, api);
		lua_pushcclosure(L, method.function, 1);
		lua_setfield(L, api, method.name);
	}
	return 0;
}
