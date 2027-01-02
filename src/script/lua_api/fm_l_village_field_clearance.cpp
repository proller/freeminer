// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace
{
std::vector<int> absoluteArguments(lua_State *L, std::initializer_list<int> args)
{
	std::vector<int> result;
	result.reserve(args.size());
	for (int arg : args) {
		if (arg < 0 && arg > LUA_REGISTRYINDEX)
			arg = lua_gettop(L) + arg + 1;
		result.push_back(arg);
	}
	return result;
}

bool readCoordinate(lua_State *L, int table, const char *axis, lua_Number *value)
{
	lua_getfield(L, table, axis);
	const bool valid =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
	if (valid)
		*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid;
}

bool callFunction(lua_State *L, int function, const std::vector<int> &args, int results)
{
	function = function > 0 || function <= LUA_REGISTRYINDEX
					   ? function
					   : lua_gettop(L) + function + 1;
	if (!lua_isfunction(L, function))
		return false;
	for (int arg : args)
		lua_pushvalue(L, arg);
	lua_call(L, static_cast<int>(args.size()), results);
	return true;
}

bool callApi(lua_State *L, int api, const char *name, std::initializer_list<int> args,
		int results)
{
	const auto absolute_args = absoluteArguments(L, args);
	api = api > 0 || api <= LUA_REGISTRYINDEX ? api : lua_gettop(L) + api + 1;
	lua_getfield(L, api, name);
	const int function = lua_gettop(L);
	if (!lua_isfunction(L, function)) {
		lua_pop(L, 1);
		return false;
	}
	return callFunction(L, function, absolute_args, results);
}

bool callCore(
		lua_State *L, const char *name, std::initializer_list<int> args, int results)
{
	const auto absolute_args = absoluteArguments(L, args);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	const int function = lua_gettop(L);
	if (!lua_isfunction(L, function)) {
		lua_pop(L, 1);
		return false;
	}
	return callFunction(L, function, absolute_args, results);
}

bool isSafe(lua_State *L, int api, int position)
{
	const int base = lua_gettop(L);
	if (!callApi(L, api, "is_safe_node_position", {position}, 1))
		return false;
	const bool safe = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return safe;
}

bool protectedAt(lua_State *L, int position, int actor)
{
	const int base = lua_gettop(L);
	if (!callCore(L, "is_protected", {position, actor}, 1))
		return true;
	const bool protected_node = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return protected_node;
}

int getVillage(lua_State *L, int id)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_fields");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, lua_upvalueindex(1), "_load");
		if (!lua_isfunction(L, -1))
			return 0;
		lua_pushvalue(L, id);
		lua_call(L, 1, 1);
		return lua_istable(L, -1) ? lua_gettop(L) : 0;
	}
	lua_pushvalue(L, id);
	lua_createtable(L, 0, 9);
	for (const char *field : {"alarm", "boundary", "jobs", "meeting", "resource_areas",
				 "sector_approach_bounds", "sectors", "setup_actor", "stockpile"}) {
		lua_pushstring(L, field);
		lua_rawseti(L, -2, lua_objlen(L, -2) + 1);
	}
	lua_call(L, 2, 1);
	if (lua_istable(L, -1))
		return lua_gettop(L);
	lua_pop(L, 1);
	lua_getfield(L, lua_upvalueindex(1), "_load");
	if (!lua_isfunction(L, -1))
		return 0;
	lua_pushvalue(L, id);
	lua_call(L, 1, 1);
	return lua_istable(L, -1) ? lua_gettop(L) : 0;
}

void pushPosition(lua_State *L, lua_Number x, lua_Number y, lua_Number z)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool getNode(lua_State *L, int api, int position)
{
	if (!isSafe(L, api, position)) {
		lua_pushnil(L);
		return false;
	}
	if (!callCore(L, "get_node_or_nil", {position}, 1)) {
		lua_pushnil(L);
		return false;
	}
	return lua_istable(L, -1);
}

bool nodeName(lua_State *L, int node, std::string *name)
{
	lua_getfield(L, node, "name");
	const bool valid = lua_type(L, -1) == LUA_TSTRING;
	if (valid)
		*name = lua_tostring(L, -1);
	lua_pop(L, 1);
	return valid;
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_register_field_clearance_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_village_plan_field_clearance, 2);
	lua_setfield(L, 1, "plan_field_clearance");
	return 0;
}

int ModApiFmVillagePlanning::l_native_village_plan_field_clearance(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING)
		return 0;
	const int base = lua_gettop(L);
	const int api = lua_upvalueindex(1);
	const int village = getVillage(L, 1);
	if (!village) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, village, "alarm");
	const bool alarm = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (alarm) {
		lua_settop(L, base);
		return 0;
	}
	for (const char *field : {"is_bootstrap_clearable", "default_wheat_irrigation_near",
				 "is_default_crop_climate_suitable", "queue_gather"}) {
		lua_getfield(L, api, field);
		const bool available = lua_isfunction(L, -1);
		lua_pop(L, 1);
		if (!available) {
			lua_settop(L, base);
			return 0;
		}
	}
	lua_getfield(L, village, "jobs");
	const int jobs = lua_gettop(L);
	if (lua_istable(L, jobs)) {
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "managed_adapter");
				const bool already_queued =
						lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "field_flora";
				lua_pop(L, 1);
				if (already_queued) {
					lua_getfield(L, -1, "id");
					lua_replace(L, base + 1);
					lua_settop(L, base + 1);
					return 1;
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_getfield(L, village, "resource_areas");
	const int areas = lua_gettop(L);
	lua_getfield(L, village, "setup_actor");
	const int setup_actor = lua_gettop(L);
	if (!lua_istable(L, areas) || lua_type(L, setup_actor) != LUA_TSTRING) {
		lua_settop(L, base);
		return 0;
	}
	const int cursor_function = lua_upvalueindex(2);
	for (std::size_t area_index = 1, area_count = lua_objlen(L, areas);
			area_index <= area_count; ++area_index) {
		lua_rawgeti(L, areas, static_cast<lua_Integer>(area_index));
		const int area = lua_gettop(L);
		if (!lua_istable(L, area)) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, area, "kind");
		const bool field_area = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "field";
		lua_pop(L, 1);
		lua_getfield(L, area, "actor");
		const bool actor_matches = lua_rawequal(L, -1, setup_actor) != 0;
		lua_pop(L, 1);
		if (!field_area || !actor_matches) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, area, "min");
		const int minimum = lua_gettop(L);
		lua_getfield(L, area, "max");
		const int maximum = lua_gettop(L);
		lua_Number min_values[3], max_values[3];
		const char *axes[] = {"x", "y", "z"};
		bool bounds_valid = lua_istable(L, minimum) && lua_istable(L, maximum);
		for (int axis = 0; axis < 3 && bounds_valid; ++axis)
			bounds_valid = readCoordinate(L, minimum, axes[axis], &min_values[axis]) &&
						   readCoordinate(L, maximum, axes[axis], &max_values[axis]) &&
						   std::floor(min_values[axis]) == min_values[axis] &&
						   std::floor(max_values[axis]) == max_values[axis] &&
						   max_values[axis] >= min_values[axis];
		lua_pop(L, 2);
		if (!bounds_valid) {
			lua_pop(L, 1);
			continue;
		}
		const lua_Number sx = max_values[0] - min_values[0] + 1;
		const lua_Number sy = max_values[1] - min_values[1] + 1;
		const lua_Number sz = max_values[2] - min_values[2] + 1;
		const lua_Number total_number = sx * sy * sz;
		if (!std::isfinite(total_number) || total_number < 1 ||
				total_number > static_cast<lua_Number>(
									   std::numeric_limits<lua_Integer>::max())) {
			lua_pop(L, 1);
			continue;
		}
		const lua_Integer total = static_cast<lua_Integer>(total_number);
		if (static_cast<lua_Number>(total) != total_number) {
			lua_pop(L, 1);
			continue;
		}
		const int id = 1;
		lua_pushvalue(L, cursor_function);
		lua_pushliteral(L, "field_flora");
		lua_pushvalue(L, id);
		lua_pushvalue(L, area);
		lua_call(L, 3, 1);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		const int state = lua_gettop(L);
		lua_getfield(L, state, "cursor");
		lua_Integer cursor =
				lua_isnumber(L, -1) ? static_cast<lua_Integer>(lua_tonumber(L, -1)) : 0;
		lua_pop(L, 1);
		if (cursor < 0)
			cursor = 0;
		for (lua_Integer attempt = 0; attempt < std::min<lua_Integer>(64, total);
				++attempt) {
			const lua_Integer index = cursor % total;
			cursor = (index + 1) % total;
			lua_pushinteger(L, cursor);
			lua_setfield(L, state, "cursor");
			const lua_Number x = min_values[0] + index % static_cast<lua_Integer>(sx);
			const lua_Number y = min_values[1] + (index / static_cast<lua_Integer>(sx)) %
														 static_cast<lua_Integer>(sy);
			const lua_Number z =
					min_values[2] +
					index / (static_cast<lua_Integer>(sx) * static_cast<lua_Integer>(sy));
			pushPosition(L, x, y, z);
			const int soil_pos = lua_gettop(L);
			pushPosition(L, x, y + 1, z);
			const int crop_pos = lua_gettop(L);
			if (!getNode(L, api, soil_pos)) {
				lua_pop(L, 1);
				continue;
			}
			const int soil = lua_gettop(L);
			std::string soil_name;
			if (!nodeName(L, soil, &soil_name)) {
				lua_settop(L, state);
				continue;
			}
			lua_pushlstring(L, soil_name.data(), soil_name.size());
			const int soil_name_index = lua_gettop(L);
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "get_item_group");
			lua_remove(L, -2);
			lua_pushlstring(L, soil_name.data(), soil_name.size());
			lua_pushliteral(L, "soil");
			lua_call(L, 2, 1);
			const bool soil_supported = lua_tonumber(L, -1) == 1;
			lua_pop(L, 1);
			if (!soil_supported || !getNode(L, api, crop_pos)) {
				lua_settop(L, state);
				continue;
			}
			const int cover = lua_gettop(L);
			std::string cover_name;
			if (!nodeName(L, cover, &cover_name)) {
				lua_settop(L, state);
				continue;
			}
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "registered_nodes");
			lua_remove(L, -2);
			lua_getfield(L, -1, cover_name.c_str());
			lua_remove(L, -2);
			const int definition = lua_gettop(L);
			if (!lua_istable(L, definition)) {
				lua_settop(L, state);
				continue;
			}
			lua_getfield(L, definition, "buildable_to");
			const bool buildable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, definition, "walkable");
			const bool walkable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_pushlstring(L, cover_name.data(), cover_name.size());
			const int cover_name_index = lua_gettop(L);
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "get_item_group");
			lua_remove(L, -2);
			lua_pushvalue(L, cover_name_index);
			lua_pushliteral(L, "flora");
			lua_call(L, 2, 1);
			const bool flora = lua_tonumber(L, -1) > 0;
			lua_pop(L, 1);
			if (!buildable || walkable || cover_name == "air" || !flora) {
				lua_settop(L, state);
				continue;
			}
			lua_pushvalue(L, cover);
			if (!callApi(L, api, "is_bootstrap_clearable", {-1}, 1)) {
				lua_settop(L, state);
				continue;
			}
			const bool clearable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!clearable ||
					!callApi(L, api, "inside_village", {village, crop_pos}, 1)) {
				lua_settop(L, state);
				continue;
			}
			const bool inside = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!inside ||
					!callApi(L, api, "default_wheat_irrigation_near", {soil_pos}, 1)) {
				lua_settop(L, state);
				continue;
			}
			const bool irrigated = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_pushliteral(L, "farming:seed_wheat");
			const int wheat_seed = lua_gettop(L);
			if (!irrigated || !callApi(L, api, "is_default_crop_climate_suitable",
									  {wheat_seed, crop_pos}, 1)) {
				lua_settop(L, state);
				continue;
			}
			const bool climate_ok = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_pushvalue(L, soil_pos);
			lua_pushvalue(L, setup_actor);
			if (protectedAt(L, -2, -1)) {
				lua_settop(L, state);
				continue;
			}
			lua_pop(L, 2);
			lua_pushvalue(L, soil_pos);
			lua_pushliteral(L, "");
			if (protectedAt(L, -2, -1)) {
				lua_settop(L, state);
				continue;
			}
			lua_pop(L, 2);
			lua_pushvalue(L, crop_pos);
			lua_pushvalue(L, setup_actor);
			if (protectedAt(L, -2, -1)) {
				lua_settop(L, state);
				continue;
			}
			lua_pop(L, 2);
			lua_pushvalue(L, crop_pos);
			lua_pushliteral(L, "");
			if (protectedAt(L, -2, -1)) {
				lua_settop(L, state);
				continue;
			}
			lua_pop(L, 2);
			if (!climate_ok ||
					!callApi(L, api, "find_standing", {soil_pos, setup_actor}, 1) ||
					!lua_istable(L, -1)) {
				lua_settop(L, state);
				continue;
			}
			const int standing = lua_gettop(L);
			lua_getfield(L, area, "id");
			const int area_id = lua_gettop(L);
			lua_pushvalue(L, 1);
			const int village_id = lua_gettop(L);
			lua_pushvalue(L, area_id);
			const int inspect_area_id = lua_gettop(L);
			lua_pushvalue(L, crop_pos);
			const int inspect_crop_pos = lua_gettop(L);
			lua_pushvalue(L, standing);
			const int inspect_standing = lua_gettop(L);
			lua_createtable(L, 0, 2);
			lua_pushlstring(L, cover_name.data(), cover_name.size());
			lua_setfield(L, -2, "name");
			lua_getfield(L, cover, "param2");
			lua_pushnumber(L, lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0);
			lua_remove(L, -2);
			lua_setfield(L, -2, "param2");
			const int expected_node = lua_gettop(L);
			if (!callApi(L, api, "inspect_resource_site",
						{village_id, inspect_area_id, inspect_crop_pos, inspect_standing,
								expected_node},
						1) ||
					!lua_istable(L, -1)) {
				lua_settop(L, state);
				continue;
			}
			const int site = lua_gettop(L);
			lua_getfield(L, site, "actor");
			const bool site_actor_matches = lua_rawequal(L, -1, setup_actor) != 0;
			lua_pop(L, 1);
			if (!site_actor_matches) {
				lua_settop(L, state);
				continue;
			}
			lua_pushvalue(L, 1);
			lua_getfield(L, area, "id");
			const int queue_area_id = lua_gettop(L);
			lua_pushvalue(L, crop_pos);
			const int queue_crop_pos = lua_gettop(L);
			lua_pushvalue(L, standing);
			const int queue_standing = lua_gettop(L);
			lua_pushlstring(L, cover_name.data(), cover_name.size());
			const int queue_node_name = lua_gettop(L);
			lua_pushboolean(L, true);
			const int queue_planned = lua_gettop(L);
			lua_pushlstring(L, cover_name.data(), cover_name.size());
			const int queue_drop_name = lua_gettop(L);
			lua_createtable(L, 0, 4);
			lua_pushliteral(L, "field_flora");
			lua_setfield(L, -2, "adapter");
			lua_pushliteral(L, "farmer");
			lua_setfield(L, -2, "role");
			lua_pushinteger(L, 68);
			lua_setfield(L, -2, "priority");
			lua_createtable(L, 0, 1);
			lua_pushvalue(L, soil_pos);
			lua_setfield(L, -2, "soil");
			lua_setfield(L, -2, "fields");
			const int queue_options = lua_gettop(L);
			if (callApi(L, api, "queue_gather",
						{1, queue_area_id, queue_crop_pos, queue_standing,
								queue_node_name, queue_planned, queue_drop_name,
								queue_options},
						1) &&
					!lua_isnil(L, -1)) {
				return 1;
			}
			lua_settop(L, state);
		}
		lua_settop(L, area);
		lua_pop(L, 1);
	}
	lua_settop(L, base);
	return 0;
}
