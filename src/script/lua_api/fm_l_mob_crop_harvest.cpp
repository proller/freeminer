// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <charconv>
#include <string>
#include <string_view>

namespace
{
bool cropCallCore(lua_State *L, const char *name, int arguments, int results)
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

bool cropCallApi(lua_State *L, int api, const char *name, int arguments, int results)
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

bool cropNameParts(
		std::string_view name, std::string *modname, std::string *plantname, int *stage)
{
	const size_t colon = name.find(':');
	const size_t separator = name.rfind('_');
	if (colon == std::string_view::npos || colon == 0 ||
			separator == std::string_view::npos || separator <= colon + 1 ||
			separator + 1 >= name.size() ||
			name.find(':', colon + 1) != std::string_view::npos)
		return false;
	auto valid_identifier = [](std::string_view value) {
		for (unsigned char c : value) {
			if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
						(c >= '0' && c <= '9') || c == '_' || c == '-'))
				return false;
		}
		return !value.empty();
	};
	const std::string_view mod_view = name.substr(0, colon);
	const std::string_view plant_view = name.substr(colon + 1, separator - colon - 1);
	const std::string_view stage_view = name.substr(separator + 1);
	if (!valid_identifier(mod_view) || !valid_identifier(plant_view))
		return false;
	for (char c : stage_view) {
		if (c < '0' || c > '9')
			return false;
	}
	int parsed = 0;
	const auto [end, error] = std::from_chars(
			stage_view.data(), stage_view.data() + stage_view.size(), parsed);
	if (error != std::errc{} || end != stage_view.data() + stage_view.size())
		return false;
	*modname = mod_view;
	*plantname = plant_view;
	*stage = parsed;
	return true;
}

void cropPushPosition(lua_State *L, lua_Number x, lua_Number y, lua_Number z)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool cropReadPosition(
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

bool cropItemGroup(
		lua_State *L, std::string_view item, std::string_view group, lua_Number *value)
{
	lua_pushlstring(L, item.data(), item.size());
	lua_pushlstring(L, group.data(), group.size());
	if (!cropCallCore(L, "get_item_group", 2, 1) || !lua_isnumber(L, -1))
		return false;
	*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return true;
}

bool cropNode(lua_State *L, int position, int *node, std::string *name)
{
	lua_pushvalue(L, position);
	if (!cropCallCore(L, "get_node_or_nil", 1, 1) || !lua_istable(L, -1))
		return false;
	*node = lua_gettop(L);
	lua_getfield(L, *node, "name");
	if (lua_type(L, -1) != LUA_TSTRING)
		return false;
	*name = lua_tostring(L, -1);
	lua_pop(L, 1);
	return true;
}

int l_cropStandingFeet(lua_State *L)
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
} // namespace

int ModApiFmMob::l_native_mob_register_crop_harvest_queue(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "villager API table expected");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_queue_registered_crop_harvest, 1);
	lua_setfield(L, 1, "queue_registered_crop_harvest");
	return 0;
}

int ModApiFmMob::l_native_mob_queue_registered_crop_harvest(lua_State *L)
{
	if (!lua_istable(L, lua_upvalueindex(1)))
		return luaL_error(L, "villager API table is unavailable");
	luaL_checkstack(L, 32, "registered crop harvest queue stack");
	const int base = lua_gettop(L);
	const auto fail = [L, base](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	const int api = lua_upvalueindex(1), village_id = 1, area_id = 2, soil = 3;
	if (lua_type(L, 4) != LUA_TSTRING)
		return fail("crop is not a registered mature Farming plant");
	std::string crop_name = lua_tostring(L, 4);
	std::string modname, plantname;
	int stage = 0;
	if (!cropNameParts(crop_name, &modname, &plantname, &stage))
		return fail("crop is not a registered mature Farming plant");
	lua_getglobal(L, "farming");
	if (!lua_istable(L, -1))
		return fail("crop is not a registered mature Farming plant");
	lua_getfield(L, -1, "registered_plants");
	if (!lua_istable(L, -1))
		return fail("crop is not a registered mature Farming plant");
	lua_getfield(L, -1, plantname.c_str());
	if (!lua_istable(L, -1))
		return fail("crop is not a registered mature Farming plant");
	const int plant = lua_gettop(L);
	lua_getfield(L, plant, "steps");
	const bool mature_stage = lua_isnumber(L, -1) && lua_tonumber(L, -1) == stage;
	lua_pop(L, 1);
	if (!mature_stage)
		return fail("crop is not a registered mature Farming plant");
	lua_pushvalue(L, soil);
	if (!cropCallApi(L, api, "is_safe_node_position", 1, 1) || !lua_toboolean(L, -1))
		return fail("crop is not a registered mature Farming plant");
	lua_pop(L, 1);
	const std::string seed = modname + ":seed_" + plantname;
	lua_createtable(L, 1, 0);
	lua_pushliteral(L, "resource_areas");
	lua_rawseti(L, -2, 1);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, -2);
	if (!cropCallCore(L, "native_village_store_fields", 2, 1) || !lua_istable(L, -1))
		return fail("crop is outside its approved field");
	const int village = lua_gettop(L);
	lua_pushvalue(L, village);
	lua_pushvalue(L, area_id);
	if (!cropCallApi(L, api, "area_for", 2, 1) || !lua_istable(L, -1))
		return fail("crop is outside its approved field");
	const int area = lua_gettop(L);
	lua_getfield(L, area, "kind");
	const bool field_area = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "field";
	lua_pop(L, 1);
	lua_pushvalue(L, village);
	lua_pushvalue(L, soil);
	lua_pushvalue(L, area_id);
	if (!cropCallApi(L, api, "in_approved_area", 3, 1) || !lua_toboolean(L, -1) ||
			!field_area)
		return fail("crop is outside its approved field");
	lua_pop(L, 1);
	lua_getfield(L, area, "actor");
	const int actor = lua_gettop(L);
	lua_Number x = 0, y = 0, z = 0;
	if (!cropReadPosition(L, soil, &x, &y, &z))
		return fail("crop is outside its approved field");
	cropPushPosition(L, x, y + 1, z);
	const int work = lua_gettop(L);
	if (lua_toboolean(L, 5)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, work);
		if (!cropCallApi(L, api, "is_gather_site_avoided", 2, 1) || lua_toboolean(L, -1))
			return fail("crop temporarily avoided");
		lua_pop(L, 1);
	}
	int crop_node = 0, soil_node = 0;
	std::string observed_crop, observed_soil;
	if (!cropNode(L, work, &crop_node, &observed_crop))
		return fail("crop changed or unloaded");
	if (!cropNode(L, soil, &soil_node, &observed_soil))
		return fail("crop soil is not farmable");
	if (observed_crop != crop_name)
		return fail("crop changed or unloaded");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_nodes");
	if (!lua_istable(L, -1))
		return fail("crop definition does not match the mature node");
	lua_getfield(L, -1, crop_name.c_str());
	const bool registered_node = lua_istable(L, -1);
	lua_pop(L, 3);
	lua_Number crop_group = 0;
	if (!registered_node || !cropItemGroup(L, crop_name, plantname, &crop_group))
		return fail("crop definition does not match the mature node");
	lua_getfield(L, plant, "steps");
	const lua_Number steps = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (crop_group != steps)
		return fail("crop definition does not match the mature node");
	lua_Number soil_group = 0;
	if (!cropItemGroup(L, observed_soil, "soil", &soil_group) || soil_group <= 0)
		return fail("crop soil is not farmable");
	lua_getfield(L, api, "find_standing");
	if (!lua_isfunction(L, -1))
		return fail("no safe crop harvest position");
	lua_pushvalue(L, work);
	lua_pushvalue(L, actor);
	lua_pushnil(L);
	lua_pushcfunction(L, l_cropStandingFeet);
	lua_call(L, 4, 1);
	if (!lua_istable(L, -1))
		return fail("no safe crop harvest position");
	const int standing = lua_gettop(L);
	lua_pushvalue(L, standing);
	lua_pushvalue(L, work);
	if (!cropCallApi(L, api, "line_to_node_clear", 2, 1) || !lua_toboolean(L, -1))
		return fail("no safe crop harvest position");
	lua_pop(L, 1);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	lua_pushlstring(L, seed.data(), seed.size());
	if (!cropCallApi(L, api, "find_unreserved_stockpile_slot", 3, 1) ||
			!lua_toboolean(L, -1))
		return fail("no reserved seed or field");
	const int seed_index = lua_gettop(L);
	lua_createtable(L, 0, 4);
	lua_pushliteral(L, "crop");
	lua_setfield(L, -2, "adapter");
	lua_pushliteral(L, "farmer");
	lua_setfield(L, -2, "role");
	lua_pushlstring(L, seed.data(), seed.size());
	lua_setfield(L, -2, "seed");
	lua_createtable(L, 0, 3);
	lua_pushlstring(L, crop_name.data(), crop_name.size());
	lua_setfield(L, -2, "crop_node");
	lua_pushlstring(L, observed_soil.data(), observed_soil.size());
	lua_setfield(L, -2, "soil_node");
	lua_createtable(L, 0, 3);
	lua_pushvalue(L, seed_index);
	lua_setfield(L, -2, "index");
	lua_pushlstring(L, seed.data(), seed.size());
	lua_setfield(L, -2, "name");
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "count");
	lua_setfield(L, -2, "sapling_reservation");
	lua_setfield(L, -2, "fields");
	const int managed = lua_gettop(L);
	lua_getfield(L, crop_node, "name");
	const int expected_name = lua_gettop(L);
	lua_getfield(L, api, "queue_gather");
	if (!lua_isfunction(L, -1))
		return fail("could not queue crop harvest");
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, area_id);
	lua_pushvalue(L, work);
	lua_pushvalue(L, standing);
	lua_pushvalue(L, expected_name);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, expected_name);
	lua_pushvalue(L, managed);
	lua_call(L, 8, 1);
	if (!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	const int job_id = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, job_id);
	if (!cropCallCore(L, "native_village_store_job", 2, 1))
		lua_pushnil(L);
	const int job = lua_gettop(L);
	lua_pushvalue(L, job);
	lua_pushvalue(L, job_id);
	return 2;
}
