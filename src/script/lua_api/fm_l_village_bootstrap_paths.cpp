// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <string>

namespace
{
using namespace FmVillageLua;

bool pushVillageView(
		lua_State *L, int api, int id, std::initializer_list<const char *> fields)
{
	lua_createtable(L, static_cast<int>(fields.size()), 0);
	const int field_list = absoluteIndex(L, -1);
	int index = 1;
	for (const char *field : fields) {
		lua_pushstring(L, field);
		lua_rawseti(L, field_list, index++);
	}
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
	callApi(L, api, "_load", {id}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool pushProjectFor(lua_State *L, int village, const char *template_name)
{
	lua_getfield(L, village, "projects");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int projects = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, projects) != 0) {
		const int project = absoluteIndex(L, -1);
		const bool matches = lua_istable(L, project) &&
							 stringFieldEquals(L, project, "template", template_name);
		if (matches) {
			lua_pushvalue(L, project);
			return true;
		}
		lua_pop(L, 1); // value; keep key
	}
	return false;
}

bool overlapsArea(lua_State *L, int api, int village, int template_id, int origin)
{
	callApi(L, api, "get_template_bounds", {template_id, 0}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return true;
	}
	const int bounds = absoluteIndex(L, -1);
	double origin_x = 0, origin_y = 0, origin_z = 0;
	if (!readPosition(L, origin, &origin_x, &origin_y, &origin_z)) {
		lua_pop(L, 1);
		return true;
	}
	const double min_x = numberFieldOr(L, bounds, "min_x", 0.0);
	const double max_x = numberFieldOr(L, bounds, "max_x", 0.0);
	const double min_y = numberFieldOr(L, bounds, "min_y", 0.0);
	const double max_y = numberFieldOr(L, bounds, "max_y", 0.0);
	const double min_z = numberFieldOr(L, bounds, "min_z", 0.0);
	const double max_z = numberFieldOr(L, bounds, "max_z", 0.0);
	lua_getfield(L, village, "resource_areas");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return false;
	}
	const int areas = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count; ++index) {
		lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
		const int area = absoluteIndex(L, -1);
		if (lua_istable(L, area)) {
			lua_getfield(L, area, "min");
			const int area_min = absoluteIndex(L, -1);
			lua_getfield(L, area, "max");
			const int area_max = absoluteIndex(L, -1);
			double amin_x = 0, amin_y = 0, amin_z = 0;
			double amax_x = 0, amax_y = 0, amax_z = 0;
			const bool valid = readPosition(L, area_min, &amin_x, &amin_y, &amin_z) &&
							   readPosition(L, area_max, &amax_x, &amax_y, &amax_z);
			lua_pop(L, 2); // min,max
			if (valid && origin_x + max_x >= amin_x && origin_x + min_x <= amax_x &&
					origin_z + max_z >= amin_z && origin_z + min_z <= amax_z &&
					origin_y + max_y >= amin_y && origin_y + min_y - 1 <= amax_y) {
				lua_pop(L, 3); // area, areas, bounds
				return true;
			}
		}
		lua_pop(L, 1); // area
	}
	lua_pop(L, 2); // areas,bounds
	return false;
}

bool registerRoad(lua_State *L, int api, int village, int project)
{
	lua_getfield(L, village, "setup_actor");
	const int actor = absoluteIndex(L, -1);
	lua_getfield(L, project, "origin");
	const int origin = absoluteIndex(L, -1);
	double ox = 0, oy = 0, oz = 0;
	if (!readPosition(L, origin, &ox, &oy, &oz))
		return false;
	bool road_ok = true;
	for (int dx = 0; dx <= 3; ++dx) {
		pushPosition(L, ox + dx, oy, oz);
		const int position = absoluteIndex(L, -1);
		callApi(L, api, "is_safe_node_position", {position}, 1);
		const bool safe = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		bool ok = safe;
		if (ok) {
			callCore(L, "get_node_or_nil", {position}, 1);
			if (!lua_toboolean(L, -1)) {
				ok = false;
			} else {
				const std::string name = stringField(L, -1, "name");
				ok = name == "default:gravel";
			}
			lua_pop(L, 1);
		}
		if (ok) {
			callCore(L, "is_protected", {position, actor}, 1);
			if (lua_toboolean(L, -1))
				ok = false;
			lua_pop(L, 1);
		}
		if (ok) {
			lua_pushliteral(L, "");
			const int empty_actor = absoluteIndex(L, -1);
			callCore(L, "is_protected", {position, empty_actor}, 1);
			if (lua_toboolean(L, -1))
				ok = false;
			lua_pop(L, 2);
		}
		lua_pop(L, 1); // position
		if (!ok) {
			road_ok = false;
			break;
		}
	}
	if (!road_ok)
		return false;

	lua_getfield(L, village, "resource_areas");
	int areas = 0;
	bool own_areas = false;
	if (lua_istable(L, -1)) {
		areas = absoluteIndex(L, -1);
	} else {
		lua_pop(L, 1);
		lua_newtable(L);
		areas = absoluteIndex(L, -1);
		own_areas = true;
	}
	(void)own_areas;
	bool found = false;
	for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count; ++index) {
		lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
		if (lua_istable(L, -1) && stringFieldEquals(L, -1, "id", "bootstrap_road"))
			found = true;
		lua_pop(L, 1);
		if (found)
			break;
	}
	if (!found) {
		lua_getfield(L, api, "MAX_RESOURCE_AREAS");
		const double configured = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 32.0;
		lua_pop(L, 1);
		const double limit = configured == configured ? configured : 32.0;
		if (static_cast<double>(lua_objlen(L, areas)) >= limit)
			return false;
		lua_createtable(L, 0, 5);
		const int area = absoluteIndex(L, -1);
		lua_pushliteral(L, "bootstrap_road");
		lua_setfield(L, area, "id");
		lua_pushliteral(L, "road");
		lua_setfield(L, area, "kind");
		lua_pushvalue(L, actor);
		lua_setfield(L, area, "actor");
		pushPosition(L, ox, oy + 1, oz);
		lua_setfield(L, area, "min");
		pushPosition(L, ox + 3, oy + 2, oz);
		lua_setfield(L, area, "max");
		rawArrayAppend(L, areas, area);
		lua_pop(L, 1); // area
		lua_getfield(L, village, "id");
		const int village_id = absoluteIndex(L, -1);
		callApi(L, api, "set_resource_areas", {village_id, areas}, 1);
		const bool stored = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!stored)
			return false;
	}
	lua_getfield(L, village, "entrance");
	const bool has_entrance = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (has_entrance)
		return true;
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	callApi(L, api, "set_village_entrance", {village_id, origin, actor}, 1);
	const bool entered = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return entered;
}

bool tryProjectAt(
		lua_State *L, int api, int village, const char *template_name, int origin)
{
	lua_pushstring(L, template_name);
	const int template_index = absoluteIndex(L, -1);
	callApi(L, api, "get_template_materials", {template_index}, 1);
	const bool has_materials = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!has_materials)
		return false;
	if (overlapsArea(L, api, village, template_index, origin))
		return false;
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	lua_getfield(L, village, "setup_actor");
	const int actor = absoluteIndex(L, -1);
	callApi(L, api, "add_build_project", {village_id, template_index, origin, actor, 0},
			0);
	lua_pushliteral(L, "projects");
	const int projects_field = absoluteIndex(L, -1);
	callCore(L, "native_village_store_field", {village_id, projects_field}, 1);
	lua_createtable(L, 0, 1);
	const int proxy = absoluteIndex(L, -1);
	lua_pushvalue(L, -2);
	lua_setfield(L, proxy, "projects");
	const bool found = pushProjectFor(L, proxy, template_name);
	return found;
}

int planBootstrapPaths(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int id = 1;
	if (!pushVillageView(L, api, id,
				{"alarm", "bootstrap_clearance", "entrance", "grade_plan", "id",
						"meeting", "pending_house_plot", "projects", "resource_areas",
						"room_extension", "service_paths", "setup_actor"})) {
		return 0;
	}
	int village = absoluteIndex(L, -1);
	lua_getfield(L, village, "setup_actor");
	const bool has_actor = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	if (!has_actor || boolField(L, village, "alarm"))
		return 0;

	bool has_path = pushProjectFor(L, village, "starter_path");
	int path = has_path ? absoluteIndex(L, -1) : 0;
	if (has_path && boolField(L, path, "complete")) {
		if (!registerRoad(L, api, village, path)) {
			lua_pushnil(L);
			lua_pushliteral(L, "starter road registration failed");
			return 2;
		}
		// Refresh the village view after registration.
		if (!pushVillageView(L, api, id,
					{"alarm", "bootstrap_clearance", "entrance", "grade_plan", "id",
							"meeting", "pending_house_plot", "projects", "resource_areas",
							"room_extension", "service_paths", "setup_actor"})) {
			lua_pushnil(L);
			lua_pushliteral(L, "village disappeared after road registration");
			return 2;
		}
		village = absoluteIndex(L, -1);
		has_path = pushProjectFor(L, village, "starter_path");
		path = has_path ? absoluteIndex(L, -1) : 0;
	}
	if (boolField(L, village, "pending_house_plot") ||
			boolField(L, village, "grade_plan") ||
			boolField(L, village, "bootstrap_clearance") ||
			boolField(L, village, "room_extension"))
		return 0;

	lua_getfield(L, village, "service_paths");
	if (lua_istable(L, -1)) {
		const int service_paths = absoluteIndex(L, -1);
		lua_pushnil(L);
		bool pending = false;
		while (lua_next(L, service_paths) != 0) {
			const int entry = absoluteIndex(L, -1);
			if (lua_istable(L, entry) && !boolField(L, entry, "ready") &&
					!boolField(L, entry, "blocked")) {
				pending = true;
				lua_pop(L, 1);
				break;
			}
			lua_pop(L, 1); // value
		}
		if (pending)
			return 0;
	}
	if (!has_path) {
		lua_getfield(L, village, "meeting");
		const int meeting = absoluteIndex(L, -1);
		double mx = 0, my = 0, mz = 0;
		if (!readPosition(L, meeting, &mx, &my, &mz))
			return 0;
		const double xs[] = {mx - 4, mx + 1, mx - 4, mx + 1};
		const double zs[] = {mz, mz, mz - 2, mz + 2};
		for (int index = 0; index < 4; ++index) {
			pushPosition(L, xs[index], my, zs[index]);
			const int origin = absoluteIndex(L, -1);
			const bool found = tryProjectAt(L, api, village, "starter_path", origin);
			lua_pop(L, 1);
			if (found)
				return 0;
		}
		return 0;
	}
	if (!boolField(L, path, "complete"))
		return 0;
	if (!pushVillageView(L, api, id, {"id", "projects", "resource_areas", "setup_actor"}))
		return 0;
	village = absoluteIndex(L, -1);
	if (pushProjectFor(L, village, "starter_lighting"))
		return 0;
	lua_getfield(L, path, "origin");
	const int path_origin = absoluteIndex(L, -1);
	double px = 0, py = 0, pz = 0;
	if (!readPosition(L, path_origin, &px, &py, &pz))
		return 0;
	const double zs[] = {pz + 1, pz - 1};
	for (int index = 0; index < 2; ++index) {
		pushPosition(L, px, py, zs[index]);
		const int origin = absoluteIndex(L, -1);
		const bool found = tryProjectAt(L, api, village, "starter_lighting", origin);
		lua_pop(L, 1);
		if (found)
			return 0;
	}
	return 0;
}

} // namespace

int ModApiFmMob::l_native_village_register_bootstrap_paths_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	lua_pushvalue(L, api);
	lua_pushcclosure(L, planBootstrapPaths, 1);
	lua_setfield(L, api, "plan_bootstrap_paths");
	return 0;
}
