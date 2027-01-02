// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>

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

std::string key2(double x, double z)
{
	return numberText(x) + ":" + numberText(z);
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

std::string fieldTextOrNil(lua_State *L, int table, const char *name)
{
	if (!lua_istable(L, table))
		return "nil";
	lua_getfield(L, table, name);
	const std::string text = luaValueString(L, -1);
	lua_pop(L, 1);
	return text;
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
	const int empty_actor = absoluteIndex(L, -1);
	const bool value = isProtected(L, position, empty_actor);
	lua_pop(L, 1);
	return value;
}

bool readRotated(lua_State *L, int rotated, int position, double rotation, double *x,
		double *y, double *z)
{
	lua_pushvalue(L, rotated);
	lua_pushvalue(L, position);
	lua_pushnumber(L, rotation);
	lua_call(L, 2, 1);
	const bool valid = readPosition(L, -1, x, y, z);
	lua_pop(L, 1);
	return valid;
}

bool lookupNodeDef(lua_State *L, const std::string &name, int *out_def)
{
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, nodes);
	if (lua_toboolean(L, -1)) {
		*out_def = absoluteIndex(L, -1);
		return true;
	}
	lua_pop(L, 1);
	return false;
}

bool liquidUnsafe(lua_State *L, int def)
{
	lua_getfield(L, def, "liquidtype");
	bool unsafe = false;
	if (lua_toboolean(L, -1)) {
		lua_pushliteral(L, "none");
		unsafe = !luaValuesEqual(L, -1, -2);
	}
	lua_pop(L, 2);
	return unsafe;
}

bool safeSupport(lua_State *L, int safe_build_support, int node, int def, int position)
{
	lua_pushvalue(L, safe_build_support);
	if (node)
		lua_pushvalue(L, node);
	else
		lua_pushnil(L);
	if (def)
		lua_pushvalue(L, def);
	else
		lua_pushnil(L);
	lua_pushvalue(L, position);
	lua_call(L, 3, 1);
	const bool ok = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return ok;
}

bool templateNodeSet(
		lua_State *L, int templ, const char *field, const std::string &node_name)
{
	lua_getfield(L, templ, field);
	bool present = false;
	if (lua_istable(L, -1)) {
		lua_pushlstring(L, node_name.data(), node_name.size());
		lua_gettable(L, -2);
		present = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return present;
}

bool checkSiteClear(lua_State *L, int api, int template_bounds, int rotated,
		int project_template, int safe_build_support, int village, int templ, int origin,
		int actor, double rotation, std::string *error)
{
	lua_pushvalue(L, template_bounds);
	lua_pushvalue(L, templ);
	lua_pushnumber(L, rotation);
	lua_call(L, 2, 2);
	const int planned = absoluteIndex(L, -1);
	const int bounds = absoluteIndex(L, -2);
	double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
	if (!lua_istable(L, bounds) || !numberField(L, bounds, "min_x", &min_x) ||
			!numberField(L, bounds, "min_y", &min_y) ||
			!numberField(L, bounds, "min_z", &min_z) ||
			!numberField(L, bounds, "max_x", &max_x) ||
			!numberField(L, bounds, "max_y", &max_y) ||
			!numberField(L, bounds, "max_z", &max_z)) {
		*error = "invalid construction footprint";
		return false;
	}
	double origin_x = 0, origin_y = 0, origin_z = 0;
	if (!readPosition(L, origin, &origin_x, &origin_y, &origin_z)) {
		*error = "invalid construction site";
		return false;
	}
	lua_getfield(L, templ, "steps");
	const int steps = absoluteIndex(L, -1);
	std::unordered_map<std::string, double> terrain_columns;
	if (lua_istable(L, steps)) {
		for (std::size_t index = 1, count = lua_objlen(L, steps); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, steps, static_cast<lua_Integer>(index));
			const int step = absoluteIndex(L, -1);
			lua_getfield(L, step, "pos");
			const int step_pos = absoluteIndex(L, -1);
			double tx = 0, ty = 0, tz = 0;
			if (readRotated(L, rotated, step_pos, rotation, &tx, &ty, &tz)) {
				const std::string column_key = key2(tx, tz);
				auto it = terrain_columns.find(column_key);
				if (it == terrain_columns.end() || ty > it->second)
					terrain_columns[column_key] = ty;
			}
			lua_settop(L, loop_top);
		}
	}
	const double volume =
			(max_x - min_x + 1.0) * (max_y - min_y + 1.0) * (max_z - min_z + 1.0);
	if (volume > 4096.0) {
		*error = "construction footprint exceeds the inspection budget";
		return false;
	}
	const double world_min_x = origin_x + min_x;
	const double world_min_y = origin_y + min_y;
	const double world_min_z = origin_z + min_z;
	const double world_max_x = origin_x + max_x;
	const double world_max_y = origin_y + max_y;
	const double world_max_z = origin_z + max_z;
	const bool sparse = truthyField(L, templ, "sparse_footprint");

	for (double x = min_x; x <= max_x; x += 1.0) {
		for (double y = min_y; y <= max_y; y += 1.0) {
			for (double z = min_z; z <= max_z; z += 1.0) {
				const int point_top = lua_gettop(L);
				pushPosition(L, origin_x + x, origin_y + y, origin_z + z);
				const int position = absoluteIndex(L, -1);
				const std::string position_key = key3(x, y, z);
				lua_pushlstring(L, position_key.data(), position_key.size());
				lua_gettable(L, planned);
				const bool has_step = lua_toboolean(L, -1) != 0;
				const int step_index_value = absoluteIndex(L, -1);
				if (!sparse || has_step) {
					const bool safe =
							apiCallTruthy(L, api, "is_safe_node_position", {position}) &&
							apiCallTruthy(
									L, api, "inside_village", {village, position}) &&
							!isProtected(L, position, actor) &&
							!isProtectedEmpty(L, position);
					if (!safe) {
						*error = "construction footprint is out of bounds or protected";
						return false;
					}
					callCoreResults(L, "get_node_or_nil", {position}, 1);
					const int node = absoluteIndex(L, -1);
					const bool have_node =
							lua_toboolean(L, node) != 0 && lua_istable(L, node);
					const std::string node_name =
							have_node ? stringField(L, node, "name") : "";
					const double node_param2 =
							have_node ? numberFieldOr(L, node, "param2", 0.0) : 0.0;
					int def = 0;
					const bool have_def = have_node && lookupNodeDef(L, node_name, &def);
					if (!have_node || node_name == "ignore" || !have_def) {
						*error = "construction footprint is unloaded or unsafe";
						return false;
					}
					if (numberFieldOr(L, def, "damage_per_second", 0.0) > 0 ||
							liquidUnsafe(L, def)) {
						*error = "construction footprint is unloaded or unsafe";
						return false;
					}
					const bool buildable_to = truthyField(L, def, "buildable_to");
					if (has_step) {
						lua_pushvalue(L, step_index_value);
						lua_gettable(L, steps);
						const int step = absoluteIndex(L, -1);
						lua_getfield(L, step, "expected");
						if (!lua_toboolean(L, -1)) {
							lua_pop(L, 1);
							lua_createtable(L, 0, 2);
							setStringField(L, -1, "name", "air");
							setNumberField(L, -1, "param2", 0);
						}
						const int expected = absoluteIndex(L, -1);
						lua_getfield(L, node, "name");
						const int node_name_index = absoluteIndex(L, -1);
						lua_getfield(L, expected, "name");
						const int expected_name_index = absoluteIndex(L, -1);
						const bool same_name =
								luaValuesEqual(L, node_name_index, expected_name_index);
						const double expected_param2 =
								numberFieldOr(L, expected, "param2", 0.0);
						if (!same_name || node_param2 != expected_param2) {
							*error = "construction cell changed at " +
									 numberText(origin_x + x) + "," +
									 numberText(origin_y + y) + "," +
									 numberText(origin_z + z) + " from " +
									 fieldTextOrNil(L, node, "name") + " to " +
									 fieldTextOrNil(L, expected, "name");
							return false;
						}
					} else if (!sparse) {
						const std::string column_key = key2(x, z);
						auto it = terrain_columns.find(column_key);
						const bool has_top = it != terrain_columns.end();
						const double column_top = has_top ? it->second : 0;
						const bool natural_support =
								has_top && y < column_top &&
								templateNodeSet(
										L, templ, "terrain_below_nodes", node_name);
						const bool natural_clearance =
								has_top && y > column_top &&
								templateNodeSet(
										L, templ, "terrain_above_nodes", node_name);
						if (!buildable_to && !natural_support && !natural_clearance) {
							*error = "construction clearance is occupied at " +
									 numberText(origin_x + x) + "," +
									 numberText(origin_y + y) + "," +
									 numberText(origin_z + z) + " by " +
									 fieldTextOrNil(L, node, "name");
							return false;
						}
					}
				}
				lua_settop(L, point_top);
			}
		}
	}

	if (!lua_istable(L, steps)) {
		*error = "construction template has no steps";
		return false;
	}
	for (std::size_t index = 1, step_count = lua_objlen(L, steps); index <= step_count;
			++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, steps, static_cast<lua_Integer>(index));
		const int step = absoluteIndex(L, -1);
		lua_getfield(L, step, "pos");
		const int step_pos = absoluteIndex(L, -1);
		double step_pos_y = 0;
		numberField(L, step_pos, "y", &step_pos_y);
		if (step_pos_y == min_y) {
			lua_getfield(L, step, "foundation");
			if (!lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				double sx = 0, sy = 0, sz = 0;
				readPosition(L, step_pos, &sx, &sy, &sz);
				pushPosition(L, sx, sy - 1.0, sz);
			}
			const int floor_base = absoluteIndex(L, -1);
			double fx = 0, fy = 0, fz = 0;
			const bool rotated_ok =
					readRotated(L, rotated, floor_base, rotation, &fx, &fy, &fz);
			lua_pop(L, 1); // floor_base
			if (rotated_ok) {
				pushPosition(L, origin_x + fx, origin_y + fy, origin_z + fz);
				const int ground = absoluteIndex(L, -1);
				const std::string floor_key = key3(fx, fy, fz);
				lua_pushlstring(L, floor_key.data(), floor_key.size());
				lua_gettable(L, planned);
				const bool has_foundation = lua_toboolean(L, -1) != 0;
				const int foundation_step = absoluteIndex(L, -1);
				const bool ground_safe =
						apiCallTruthy(L, api, "is_safe_node_position", {ground});
				bool bad = !ground_safe;
				if (!bad && !has_foundation) {
					bad = !apiCallTruthy(L, api, "inside_village", {village, ground}) ||
						  isProtected(L, ground, actor) || isProtectedEmpty(L, ground);
				}
				if (bad) {
					*error = "construction foundation is out of bounds or protected";
					return false;
				}
				if (has_foundation) {
					lua_pushvalue(L, foundation_step);
					lua_gettable(L, steps);
					const int foundation = absoluteIndex(L, -1);
					const double foundation_index =
							lua_type(L, foundation_step) == LUA_TNUMBER
									? lua_tonumber(L, foundation_step)
									: 0.0;
					bool ok = foundation_index < static_cast<double>(index) &&
							  lua_toboolean(L, foundation) != 0 &&
							  lua_istable(L, foundation);
					if (ok) {
						lua_getfield(L, foundation, "node");
						const int foundation_node = absoluteIndex(L, -1);
						const std::string foundation_name =
								lua_istable(L, foundation_node)
										? stringField(L, foundation_node, "name")
										: "";
						int foundation_def = 0;
						ok = lookupNodeDef(L, foundation_name, &foundation_def) &&
							 truthyField(L, foundation_def, "walkable") &&
							 numberFieldOr(L, foundation_def, "damage_per_second", 0.0) <=
									 0 &&
							 !liquidUnsafe(L, foundation_def);
					}
					if (!ok) {
						*error = "construction foundation is missing or unsafe";
						return false;
					}
				} else {
					callCoreResults(L, "get_node_or_nil", {ground}, 1);
					const int ground_node = absoluteIndex(L, -1);
					const bool have_ground_node = lua_toboolean(L, ground_node) != 0 &&
												  lua_istable(L, ground_node);
					const std::string ground_name =
							have_ground_node ? stringField(L, ground_node, "name") : "";
					int ground_def = 0;
					const bool have_ground_def =
							have_ground_node &&
							lookupNodeDef(L, ground_name, &ground_def);
					const bool support_ok = safeSupport(L, safe_build_support,
							have_ground_node ? ground_node : 0,
							have_ground_def ? ground_def : 0, ground);
					if (!support_ok) {
						*error = "construction foundation is missing or unsafe";
						return false;
					}
				}
			}
		}
		lua_getfield(L, step, "support");
		const int support_base = absoluteIndex(L, -1);
		double sx = 0, sy = 0, sz = 0;
		const bool support_rotated =
				readRotated(L, rotated, support_base, rotation, &sx, &sy, &sz);
		lua_pop(L, 1); // support_base
		if (support_rotated) {
			pushPosition(L, origin_x + sx, origin_y + sy, origin_z + sz);
			const int support = absoluteIndex(L, -1);
			const bool safe =
					apiCallTruthy(L, api, "is_safe_node_position", {support}) &&
					apiCallTruthy(L, api, "inside_village", {village, support}) &&
					!isProtected(L, support, actor) && !isProtectedEmpty(L, support);
			if (!safe) {
				*error = "construction support is out of bounds or protected";
				return false;
			}
			callCoreResults(L, "get_node_or_nil", {support}, 1);
			const int support_node = absoluteIndex(L, -1);
			const bool have_support_node =
					lua_toboolean(L, support_node) != 0 && lua_istable(L, support_node);
			const std::string support_name =
					have_support_node ? stringField(L, support_node, "name") : "";
			int support_def = 0;
			const bool have_support_def =
					have_support_node && lookupNodeDef(L, support_name, &support_def);
			const std::string support_key = key3(sx, sy, sz);
			lua_pushlstring(L, support_key.data(), support_key.size());
			lua_gettable(L, planned);
			const bool has_prior = lua_toboolean(L, -1) != 0;
			const int prior_step = absoluteIndex(L, -1);
			bool ok = have_support_node && support_name != "ignore" && have_support_def;
			if (ok && has_prior) {
				const double prior =
						lua_isnumber(L, prior_step) ? lua_tonumber(L, prior_step) : 0.0;
				ok = prior < static_cast<double>(index);
			} else if (ok && !has_prior) {
				ok = safeSupport(
						L, safe_build_support, support_node, support_def, support);
			}
			if (!ok) {
				*error = "construction support is missing or unsafe";
				return false;
			}
			lua_getfield(L, step, "pos");
			const int step_work = absoluteIndex(L, -1);
			double wx = 0, wy = 0, wz = 0;
			const bool work_rotated =
					readRotated(L, rotated, step_work, rotation, &wx, &wy, &wz);
			if (work_rotated) {
				pushPosition(L, origin_x + wx, origin_y + wy, origin_z + wz);
				const int work = absoluteIndex(L, -1);
				if (index == 1) {
					lua_getfield(L, step, "max_down");
					const int max_down = absoluteIndex(L, -1);
					callApiResults(L, api, "find_standing", {work, actor, max_down}, 1);
					const bool has_standing = lua_toboolean(L, -1) != 0;
					if (!has_standing) {
						*error = "construction step has no safe approach";
						return false;
					}
				}
			}
		}
		lua_settop(L, loop_top);
	}

	pushPosition(L, (world_min_x + world_max_x) / 2.0, (world_min_y + world_max_y) / 2.0,
			(world_min_z + world_max_z) / 2.0);
	const int center = absoluteIndex(L, -1);
	const double dx = world_max_x - world_min_x;
	const double dy = world_max_y - world_min_y;
	const double dz = world_max_z - world_min_z;
	const double radius = std::sqrt(dx * dx + dy * dy + dz * dz) / 2.0 + 1.0;
	lua_pushnumber(L, radius);
	const int radius_index = absoluteIndex(L, -1);
	callCoreResults(L, "get_objects_inside_radius", {center, radius_index}, 1);
	const int objects = absoluteIndex(L, -1);
	if (lua_istable(L, objects)) {
		for (std::size_t index = 1, count = lua_objlen(L, objects); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, objects, static_cast<lua_Integer>(index));
			const int object = absoluteIndex(L, -1);
			bool has_pos = false;
			double px = 0, py = 0, pz = 0;
			if (callMethod(L, object, "get_pos", {}, 1)) {
				has_pos = readPosition(L, -1, &px, &py, &pz);
				lua_pop(L, 1);
			}
			if (has_pos && px >= world_min_x && px <= world_max_x + 1.0 &&
					py >= world_min_y && py <= world_max_y + 1.0 && pz >= world_min_z &&
					pz <= world_max_z + 1.0) {
				*error = "construction footprint is occupied by an object";
				return false;
			}
			lua_settop(L, loop_top);
		}
	}

	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	if (lua_istable(L, projects)) {
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, -1);
			if (lua_istable(L, project)) {
				const bool complete = truthyField(L, project, "complete");
				lua_getfield(L, project, "origin");
				const int project_origin = absoluteIndex(L, -1);
				const bool has_origin = lua_toboolean(L, project_origin) != 0 &&
										lua_istable(L, project_origin);
				double ox = 0, oy = 0, oz = 0;
				if (has_origin)
					readPosition(L, project_origin, &ox, &oy, &oz);
				lua_pop(L, 1); // origin
				if (!complete && has_origin) {
					lua_pushvalue(L, project_template);
					lua_pushvalue(L, project);
					lua_call(L, 1, 1);
					const int other = absoluteIndex(L, -1);
					if (lua_toboolean(L, other)) {
						double project_rotation = 0;
						lua_getfield(L, project, "rotation");
						if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
							project_rotation = lua_tonumber(L, -1);
						lua_pop(L, 1);
						lua_pushvalue(L, template_bounds);
						lua_pushvalue(L, other);
						lua_pushnumber(L, project_rotation);
						lua_call(L, 2, 1);
						const int other_bounds = absoluteIndex(L, -1);
						if (lua_toboolean(L, other_bounds) &&
								lua_istable(L, other_bounds)) {
							const double other_min_x =
									ox + numberFieldOr(L, other_bounds, "min_x", 0.0);
							const double other_min_y =
									oy + numberFieldOr(L, other_bounds, "min_y", 0.0);
							const double other_min_z =
									oz + numberFieldOr(L, other_bounds, "min_z", 0.0);
							const double other_max_x =
									ox + numberFieldOr(L, other_bounds, "max_x", 0.0);
							const double other_max_y =
									oy + numberFieldOr(L, other_bounds, "max_y", 0.0);
							const double other_max_z =
									oz + numberFieldOr(L, other_bounds, "max_z", 0.0);
							if (world_min_x <= other_max_x &&
									world_max_x >= other_min_x &&
									world_min_y <= other_max_y &&
									world_max_y >= other_min_y &&
									world_min_z <= other_max_z &&
									world_max_z >= other_min_z) {
								*error =
										"construction footprint overlaps another active project";
								return false;
							}
						}
					}
				}
			}
			lua_settop(L, value_top - 1); // remove value, keep key
		}
	}
	return true;
}

int checkBuildSite(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int templates = lua_upvalueindex(2);
	const int template_bounds = lua_upvalueindex(3);
	const int rotated = lua_upvalueindex(4);
	const int project_template = lua_upvalueindex(5);
	const int safe_build_support = lua_upvalueindex(6);
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	const int village = 1;
	const int template_id = 2;
	const int origin_arg = 3;
	const int actor = 4;
	const int rotation_arg = 5;
	int templ = 0;
	if (lua_istable(L, village)) {
		lua_pushvalue(L, template_id);
		lua_gettable(L, templates);
		templ = absoluteIndex(L, -1);
	} else {
		lua_pushnil(L);
		templ = absoluteIndex(L, -1);
	}
	callApiResults(L, api, "_position", {origin_arg}, 1);
	const int origin = absoluteIndex(L, -1);
	if (lua_toboolean(L, rotation_arg))
		lua_pushvalue(L, rotation_arg);
	else
		lua_pushnumber(L, 0);
	const int rotation = absoluteIndex(L, -1);
	double rotation_value = 0;
	bool valid = lua_toboolean(L, templ) != 0 && lua_toboolean(L, origin) != 0 &&
				 lua_type(L, actor) == LUA_TSTRING &&
				 lua_type(L, rotation) == LUA_TNUMBER;
	if (valid) {
		rotation_value = lua_tonumber(L, rotation);
		valid = std::isfinite(rotation_value) && std::fmod(rotation_value, 90.0) == 0.0 &&
				rotation_value >= 0 && rotation_value <= 270;
	}
	if (!valid) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "invalid construction site");
		return 2;
	}
	std::string error;
	const bool clear = checkSiteClear(L, api, template_bounds, rotated, project_template,
			safe_build_support, village, templ, origin, actor, rotation_value, &error);
	lua_pushboolean(L, clear ? 1 : 0);
	if (!clear)
		lua_pushlstring(L, error.data(), error.size());
	return clear ? 1 : 2;
}

} // namespace

int ModApiFmMob::l_native_village_register_build_site_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (lua_gettop(L) < 6)
		lua_settop(L, 6);
	for (int index = 1; index <= 6; ++index)
		lua_pushvalue(L, index);
	lua_pushcclosure(L, checkBuildSite, 6);
	lua_setfield(L, 1, "check_build_site");
	return 0;
}
