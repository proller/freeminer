// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <string>
#include <string_view>

namespace
{
bool tillCallCore(lua_State *L, const char *name, int arguments, int results)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

bool tillCallApi(lua_State *L, int api, const char *name, int arguments, int results)
{
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

void tillPushPosition(lua_State *L, lua_Number x, lua_Number y, lua_Number z)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool tillReadPosition(
		lua_State *L, int position, lua_Number *x, lua_Number *y, lua_Number *z)
{
	if (!lua_istable(L, position))
		return false;
	lua_getfield(L, position, "x");
	const bool valid_x = lua_isnumber(L, -1);
	*x = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, position, "y");
	const bool valid_y = lua_isnumber(L, -1);
	*y = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, position, "z");
	const bool valid_z = lua_isnumber(L, -1);
	*z = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid_x && valid_y && valid_z;
}

bool tillPositionEqual(lua_State *L, int first, int second)
{
	if (!lua_istable(L, first) || !lua_istable(L, second))
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, first, axis);
		lua_getfield(L, second, axis);
		const bool equal = lua_isnumber(L, -2) && lua_isnumber(L, -1) &&
						   lua_tonumber(L, -2) == lua_tonumber(L, -1);
		lua_pop(L, 2);
		if (!equal)
			return false;
	}
	return true;
}

bool tillProtected(lua_State *L, int position, int actor)
{
	lua_pushvalue(L, position);
	lua_pushvalue(L, actor);
	if (!tillCallCore(L, "is_protected", 2, 1))
		return true;
	const bool protected_position = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return protected_position;
}

bool tillNode(
		lua_State *L, int position, int *node, std::string *name, lua_Number *param2)
{
	lua_pushvalue(L, position);
	if (!tillCallCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1))
		return false;
	*node = lua_gettop(L);
	lua_getfield(L, *node, "name");
	if (lua_type(L, -1) != LUA_TSTRING)
		return false;
	*name = lua_tostring(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, *node, "param2");
	*param2 = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	return true;
}

bool tillItemGroup(
		lua_State *L, std::string_view item, std::string_view group, lua_Number *value)
{
	lua_pushlstring(L, item.data(), item.size());
	lua_pushlstring(L, group.data(), group.size());
	if (!tillCallCore(L, "get_item_group", 2, 1) || !lua_isnumber(L, -1))
		return false;
	*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return true;
}

int l_tillStandingFeet(lua_State *L)
{
	if (!lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 2, "name");
	const bool clear = lua_type(L, -1) == LUA_TSTRING &&
					   std::string_view(lua_tostring(L, -1)) == "air";
	lua_pop(L, 1);
	lua_pushboolean(L, clear);
	return 1;
}

bool tillFieldArea(lua_State *L, int api, int village, int area_id, int *area)
{
	lua_pushvalue(L, village);
	lua_pushvalue(L, area_id);
	if (!tillCallApi(L, api, "area_for", 2, 1) || !lua_istable(L, -1))
		return false;
	*area = lua_gettop(L);
	lua_getfield(L, *area, "kind");
	const bool field = lua_type(L, -1) == LUA_TSTRING &&
					   std::string_view(lua_tostring(L, -1)) == "field";
	lua_pop(L, 1);
	return field;
}

bool tillStoreView(lua_State *L, int village_id, int *village)
{
	lua_createtable(L, 3, 0);
	for (const char *name : {"jobs", "residents", "resource_areas"}) {
		lua_pushstring(L, name);
		lua_rawseti(L, -2, lua_objlen(L, -2) + 1);
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, -2);
	if (!tillCallCore(L, "native_village_store_fields", 2, 1) || !lua_istable(L, -1))
		return false;
	*village = lua_gettop(L);
	return true;
}

bool tillResidentExists(lua_State *L, int village, int resident)
{
	if (!lua_toboolean(L, resident))
		return true;
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, resident);
	lua_gettable(L, -2);
	const bool exists = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	return exists;
}

bool tillAreaApproved(lua_State *L, int api, int village, int soil, int area_id)
{
	lua_pushvalue(L, village);
	lua_pushvalue(L, soil);
	lua_pushvalue(L, area_id);
	if (!tillCallApi(L, api, "in_approved_area", 3, 1))
		return false;
	const bool approved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return approved;
}

bool tillSafePosition(lua_State *L, int api, int position)
{
	lua_pushvalue(L, position);
	if (!tillCallApi(L, api, "is_safe_node_position", 1, 1))
		return false;
	const bool safe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return safe;
}

bool tillAppendJob(lua_State *L, int village_id, int job, int base)
{
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, job);
	if (!tillCallCore(L, "native_village_store_append_job", 2, 2)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushnil(L);
		return false;
	}
	const int id = lua_gettop(L) - 1;
	const int error = lua_gettop(L);
	const bool stored = lua_toboolean(L, id) != 0;
	if (stored) {
		lua_pushvalue(L, id);
		return true;
	}
	lua_pushnil(L);
	lua_pushvalue(L, error);
	return false;
}

int l_native_mob_queue_till_common(lua_State *L, bool registered_crop)
{
	const int api = lua_upvalueindex(1);
	const int base = lua_gettop(L);
	const auto finish_error = [L, base](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	if (!lua_istable(L, api) || !lua_isstring(L, 1) || !lua_istable(L, 3))
		return finish_error(registered_crop ? "no approved registered-crop field site"
											: "no approved irrigated field site");
	const int village_id = 1, area_id = 2, soil = 3;
	const int planned_index = registered_crop ? 5 : 4;
	const int resident = registered_crop ? 6 : 5;
	luaL_checkstack(L, 48, "crop till queue stack");
	int village = 0;
	if (!tillStoreView(L, village_id, &village))
		return finish_error(registered_crop ? "no approved registered-crop field site"
											: "no approved irrigated field site");
	int area = 0;
	if (!tillFieldArea(L, api, village, area_id, &area) ||
			!tillAreaApproved(L, api, village, soil, area_id) ||
			!tillSafePosition(L, api, soil) || !tillResidentExists(L, village, resident))
		return finish_error(registered_crop ? "no approved registered-crop field site"
											: "no approved irrigated field site");
	lua_getfield(L, area, "actor");
	const int actor = lua_gettop(L);
	std::string seed_name, plant_name;
	if (registered_crop) {
		if (lua_type(L, 4) != LUA_TSTRING)
			return finish_error("no approved registered-crop field site");
		seed_name = lua_tostring(L, 4);
		constexpr std::string_view prefix = "seed_";
		const size_t colon = seed_name.find(':');
		if (colon == std::string::npos || colon == 0 ||
				seed_name.find(':', colon + 1) != std::string::npos ||
				seed_name.compare(colon + 1, prefix.size(), prefix) != 0)
			return finish_error("no approved registered-crop field site");
		plant_name = seed_name.substr(colon + 1 + prefix.size());
		if (plant_name.empty() ||
				plant_name.find_first_not_of(
						"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
						std::string::npos)
			return finish_error("no approved registered-crop field site");
		lua_getglobal(L, "farming");
		if (!lua_istable(L, -1))
			return finish_error("no approved registered-crop field site");
		lua_getfield(L, -1, "registered_plants");
		if (!lua_istable(L, -1))
			return finish_error("no approved registered-crop field site");
		lua_getfield(L, -1, plant_name.c_str());
		if (!lua_istable(L, -1))
			return finish_error("no approved registered-crop field site");
		// Keep the Farming plant definition on the Lua stack while validating its
		// registered soil profile below.
	}
	if (registered_crop) {
		lua_pushvalue(L, soil);
		if (!tillCallCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1))
			return finish_error("soil or crop site is not suitable for preparation");
	} else {
		lua_pushvalue(L, soil);
		if (!tillCallApi(L, api, "default_wheat_irrigation_near", 1, 1) ||
				!lua_toboolean(L, -1))
			return finish_error("no approved irrigated field site");
		lua_pop(L, 1);
	}
	lua_Number x = 0, y = 0, z = 0;
	if (!tillReadPosition(L, soil, &x, &y, &z))
		return finish_error(registered_crop ? "no approved registered-crop field site"
											: "no approved irrigated field site");
	tillPushPosition(L, x, y + 1, z);
	const int crop = lua_gettop(L);
	if (!tillSafePosition(L, api, crop))
		return finish_error(registered_crop ? "no approved registered-crop field site"
											: "no approved irrigated field site");
	int soil_node = 0, crop_node = 0;
	std::string soil_name, crop_name;
	lua_Number soil_param2 = 0, crop_param2 = 0;
	if (!tillNode(L, soil, &soil_node, &soil_name, &soil_param2) ||
			!tillNode(L, crop, &crop_node, &crop_name, &crop_param2))
		return finish_error(registered_crop
									? "soil or crop site is not suitable for preparation"
									: "soil or crop site changed");
	lua_Number soil_group = 0;
	if (registered_crop) {
		if (soil_name == "ignore" || crop_name != "air" ||
				!tillItemGroup(L, soil_name, "soil", &soil_group) || soil_group != 1)
			return finish_error("soil or crop site is not suitable for preparation");
	} else if (soil_name == "ignore" || crop_name == "ignore" || crop_name != "air" ||
			   !tillItemGroup(L, soil_name, "soil", &soil_group) || soil_group != 1) {
		return finish_error("soil or crop site changed");
	}
	if (tillProtected(L, soil, actor) || tillProtected(L, crop, actor))
		return finish_error(registered_crop
									? "soil or crop site is not suitable for preparation"
									: "soil or crop site changed");
	lua_pushliteral(L, "");
	const int empty_actor = lua_gettop(L);
	if (tillProtected(L, soil, empty_actor) || tillProtected(L, crop, empty_actor))
		return finish_error(registered_crop
									? "soil or crop site is not suitable for preparation"
									: "soil or crop site changed");
	lua_pop(L, 1);
	int soil_profile = 0;
	std::string adapter, dry_soil, wet_soil;
	if (registered_crop) {
		lua_pushlstring(L, soil_name.data(), soil_name.size());
		if (!tillCallApi(L, api, "get_crop_soil_profile", 1, 1) || !lua_istable(L, -1))
			return finish_error("soil or crop site is not suitable for preparation");
		soil_profile = lua_gettop(L);
		for (const char *field : {"base", "dry", "wet"}) {
			lua_getfield(L, soil_profile, field);
			if (lua_type(L, -1) != LUA_TSTRING)
				return finish_error("soil or crop site is not suitable for preparation");
			std::string name = lua_tostring(L, -1);
			lua_pop(L, 1);
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "registered_nodes");
			lua_getfield(L, -1, name.c_str());
			const bool registered = lua_istable(L, -1);
			lua_pop(L, 3);
			if (!registered)
				return finish_error("soil or crop site is not suitable for preparation");
			if (std::string_view(field) == "dry")
				dry_soil = std::move(name);
			else if (std::string_view(field) == "wet")
				wet_soil = std::move(name);
		}
		lua_getfield(L, soil_profile, "adapter");
		if (lua_type(L, -1) == LUA_TSTRING)
			adapter = lua_tostring(L, -1);
		lua_pop(L, 1);
		lua_pushvalue(L, 4);
		lua_pushlstring(L, soil_name.data(), soil_name.size());
		if (!tillCallApi(L, api, "is_registered_crop_soil_suitable", 2, 1) ||
				!lua_toboolean(L, -1))
			return finish_error("soil or crop site is not suitable for preparation");
		lua_pop(L, 1);
		lua_pushvalue(L, soil);
		lua_pushlstring(L, soil_name.data(), soil_name.size());
		if (!adapter.empty())
			lua_pushlstring(L, adapter.data(), adapter.size());
		else
			lua_pushnil(L);
		if (!tillCallApi(L, api, "crop_soil_irrigated", 3, 1) || !lua_toboolean(L, -1))
			return finish_error("soil or crop site is not suitable for preparation");
		lua_pop(L, 1);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, crop);
		if (!tillCallApi(L, api, "is_default_crop_climate_suitable", 2, 1) ||
				!lua_toboolean(L, -1))
			return finish_error("soil or crop site is not suitable for preparation");
		lua_pop(L, 1);
	}
	if (lua_toboolean(L, planned_index)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, soil);
		const char *avoid_fn =
				registered_crop ? "is_till_site_avoided" : "is_till_site_avoided";
		if (!tillCallApi(L, api, avoid_fn, 2, 1) || lua_toboolean(L, -1))
			return finish_error("soil site temporarily avoided");
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "jobs");
	if (!lua_istable(L, -1))
		return finish_error("soil preparation already queued");
	const int jobs = lua_gettop(L);
	for (size_t index = 1; index <= lua_objlen(L, jobs); ++index) {
		lua_rawgeti(L, jobs, index);
		const int queued = lua_gettop(L);
		lua_getfield(L, queued, "kind");
		const bool till_job = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "prepare_soil";
		lua_pop(L, 1);
		lua_getfield(L, queued, "work_pos");
		const int queued_work = lua_gettop(L);
		const bool same = till_job && tillPositionEqual(L, queued_work, soil);
		lua_pop(L, 2);
		if (same)
			return finish_error("soil preparation already queued");
	}
	int standing = 0;
	if (!registered_crop && !lua_isnil(L, 6)) {
		lua_pushvalue(L, 6);
		const int preferred = lua_gettop(L);
		int feet = 0, floor = 0;
		std::string feet_name, floor_name;
		lua_Number feet_param2 = 0, floor_param2 = 0;
		lua_Number px = 0, py = 0, pz = 0;
		if (tillReadPosition(L, preferred, &px, &py, &pz)) {
			const bool has_feet = tillNode(L, preferred, &feet, &feet_name, &feet_param2);
			tillPushPosition(L, px, py - 1, pz);
			const int floor_pos = lua_gettop(L);
			const bool has_floor =
					tillNode(L, floor_pos, &floor, &floor_name, &floor_param2);
			bool walkable = false;
			if (has_floor) {
				lua_getglobal(L, "core");
				lua_getfield(L, -1, "registered_nodes");
				lua_getfield(L, -1, floor_name.c_str());
				if (lua_istable(L, -1)) {
					lua_getfield(L, -1, "walkable");
					walkable = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
				}
				lua_pop(L, 3);
			}
			const bool valid = has_feet && has_floor && feet_name == "air" && walkable &&
							   !tillProtected(L, preferred, actor) &&
							   !tillProtected(L, preferred, empty_actor);
			lua_pop(L, 1);
			if (valid)
				standing = preferred;
		}
		if (!standing)
			lua_pop(L, 1);
	}
	if (!standing) {
		lua_getfield(L, api, "find_standing");
		if (!lua_isfunction(L, -1))
			return finish_error("no clear standing position");
		lua_pushvalue(L, soil);
		lua_pushvalue(L, actor);
		lua_pushnil(L);
		lua_pushcfunction(L, l_tillStandingFeet);
		lua_call(L, 4, 1);
		if (!lua_istable(L, -1))
			return finish_error("no clear standing position");
		standing = lua_gettop(L);
	}
	lua_pushvalue(L, standing);
	lua_pushvalue(L, registered_crop ? soil : crop);
	if (!tillCallApi(L, api, "line_to_node_clear", 2, 1) || !lua_toboolean(L, -1))
		return finish_error("no clear standing position");
	lua_pop(L, 1);
	lua_createtable(L, 0, registered_crop ? 14 : 10);
	const int job = lua_gettop(L);
	lua_pushliteral(L, "prepare_soil");
	lua_setfield(L, job, "kind");
	lua_pushliteral(L, "farmer");
	lua_setfield(L, job, "role");
	lua_pushinteger(L, !registered_crop && lua_toboolean(L, planned_index) ? 100 : 55);
	lua_setfield(L, job, "priority");
	lua_pushvalue(L, standing);
	lua_setfield(L, job, "target");
	lua_pushvalue(L, soil);
	lua_setfield(L, job, "work_pos");
	lua_pushvalue(L, area_id);
	lua_setfield(L, job, "area_id");
	lua_createtable(L, 0, 2);
	lua_getfield(L, soil_node, "name");
	lua_setfield(L, -2, "name");
	lua_pushnumber(L, soil_param2);
	lua_setfield(L, -2, "param2");
	lua_setfield(L, job, "expected");
	lua_pushvalue(L, actor);
	lua_setfield(L, job, "actor");
	lua_pushnumber(L, 1.5);
	lua_setfield(L, job, "reach");
	lua_pushboolean(L, lua_type(L, planned_index) == LUA_TBOOLEAN &&
							   lua_toboolean(L, planned_index));
	lua_setfield(L, job, "planned");
	if (!lua_isnil(L, resident)) {
		lua_pushvalue(L, resident);
		lua_setfield(L, job, "resident");
	}
	if (registered_crop) {
		lua_pushvalue(L, 4);
		lua_setfield(L, job, "crop_seed");
		if (adapter.empty())
			lua_pushnil(L);
		else
			lua_pushlstring(L, adapter.data(), adapter.size());
		lua_setfield(L, job, "soil_adapter");
		lua_createtable(L, 0, 2);
		lua_pushlstring(L, dry_soil.data(), dry_soil.size());
		lua_setfield(L, -2, "dry");
		lua_pushlstring(L, wet_soil.data(), wet_soil.size());
		lua_setfield(L, -2, "wet");
		lua_setfield(L, job, "expected_soil_result");
	}
	if (!tillAppendJob(L, village_id, job, base))
		return 2;
	return 1;
}
} // namespace

int ModApiFmMob::l_native_mob_register_crop_till_queue(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "villager API table expected");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_queue_wheat_till, 1);
	lua_setfield(L, 1, "queue_wheat_till");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_queue_registered_crop_till, 1);
	lua_setfield(L, 1, "queue_registered_crop_till");
	return 0;
}

int ModApiFmMob::l_native_mob_queue_wheat_till(lua_State *L)
{
	return l_native_mob_queue_till_common(L, false);
}

int ModApiFmMob::l_native_mob_queue_registered_crop_till(lua_State *L)
{
	return l_native_mob_queue_till_common(L, true);
}
