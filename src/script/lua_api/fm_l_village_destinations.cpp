// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

namespace
{
struct ResourceArea
{
	std::string id;
	lua_Number min_x = 0;
	lua_Number min_y = 0;
	lua_Number min_z = 0;
	lua_Number max_x = 0;
	lua_Number max_y = 0;
	lua_Number max_z = 0;
};

bool readNumberField(lua_State *L, int table, const char *name, lua_Number *value)
{
	lua_getfield(L, table, name);
	const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
	if (valid)
		*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid;
}

bool readArea(lua_State *L, int area, int actor, ResourceArea *result)
{
	area = absolute_index(L, area);
	actor = absolute_index(L, actor);
	lua_getfield(L, area, "id");
	lua_getfield(L, area, "actor");
	lua_getfield(L, area, "kind");
	const bool usable = lua_type(L, -3) == LUA_TSTRING && lua_equal(L, -2, actor) &&
						lua_type(L, -1) == LUA_TSTRING;
	if (usable) {
		result->id = lua_tostring(L, -3);
	}
	const std::string kind = usable ? lua_tostring(L, -1) : "";
	lua_pop(L, 3);
	if (!usable || (kind != "field" && kind != "square"))
		return false;

	lua_getfield(L, area, "min");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int minimum = lua_gettop(L);
	const bool min_valid = readNumberField(L, minimum, "x", &result->min_x) &&
						   readNumberField(L, minimum, "y", &result->min_y) &&
						   readNumberField(L, minimum, "z", &result->min_z);
	lua_pop(L, 1);
	lua_getfield(L, area, "max");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int maximum = lua_gettop(L);
	const bool max_valid = readNumberField(L, maximum, "x", &result->max_x) &&
						   readNumberField(L, maximum, "y", &result->max_y) &&
						   readNumberField(L, maximum, "z", &result->max_z);
	lua_pop(L, 1);
	return min_valid && max_valid;
}

bool callApiBoolean(
		lua_State *L, int api, const char *name, const std::vector<int> &arguments)
{
	const int base = lua_gettop(L);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	lua_call(L, static_cast<int>(arguments.size()), 1);
	const bool result = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return result;
}

bool callProtected(lua_State *L, int position, const char *actor)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return true;
	}
	lua_pushvalue(L, position);
	lua_pushstring(L, actor);
	lua_call(L, 2, 1);
	const bool result = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return result;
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

bool appendWaypoint(lua_State *L, int api, int village, int result, int *count,
		const char *id, const char *label, lua_Number x, lua_Number y, lua_Number z,
		const char *actor)
{
	api = absolute_index(L, api);
	village = absolute_index(L, village);
	result = absolute_index(L, result);
	const int base = lua_gettop(L);
	lua_getfield(L, api, "find_standing");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	pushPosition(L, x, y, z);
	lua_pushstring(L, actor);
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	const int standing = lua_gettop(L);
	if (!callApiBoolean(L, api, "is_safe_node_position", {standing}) ||
			!callApiBoolean(L, api, "inside_village", {village, standing}) ||
			callProtected(L, standing, actor) || callProtected(L, standing, "")) {
		lua_settop(L, base);
		return false;
	}
	lua_createtable(L, 0, 3);
	lua_pushstring(L, id);
	lua_setfield(L, -2, "id");
	lua_pushstring(L, label);
	lua_setfield(L, -2, "label");
	lua_pushvalue(L, standing);
	lua_setfield(L, -2, "waypoint");
	lua_rawseti(L, result, ++*count);
	lua_settop(L, base);
	return true;
}

void pushVillageDestinations(lua_State *L, int village, int api)
{
	village = absolute_index(L, village);
	api = absolute_index(L, api);
	lua_newtable(L);
	const int result = lua_gettop(L);
	lua_getfield(L, api, "find_standing");
	const bool can_find_standing = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (!lua_istable(L, village) || !can_find_standing)
		return;
	lua_getfield(L, village, "setup_actor");
	const char *actor_value = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	const std::string actor(actor_value);
	lua_pop(L, 1);
	lua_getfield(L, village, "stockpile");
	const int stockpile = lua_gettop(L);
	int count = 0;
	if (lua_istable(L, stockpile)) {
		lua_getfield(L, stockpile, "x");
		lua_getfield(L, stockpile, "y");
		lua_getfield(L, stockpile, "z");
		if (lua_isnumber(L, -3) && lua_isnumber(L, -2) && lua_isnumber(L, -1))
			appendWaypoint(L, api, village, result, &count, "stockpile",
					"village stockpile", lua_tonumber(L, -3), lua_tonumber(L, -2),
					lua_tonumber(L, -1), actor.c_str());
		lua_pop(L, 3);
	}
	lua_pop(L, 1);

	lua_getfield(L, village, "entrance");
	const int entrance = lua_gettop(L);
	if (lua_istable(L, entrance)) {
		lua_getfield(L, entrance, "x");
		lua_getfield(L, entrance, "y");
		lua_getfield(L, entrance, "z");
		if (lua_isnumber(L, -3) && lua_isnumber(L, -2) && lua_isnumber(L, -1))
			appendWaypoint(L, api, village, result, &count, "entrance",
					"village entrance", lua_tonumber(L, -3), lua_tonumber(L, -2),
					lua_tonumber(L, -1), actor.c_str());
		lua_pop(L, 3);
	}
	lua_pop(L, 1);

	lua_getfield(L, village, "resource_areas");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	const int areas_table = lua_gettop(L);
	lua_getfield(L, village, "setup_actor");
	const int setup_actor = lua_gettop(L);
	std::vector<ResourceArea> fields;
	std::vector<ResourceArea> squares;
	for (std::size_t index = 1, size = lua_objlen(L, areas_table); index <= size;
			++index) {
		lua_rawgeti(L, areas_table, static_cast<lua_Integer>(index));
		if (lua_istable(L, -1)) {
			ResourceArea area;
			if (readArea(L, -1, setup_actor, &area)) {
				lua_getfield(L, -1, "kind");
				const bool field = lua_type(L, -1) == LUA_TSTRING &&
								   std::string_view(lua_tostring(L, -1)) == "field";
				lua_pop(L, 1);
				(field ? fields : squares).push_back(std::move(area));
			}
		}
		lua_pop(L, 1);
	}
	std::sort(fields.begin(), fields.end(),
			[](const ResourceArea &left, const ResourceArea &right) {
				return left.id < right.id;
			});
	std::sort(squares.begin(), squares.end(),
			[](const ResourceArea &left, const ResourceArea &right) {
				return left.id < right.id;
			});
	for (std::size_t index = 0; index < std::min<std::size_t>(2, fields.size());
			++index) {
		const ResourceArea &area = fields[index];
		const std::string id = "field_" + area.id;
		const std::string label = "field " + area.id;
		appendWaypoint(L, api, village, result, &count, id.c_str(), label.c_str(),
				area.min_x - 1, area.min_y + 1, std::floor((area.min_z + area.max_z) / 2),
				actor.c_str());
	}
	for (std::size_t index = 0; index < std::min<std::size_t>(2, squares.size());
			++index) {
		const ResourceArea &area = squares[index];
		const std::string id = "square_" + area.id;
		const std::string label = "square " + area.id;
		appendWaypoint(L, api, village, result, &count, id.c_str(), label.c_str(),
				std::floor((area.min_x + area.max_x) / 2), area.min_y,
				std::floor((area.min_z + area.max_z) / 2), actor.c_str());
	}
	lua_settop(L, result);
}

bool validDestinationId(const char *id, std::size_t length)
{
	if (length == 0 || length > 96)
		return false;
	for (std::size_t index = 0; index < length; ++index) {
		const unsigned char value = static_cast<unsigned char>(id[index]);
		if (!((value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
					(value >= '0' && value <= '9') || value == '_' || value == '-'))
			return false;
	}
	return true;
}
} // namespace

int ModApiFmVillagePlanning::l_native_village_destinations_context(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_destinations, 1);
	lua_setfield(L, 1, "get_village_destinations");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_destination, 1);
	lua_setfield(L, 1, "get_village_destination");
	return 0;
}

int ModApiFmVillagePlanning::l_native_village_destinations(lua_State *L)
{
	pushVillageDestinations(L, 1, lua_upvalueindex(1));
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_destination(lua_State *L)
{
	if (lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t length = 0;
	const char *id = lua_tolstring(L, 2, &length);
	if (!validDestinationId(id, length)) {
		lua_pushnil(L);
		return 1;
	}
	pushVillageDestinations(L, 1, lua_upvalueindex(1));
	const int destinations = lua_gettop(L);
	for (std::size_t index = 1, count = lua_objlen(L, destinations); index <= count;
			++index) {
		lua_rawgeti(L, destinations, static_cast<lua_Integer>(index));
		lua_getfield(L, -1, "id");
		const bool matches = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 2);
		lua_pop(L, 1);
		if (matches)
			return 1;
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}
