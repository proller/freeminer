// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "common/c_converter.h"
#include "gamedef.h"
#include "map.h"
#include "nodedef.h"
#include "serverenvironment.h"

namespace
{
int absolute_index(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

bool push_core_function(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}

bool call_function(
		lua_State *L, int function, std::initializer_list<int> arguments, int results)
{
	function = absolute_index(L, function);
	lua_pushvalue(L, function);
	for (int argument : arguments)
		lua_pushvalue(L, absolute_index(L, argument));
	return lua_pcall(L, static_cast<int>(arguments.size()), results, 0) == 0;
}

std::string field_text(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	std::size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	std::string result = value ? std::string(value, length) : std::string();
	lua_pop(L, 1);
	return result;
}

double field_number(lua_State *L, int table, const char *name, double fallback)
{
	lua_getfield(L, table, name);
	const double result = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : fallback;
	lua_pop(L, 1);
	return result;
}

bool gate_points_to(lua_State *L, std::string_view from, std::string_view to)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "registered_nodes");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, std::string(from).c_str());
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "_gate");
	std::size_t length = 0;
	const char *gate = lua_tolstring(L, -1, &length);
	const bool result = gate && std::string_view(gate, length) == to;
	lua_settop(L, base);
	return result;
}

int group_value(const ContentFeatures &features, const char *name)
{
	const auto found = features.groups.find(name);
	return found == features.groups.end() ? 0 : found->second;
}

void push_table_copy(lua_State *L, int index)
{
	index = index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
	lua_newtable(L);
	const int copy = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, index) != 0) {
		lua_pushvalue(L, -2);
		lua_pushvalue(L, -2);
		lua_settable(L, copy);
		lua_pop(L, 1);
	}
}

void push_position(lua_State *L, const v3pos_t &position)
{
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, position.X);
	lua_setfield(L, -2, "x");
	lua_pushinteger(L, position.Y);
	lua_setfield(L, -2, "y");
	lua_pushinteger(L, position.Z);
	lua_setfield(L, -2, "z");
}

bool build_cell_matches(lua_State *L, int step, const v3pos_t &position, Map &map,
		const NodeDefManager *ndef)
{
	step = step > 0 ? step : lua_gettop(L) + step + 1;
	const MapNode node = map.getNodeTry(position);
	if (node.getContent() == CONTENT_IGNORE)
		return false;
	const ContentFeatures &actual = ndef->get(node);
	const bool door = [&]() {
		lua_getfield(L, step, "door");
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	}();
	if (door) {
		const std::string_view name(actual.name);
		const bool wooden_door = name.size() == 17 &&
								 name.substr(0, 16) == "doors:door_wood_" &&
								 name[16] >= 'a' && name[16] <= 'd';
		if (!wooden_door || node.getParam2() > 3)
			return false;
		const MapNode upper = map.getNodeTry(position + v3pos_t(0, 1, 0));
		return upper.getContent() != CONTENT_IGNORE &&
			   ndef->get(upper).name == "doors:hidden";
	}
	lua_getfield(L, step, "node");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int expected_node = lua_gettop(L);
	const std::string expected_name = field_text(L, expected_node, "name");
	if (expected_name.empty()) {
		lua_pop(L, 1);
		return false;
	}
	const double expected_param2 = field_number(L, expected_node, "param2", 0.0);
	const std::string item = field_text(L, step, "item");
	bool matches = false;
	if (item == "default:torch") {
		std::string_view expected_torch;
		if (expected_param2 == 0.0)
			expected_torch = "default:torch_ceiling";
		else if (expected_param2 == 1.0)
			expected_torch = "default:torch";
		else if (expected_param2 >= 2.0 && expected_param2 <= 5.0 &&
				 std::floor(expected_param2) == expected_param2)
			expected_torch = "default:torch_wall";
		matches = !expected_torch.empty() && actual.name == expected_torch &&
				  node.getParam2() == expected_param2;
	} else if (expected_name == "default:water_source") {
		if (actual.name == "default:water_flowing") {
			lua_pop(L, 1);
			return true;
		}
		matches = actual.name == expected_name;
	} else if (expected_name == "default:river_water_source") {
		if (actual.name == "default:river_water_flowing") {
			lua_pop(L, 1);
			return true;
		}
		matches = actual.name == expected_name;
	} else {
		matches = actual.name == expected_name ||
				  (expected_name == "default:furnace" &&
						  actual.name == "default:furnace_active");
		if (!matches && group_value(ndef->get(expected_name), "fence") > 0 &&
				group_value(actual, "fence") > 0) {
			matches = gate_points_to(L, expected_name, actual.name) &&
					  gate_points_to(L, actual.name, expected_name);
		}
	}
	if (matches) {
		lua_getfield(L, step, "bed");
		const bool bed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (bed)
			matches = group_value(actual, "bed") == 1 && node.getParam2() <= 3;
		else
			matches = node.getParam2() == expected_param2;
	}
	lua_pop(L, 1);
	return matches;
}

bool valid_content_name(std::string_view name)
{
	const auto valid_part = [](std::string_view part) {
		if (part.empty())
			return false;
		for (const unsigned char character : part) {
			if (!(std::isalnum(character) || character == '_' || character == '-'))
				return false;
		}
		return true;
	};
	const std::size_t separator = name.find(':');
	return separator != std::string_view::npos &&
		   name.find(':', separator + 1) == std::string_view::npos &&
		   valid_part(name.substr(0, separator)) &&
		   valid_part(name.substr(separator + 1));
}

bool read_template_position(
		lua_State *L, int index, bool fractional, std::array<double, 3> &position)
{
	index = index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
	if (!lua_istable(L, index))
		return false;
	const char *axes[] = {"x", "y", "z"};
	for (int axis = 0; axis < 3; ++axis) {
		lua_getfield(L, index, axes[axis]);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1)) &&
				lua_tonumber(L, -1) >= -300000.0 && lua_tonumber(L, -1) <= 300000.0 &&
				(fractional || std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1));
		if (valid)
			position[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

void push_template_position(lua_State *L, const std::array<double, 3> &position)
{
	lua_createtable(L, 0, 3);
	const char *axes[] = {"x", "y", "z"};
	for (int axis = 0; axis < 3; ++axis) {
		lua_pushnumber(L, position[axis]);
		lua_setfield(L, -2, axes[axis]);
	}
}

bool registered_name(lua_State *L, int registry, const std::string &name)
{
	registry = registry > 0 || registry <= LUA_REGISTRYINDEX
					   ? registry
					   : lua_gettop(L) + registry + 1;
	lua_getfield(L, registry, name.c_str());
	const bool exists = lua_istable(L, -1);
	lua_pop(L, 1);
	return exists;
}
} // namespace

int ModApiFmMob::l_native_mob_build_cell_matches(lua_State *L)
{
	luaL_checkstack(L, 16, "native build cell match stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t position = read_v3pos(L, 2);
	const bool matches =
			build_cell_matches(L, 1, position, env->getMap(), env->getGameDef()->ndef());
	lua_pushboolean(L, matches);
	return 1;
}

int ModApiFmMob::l_native_mob_missing_build_step(lua_State *L)
{
	luaL_checkstack(L, 20, "native missing build step stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t count = lua_objlen(L, 1);
	if (count > 512)
		return luaL_error(L, "native build step scan exceeds 512 entries");
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1))
			return luaL_error(L, "native build step scan entry is malformed");
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "approved");
		const bool approved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!approved) {
			lua_getfield(L, entry, "step");
			const int step = lua_gettop(L);
			if (!lua_istable(L, step))
				return luaL_error(L, "native build step definition is malformed");
			lua_getfield(L, entry, "pos");
			if (!lua_istable(L, -1))
				return luaL_error(L, "native build step position is malformed");
			const v3pos_t position = read_v3pos(L, -1);
			lua_pop(L, 1);
			const bool matches = build_cell_matches(L, step, position, map, ndef);
			lua_pop(L, 1);
			if (!matches) {
				lua_getfield(L, entry, "index");
				if (lua_type(L, -1) != LUA_TNUMBER ||
						!std::isfinite(lua_tonumber(L, -1)) ||
						lua_tonumber(L, -1) < 1.0 ||
						std::floor(lua_tonumber(L, -1)) != lua_tonumber(L, -1))
					return luaL_error(L, "native build step index is malformed");
				return 1;
			}
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_build_template_summary(lua_State *L)
{
	luaL_checkstack(L, 24, "native build template summary stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 1);
	if (count == 0 || count > 64)
		return luaL_error(L, "native build template step count is invalid");
	const double rotation = lua_isnumber(L, 2) ? lua_tonumber(L, 2) : 0.0;
	const bool rotate_90 = rotation == 90.0;
	const bool rotate_180 = rotation == 180.0;
	const bool rotate_270 = rotation == 270.0;
	v3pos_t minimum;
	v3pos_t maximum;
	lua_newtable(L);
	const int bounds = lua_gettop(L);
	lua_newtable(L);
	const int materials = lua_gettop(L);
	lua_newtable(L);
	const int planned = lua_gettop(L);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1))
			return luaL_error(L, "native build template step is malformed");
		const int step = lua_gettop(L);
		lua_getfield(L, step, "pos");
		if (!lua_istable(L, -1))
			return luaL_error(L, "native build template position is malformed");
		v3pos_t position = read_v3pos(L, -1);
		lua_pop(L, 1);
		if (rotate_90)
			position = v3pos_t(-position.Z, position.Y, position.X);
		else if (rotate_180)
			position = v3pos_t(-position.X, position.Y, -position.Z);
		else if (rotate_270)
			position = v3pos_t(position.Z, position.Y, -position.X);
		const std::string position_key = std::to_string(position.X) + ":" +
										 std::to_string(position.Y) + ":" +
										 std::to_string(position.Z);
		lua_pushlstring(L, position_key.data(), position_key.size());
		lua_pushinteger(L, static_cast<lua_Integer>(i));
		lua_settable(L, planned);
		if (i == 1) {
			minimum = maximum = position;
		} else {
			minimum.X = std::min(minimum.X, position.X);
			minimum.Y = std::min(minimum.Y, position.Y);
			minimum.Z = std::min(minimum.Z, position.Z);
			maximum.X = std::max(maximum.X, position.X);
			maximum.Y = std::max(maximum.Y, position.Y);
			maximum.Z = std::max(maximum.Z, position.Z);
		}
		lua_getfield(L, step, "item");
		if (lua_type(L, -1) != LUA_TSTRING)
			return luaL_error(L, "native build template item is malformed");
		lua_pushvalue(L, -1);
		lua_gettable(L, materials);
		const lua_Number quantity = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_pushnumber(L, quantity + 1.0);
		lua_settable(L, materials);
		lua_pop(L, 1);
	}
	const char *axes[] = {"x", "y", "z"};
	const pos_t lower[] = {minimum.X, minimum.Y, minimum.Z};
	const pos_t upper[] = {maximum.X, maximum.Y, maximum.Z};
	for (int axis = 0; axis < 3; ++axis) {
		const std::string min_key = std::string("min_") + axes[axis];
		const std::string max_key = std::string("max_") + axes[axis];
		lua_pushstring(L, min_key.c_str());
		lua_pushinteger(L, lower[axis]);
		lua_settable(L, bounds);
		lua_pushstring(L, max_key.c_str());
		lua_pushinteger(L, upper[axis]);
		lua_settable(L, bounds);
	}
	return 3;
}

int ModApiFmMob::l_native_mob_rotate_build_position(lua_State *L)
{
	luaL_checkstack(L, 8, "native build position rotation stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	const v3pos_t original = read_v3pos(L, 1);
	const double rotation = lua_isnumber(L, 2) ? lua_tonumber(L, 2) : 0.0;
	v3pos_t rotated = original;
	if (rotation == 90.0)
		rotated = v3pos_t(-original.Z, original.Y, original.X);
	else if (rotation == 180.0)
		rotated = v3pos_t(-original.X, original.Y, -original.Z);
	else if (rotation == 270.0)
		rotated = v3pos_t(original.Z, original.Y, -original.X);
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, rotated.X);
	lua_setfield(L, -2, "x");
	lua_pushinteger(L, rotated.Y);
	lua_setfield(L, -2, "y");
	lua_pushinteger(L, rotated.Z);
	lua_setfield(L, -2, "z");
	return 1;
}

int ModApiFmMob::l_native_mob_oriented_build_step(lua_State *L)
{
	luaL_checkstack(L, 24, "native oriented build step stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	const int base = lua_gettop(L);
	const double rotation = lua_isnumber(L, 2) ? lua_tonumber(L, 2) : 0.0;
	auto return_original = [&]() {
		lua_settop(L, base);
		lua_pushvalue(L, 1);
		return 1;
	};
	if (rotation == 0.0)
		return return_original();
	lua_getfield(L, 1, "node");
	if (!lua_istable(L, -1))
		return return_original();
	const int node = lua_gettop(L);
	const std::string name = field_text(L, node, "name");
	const double param2 = field_number(L, node, "param2", 0.0);
	if (name.empty() || param2 < 0.0 || param2 > 3.0)
		return return_original();
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1))
		return return_original();
	lua_getfield(L, -1, "registered_nodes");
	if (!lua_istable(L, -1))
		return return_original();
	lua_getfield(L, -1, name.c_str());
	if (!lua_istable(L, -1))
		return return_original();
	lua_getfield(L, -1, "paramtype2");
	const bool facedir = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "facedir";
	lua_pop(L, 1);
	if (!facedir)
		return return_original();
	const int core = lua_gettop(L) - 2;
	lua_getfield(L, core, "facedir_to_dir");
	if (!lua_isfunction(L, -1))
		return return_original();
	lua_pushnumber(L, param2);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
		return return_original();
	v3pos_t direction = read_v3pos(L, -1);
	if (rotation == 90.0)
		direction = v3pos_t(-direction.Z, direction.Y, direction.X);
	else if (rotation == 180.0)
		direction = v3pos_t(-direction.X, direction.Y, -direction.Z);
	else if (rotation == 270.0)
		direction = v3pos_t(direction.Z, direction.Y, -direction.X);
	else
		return return_original();
	lua_pop(L, 1);
	lua_getfield(L, core, "dir_to_facedir");
	lua_Number oriented_param2 = param2;
	if (lua_isfunction(L, -1)) {
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, direction.X);
		lua_setfield(L, -2, "x");
		lua_pushinteger(L, direction.Y);
		lua_setfield(L, -2, "y");
		lua_pushinteger(L, direction.Z);
		lua_setfield(L, -2, "z");
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_isnumber(L, -1))
			return return_original();
		oriented_param2 = lua_tonumber(L, -1);
	} else {
		lua_pop(L, 1);
		bool matched = false;
		for (int candidate = 0; candidate < 4; ++candidate) {
			lua_getfield(L, core, "facedir_to_dir");
			if (!lua_isfunction(L, -1))
				return return_original();
			lua_pushinteger(L, candidate);
			if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
				return return_original();
			const v3pos_t candidate_direction = read_v3pos(L, -1);
			lua_pop(L, 1);
			if (candidate_direction == direction) {
				oriented_param2 = candidate;
				matched = true;
				break;
			}
		}
		if (!matched)
			return return_original();
	}
	lua_settop(L, base);
	push_table_copy(L, 1);
	const int result = lua_gettop(L);
	lua_getfield(L, 1, "node");
	push_table_copy(L, -1);
	lua_remove(L, -2);
	lua_pushnumber(L, oriented_param2);
	lua_setfield(L, -2, "param2");
	lua_setfield(L, result, "node");
	return 1;
}

int ModApiFmMob::l_native_mob_build_template_cells(lua_State *L)
{
	luaL_checkstack(L, 24, "native build template cells stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 1);
	if (count == 0 || count > 64)
		return luaL_error(L, "native build template step count is invalid");
	const double rotation = lua_isnumber(L, 2) ? lua_tonumber(L, 2) : 0.0;
	lua_newtable(L);
	const int result = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_oriented_build_step");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native build step orientation is unavailable");
	const int orient = lua_gettop(L);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1))
			return luaL_error(L, "native build template step is malformed");
		const int step = lua_gettop(L);
		lua_getfield(L, step, "pos");
		if (!lua_istable(L, -1))
			return luaL_error(L, "native build template position is malformed");
		v3pos_t position = read_v3pos(L, -1);
		lua_pop(L, 1);
		if (rotation == 90.0)
			position = v3pos_t(-position.Z, position.Y, position.X);
		else if (rotation == 180.0)
			position = v3pos_t(-position.X, position.Y, -position.Z);
		else if (rotation == 270.0)
			position = v3pos_t(position.Z, position.Y, -position.X);
		lua_pushvalue(L, orient);
		lua_pushvalue(L, step);
		lua_pushnumber(L, rotation);
		if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
			return luaL_error(L, "native build step orientation failed");
		const int oriented = lua_gettop(L);
		lua_newtable(L);
		const int cell = lua_gettop(L);
		push_position(L, position);
		lua_setfield(L, cell, "pos");
		lua_getfield(L, oriented, "item");
		lua_setfield(L, cell, "item");
		lua_getfield(L, oriented, "node");
		if (lua_istable(L, -1)) {
			push_table_copy(L, -1);
			lua_remove(L, -2);
			lua_setfield(L, cell, "node");
		} else {
			lua_pop(L, 1);
		}
		const char *boolean_fields[] = {"bed", "door"};
		for (const char *field : boolean_fields) {
			lua_getfield(L, oriented, field);
			const bool enabled =
					lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_pushboolean(L, enabled);
			lua_setfield(L, cell, field);
		}
		const std::string key = std::to_string(position.X) + ":" +
								std::to_string(position.Y) + ":" +
								std::to_string(position.Z);
		lua_pushlstring(L, key.data(), key.size());
		lua_pushvalue(L, cell);
		lua_settable(L, result);
		lua_pop(L, 3);
	}
	lua_remove(L, orient);
	lua_remove(L, orient - 1);
	return 1;
}

int ModApiFmMob::l_native_mob_stable_build_support(lua_State *L)
{
	luaL_checkstack(L, 12, "native stable build support stack");
	if (!lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const char *axes[] = {"x", "y", "z"};
	for (const char *axis : axes) {
		lua_getfield(L, 3, axis);
		const bool safe =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1)) &&
				lua_tonumber(L, -1) >= -32767.0 && lua_tonumber(L, -1) <= 32766.0;
		lua_pop(L, 1);
		if (!safe) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t position = read_v3pos(L, 3);
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	auto stable_solid = [ndef](const MapNode &node) {
		if (node.getContent() == CONTENT_IGNORE)
			return false;
		const ContentFeatures &features = ndef->get(node);
		return features.walkable && features.damage_per_second <= 0.0f;
	};
	const MapNode ground = map.getNodeTry(position);
	if (!stable_solid(ground)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const ContentFeatures &ground_features = ndef->get(ground);
	if (ground_features.liquid_type == LIQUID_NONE) {
		lua_pushboolean(L, true);
		return 1;
	}
	if (ground_features.name != "default:dirt" ||
			group_value(ground_features, "crumbly") <= 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	for (pos_t depth = 1; depth <= 8; ++depth) {
		if (position.Y - depth < -32767) {
			lua_pushboolean(L, false);
			return 1;
		}
		const MapNode lower = map.getNodeTry(position - v3pos_t(0, depth, 0));
		if (!stable_solid(lower)) {
			lua_pushboolean(L, false);
			return 1;
		}
		const ContentFeatures &features = ndef->get(lower);
		if (features.liquid_type == LIQUID_NONE) {
			lua_pushboolean(L, true);
			return 1;
		}
		if (features.name != "default:dirt" || group_value(features, "crumbly") <= 0) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_safe_node_position(lua_State *L)
{
	bool safe = lua_istable(L, 1);
	const char *axes[] = {"x", "y", "z"};
	for (const char *axis : axes) {
		if (!safe)
			break;
		lua_getfield(L, 1, axis);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
						   lua_tonumber(L, -1) >= -32767.0 &&
						   lua_tonumber(L, -1) <= 32766.0;
		lua_pop(L, 1);
		safe = valid;
	}
	lua_pushboolean(L, safe);
	return 1;
}

int ModApiFmMob::l_native_mob_safe_road_surface(lua_State *L)
{
	luaL_checkstack(L, 8, "native safe road surface stack");
	if (!lua_istable(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string name = field_text(L, 1, "name");
	if (name.empty() || name == "ignore") {
		lua_pushboolean(L, false);
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const content_t content = ndef->getId(name);
	if (content == CONTENT_IGNORE) {
		lua_pushboolean(L, false);
		return 1;
	}
	const ContentFeatures &features = ndef->get(content);
	const bool safe = features.walkable && features.liquid_type == LIQUID_NONE &&
					  features.damage_per_second <= 0.0f &&
					  group_value(features, "water") <= 0 &&
					  group_value(features, "lava") <= 0;
	lua_pushboolean(L, safe);
	return 1;
}

int ModApiFmMob::l_native_mob_object_intersects_box(lua_State *L)
{
	luaL_checkstack(L, 24, "native object box intersection stack");
	const int base = lua_gettop(L);
	auto finish = [&](bool intersects) {
		lua_settop(L, base);
		lua_pushboolean(L, intersects);
		return 1;
	};
	if (!lua_istable(L, 1))
		return finish(true);
	lua_getfield(L, 1, "min");
	if (!lua_istable(L, -1))
		return finish(true);
	const int minimum_table = lua_gettop(L);
	lua_getfield(L, 1, "max");
	if (!lua_istable(L, -1))
		return finish(true);
	const int maximum_table = lua_gettop(L);
	const char *axes[] = {"x", "y", "z"};
	double minimum[3] = {};
	double maximum[3] = {};
	for (int axis = 0; axis < 3; ++axis) {
		lua_getfield(L, minimum_table, axes[axis]);
		const bool valid_min = lua_type(L, -1) == LUA_TNUMBER &&
							   std::isfinite(lua_tonumber(L, -1)) &&
							   std::abs(lua_tonumber(L, -1)) < 1000000000.0;
		if (valid_min)
			minimum[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, maximum_table, axes[axis]);
		const bool valid_max = lua_type(L, -1) == LUA_TNUMBER &&
							   std::isfinite(lua_tonumber(L, -1)) &&
							   std::abs(lua_tonumber(L, -1)) < 1000000000.0;
		if (valid_max)
			maximum[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid_min || !valid_max)
			return finish(true);
	}
	const double dx = maximum[0] - minimum[0];
	const double dy = maximum[1] - minimum[1];
	const double dz = maximum[2] - minimum[2];
	const double radius = std::sqrt(dx * dx + dy * dy + dz * dz) * 0.5 + 1.0;
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_objects_inside_radius");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return finish(true);
	lua_createtable(L, 0, 3);
	for (int axis = 0; axis < 3; ++axis) {
		lua_pushnumber(L, (minimum[axis] + maximum[axis]) * 0.5);
		lua_setfield(L, -2, axes[axis]);
	}
	lua_pushnumber(L, radius);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
		return finish(true);
	const int objects = lua_gettop(L);
	const std::size_t count = lua_objlen(L, objects);
	if (count > 64)
		return finish(true);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, objects, static_cast<int>(i));
		const int object = lua_gettop(L);
		if (lua_isnil(L, object)) {
			lua_pop(L, 1);
			break;
		}
		if (!lua_isnil(L, 2) && lua_rawequal(L, object, 2)) {
			lua_pop(L, 1);
			continue;
		}
		if (!lua_istable(L, object) && !lua_isuserdata(L, object))
			return finish(true);
		lua_getfield(L, object, "get_pos");
		if (!lua_isfunction(L, -1))
			return finish(true);
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return finish(true);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		if (!lua_istable(L, -1))
			return finish(true);
		const int position = lua_gettop(L);
		double object_position[3] = {};
		for (int axis = 0; axis < 3; ++axis) {
			lua_getfield(L, position, axes[axis]);
			const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
							   std::isfinite(lua_tonumber(L, -1)) &&
							   std::abs(lua_tonumber(L, -1)) < 1000000000.0;
			if (valid)
				object_position[axis] = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!valid)
				return finish(true);
		}
		lua_getfield(L, object, "get_properties");
		if (!lua_isfunction(L, -1))
			return finish(true);
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return finish(true);
		const int properties = lua_gettop(L);
		if (lua_istable(L, properties))
			lua_getfield(L, properties, "collisionbox");
		else
			lua_pushnil(L);
		double collision[6] = {-0.25, -0.25, -0.25, 0.25, 0.25, 0.25};
		if (lua_istable(L, -1) && lua_objlen(L, -1) >= 6) {
			bool valid = true;
			for (int component = 0; component < 6; ++component) {
				lua_rawgeti(L, -1, component + 1);
				valid = valid && lua_type(L, -1) == LUA_TNUMBER &&
						std::isfinite(lua_tonumber(L, -1)) &&
						std::abs(lua_tonumber(L, -1)) < 1000000000.0;
				if (valid)
					collision[component] = lua_tonumber(L, -1);
				lua_pop(L, 1);
			}
			valid = valid && collision[0] <= collision[3] &&
					collision[1] <= collision[4] && collision[2] <= collision[5];
			if (!valid) {
				collision[0] = collision[1] = collision[2] = -0.25;
				collision[3] = collision[4] = collision[5] = 0.25;
			}
		}
		lua_pop(L, 1);
		const bool intersects = object_position[0] + collision[3] > minimum[0] &&
								object_position[0] + collision[0] < maximum[0] &&
								object_position[1] + collision[4] > minimum[1] &&
								object_position[1] + collision[1] < maximum[1] &&
								object_position[2] + collision[5] > minimum[2] &&
								object_position[2] + collision[2] < maximum[2];
		if (intersects)
			return finish(true);
		lua_pop(L, 3);
	}
	return finish(false);
}

int ModApiFmMob::l_native_mob_body_intersects_nodes(lua_State *L)
{
	luaL_checkstack(L, 24, "native mob body intersection stack");
	const int base = lua_gettop(L);
	auto finish = [&](bool intersects) {
		lua_settop(L, base);
		lua_pushboolean(L, intersects);
		return 1;
	};
	if (!lua_istable(L, 1) || !lua_istable(L, 2))
		return finish(false);
	const int position = 1;
	const int box = 2;
	const char *axes[] = {"x", "y", "z"};
	double center[3] = {};
	double body_min[3] = {};
	double body_max[3] = {};
	for (int axis = 0; axis < 3; ++axis) {
		lua_getfield(L, position, axes[axis]);
		const bool center_valid =
				lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		if (center_valid)
			center[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, box, axis + 1);
		const bool minimum_valid =
				lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		if (minimum_valid)
			body_min[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, box, axis + 4);
		const bool maximum_valid =
				lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		if (maximum_valid)
			body_max[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!center_valid || !minimum_valid || !maximum_valid ||
				body_min[axis] > body_max[axis])
			return finish(false);
	}
	int first[3] = {};
	int last[3] = {};
	for (int axis = 0; axis < 3; ++axis) {
		const double first_node = std::floor(center[axis] + body_min[axis] + 0.5);
		const double last_node = std::floor(center[axis] + body_max[axis] + 0.5);
		if (first_node > 32766.0 || last_node < -32767.0)
			return finish(false);
		first[axis] = static_cast<int>(std::max(first_node, -32767.0));
		last[axis] = static_cast<int>(std::min(last_node, 32766.0));
	}
	if (!push_core_function(L, "get_node_or_nil"))
		return finish(false);
	const int get_node = lua_gettop(L);
	if (!push_core_function(L, "get_node_boxes"))
		return finish(false);
	const int get_boxes = lua_gettop(L);
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "registered_nodes");
	const int definitions = lua_gettop(L);
	if (!lua_istable(L, definitions))
		return finish(false);
	for (int x = first[0]; x <= last[0]; ++x) {
		for (int y = first[1]; y <= last[1]; ++y) {
			for (int z = first[2]; z <= last[2]; ++z) {
				lua_createtable(L, 0, 3);
				const int node_position = lua_gettop(L);
				lua_pushinteger(L, x);
				lua_setfield(L, node_position, "x");
				lua_pushinteger(L, y);
				lua_setfield(L, node_position, "y");
				lua_pushinteger(L, z);
				lua_setfield(L, node_position, "z");
				if (!call_function(L, get_node, {node_position}, 1))
					return finish(false);
				if (!lua_istable(L, -1)) {
					lua_pop(L, 2);
					continue;
				}
				const int node = lua_gettop(L);
				lua_getfield(L, node, "name");
				const bool has_name = lua_type(L, -1) == LUA_TSTRING;
				if (has_name) {
					lua_pushvalue(L, -1);
					lua_gettable(L, definitions);
					lua_remove(L, -2);
				} else {
					lua_pop(L, 1);
					lua_pushnil(L);
				}
				if (!has_name || !lua_istable(L, -1)) {
					lua_pop(L, 3);
					continue;
				}
				const int definition = lua_gettop(L);
				lua_getfield(L, definition, "walkable");
				const bool walkable = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				lua_pop(L, 1);
				if (!walkable) {
					lua_pop(L, 2);
					continue;
				}
				lua_pushliteral(L, "collision_box");
				const int box_type = lua_gettop(L);
				if (!call_function(L, get_boxes, {box_type, node_position, node}, 1) ||
						!lua_istable(L, -1)) {
					return finish(false);
				}
				lua_remove(L, box_type);
				const int collisions = lua_gettop(L);
				for (std::size_t index = 1; index <= lua_objlen(L, collisions); ++index) {
					lua_rawgeti(L, collisions, static_cast<int>(index));
					const int collision = lua_gettop(L);
					double collision_min[3] = {};
					double collision_max[3] = {};
					bool valid = true;
					for (int axis = 0; axis < 3; ++axis) {
						lua_rawgeti(L, collision, axis + 1);
						valid = valid && lua_isnumber(L, -1);
						if (lua_isnumber(L, -1))
							collision_min[axis] = lua_tonumber(L, -1);
						lua_pop(L, 1);
						lua_rawgeti(L, collision, axis + 4);
						valid = valid && lua_isnumber(L, -1);
						if (lua_isnumber(L, -1))
							collision_max[axis] = lua_tonumber(L, -1);
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
					if (valid && center[0] + body_min[0] - x < collision_max[0] - 0.02 &&
							center[0] + body_max[0] - x > collision_min[0] + 0.02 &&
							center[1] + body_min[1] - y < collision_max[1] - 0.02 &&
							center[1] + body_max[1] - y > collision_min[1] + 0.02 &&
							center[2] + body_min[2] - z < collision_max[2] - 0.02 &&
							center[2] + body_max[2] - z > collision_min[2] + 0.02)
						return finish(true);
				}
				lua_pop(L, 3);
			}
		}
	}
	return finish(false);
}

int ModApiFmMob::l_native_mob_bed_standing(lua_State *L)
{
	luaL_checkstack(L, 24, "native bed standing stack");
	const int base = lua_gettop(L);
	auto fail = [&](const char *reason) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, reason);
		return 2;
	};
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const char *actor_value = lua_tostring(L, 2);
	const std::string actor = actor_value ? actor_value : "";
	const char *axes[] = {"x", "y", "z"};
	for (const char *axis : axes) {
		lua_getfield(L, 1, axis);
		const bool safe =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1)) &&
				lua_tonumber(L, -1) >= -32767.0 && lua_tonumber(L, -1) <= 32766.0;
		lua_pop(L, 1);
		if (!safe)
			return fail("bed is missing");
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env)
		return fail("bed is missing");
	const v3pos_t position = read_v3pos(L, 1);
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const MapNode bed = map.getNodeTry(position);
	if (bed.getContent() == CONTENT_IGNORE || ndef->get(bed).getGroup("bed") != 1)
		return fail("bed is missing");
	auto protected_at = [&](const v3pos_t &pos) {
		const int callback_base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "is_protected");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, callback_base);
			return true;
		}
		push_position(L, pos);
		lua_pushlstring(L, actor.data(), actor.size());
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_settop(L, callback_base);
			return true;
		}
		const bool protected_node = lua_toboolean(L, -1) != 0;
		lua_settop(L, callback_base);
		return protected_node;
	};
	if (protected_at(position))
		return fail("bed is missing");
	const ContentFeatures &bed_features = ndef->get(bed);
	if (bed_features.name == "beds:bed_bottom") {
		const int callback_base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "facedir_to_dir");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1))
			return fail("bed pair or shelter is incomplete");
		lua_pushinteger(L, bed.getParam2());
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
			return fail("bed pair or shelter is incomplete");
		const v3pos_t direction = read_v3pos(L, -1);
		lua_settop(L, callback_base);
		const v3pos_t head_pos = position + direction;
		if (head_pos.X < -32767 || head_pos.X > 32766 || head_pos.Y < -32767 ||
				head_pos.Y > 32766 || head_pos.Z < -32767 || head_pos.Z > 32766)
			return fail("bed pair or shelter is incomplete");
		const MapNode head = map.getNodeTry(head_pos);
		if (head.getContent() == CONTENT_IGNORE || ndef->get(head).getGroup("bed") != 2 ||
				head.getParam2() != bed.getParam2() || protected_at(head_pos))
			return fail("bed pair or shelter is incomplete");
		if (!lua_isnil(L, 3)) {
			const int inside_base = lua_gettop(L);
			lua_getfield(L, 4, "inside_village");
			if (!lua_isfunction(L, -1)) {
				lua_settop(L, inside_base);
				return fail("bed pair or shelter is incomplete");
			}
			lua_pushvalue(L, 3);
			push_position(L, head_pos);
			if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
				lua_settop(L, inside_base);
				return fail("bed pair or shelter is incomplete");
			}
			lua_settop(L, inside_base);
		}
	}
	const u8 neighbors = bed.getNeighbors(position, &map);
	std::vector<aabb3f> boxes;
	bed.getCollisionBoxes(ndef, &boxes, neighbors);
	for (const aabb3f &box : boxes) {
		const double min_x = box.MinEdge.X / BS;
		const double min_y = box.MinEdge.Y / BS;
		const double min_z = box.MinEdge.Z / BS;
		const double max_x = box.MaxEdge.X / BS;
		const double max_y = box.MaxEdge.Y / BS;
		const double max_z = box.MaxEdge.Z / BS;
		if (min_x > 0.0 || min_z > 0.0 || max_x < 0.0 || max_z < 0.0)
			continue;
		const double stand_y = position.Y + max_y + 0.9;
		const pos_t above_y = static_cast<pos_t>(std::floor(stand_y + 1.8 + 0.5));
		if (position.X < -32767 || position.X > 32766 || above_y < -32767 ||
				above_y > 32766 || position.Z < -32767 || position.Z > 32766)
			continue;
		const MapNode top = map.getNodeTry(v3pos_t(position.X, above_y, position.Z));
		if (top.getContent() == CONTENT_IGNORE)
			continue;
		const ContentFeatures &top_features = ndef->get(top);
		if (!top_features.walkable && top_features.damage_per_second == 0.0f &&
				top_features.liquid_type == LIQUID_NONE) {
			lua_settop(L, base);
			lua_createtable(L, 0, 3);
			lua_pushnumber(L, position.X);
			lua_setfield(L, -2, "x");
			lua_pushnumber(L, stand_y);
			lua_setfield(L, -2, "y");
			lua_pushnumber(L, position.Z);
			lua_setfield(L, -2, "z");
			return 1;
		}
	}
	return fail("bed shelter is unusable");
}

int ModApiFmMob::l_native_mob_validate_build_template(lua_State *L)
{
	luaL_checkstack(L, 32, "native build template validation stack");
	const int base = lua_gettop(L);
	auto invalid = [&](const char *reason) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, reason);
		return 2;
	};
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2))
		return invalid("invalid template");
	lua_getfield(L, 2, "version");
	const bool version_valid =
			lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1.0;
	lua_pop(L, 1);
	lua_getfield(L, 2, "steps");
	if (!lua_istable(L, -1))
		return invalid("invalid template");
	const int source_steps = lua_gettop(L);
	const std::size_t step_count = lua_objlen(L, source_steps);
	if (!version_valid || step_count < 1 || step_count > 64)
		return invalid("invalid template");
	for (const char *field : {"terrain_below_nodes", "terrain_above_nodes"}) {
		lua_getfield(L, 2, field);
		const bool valid =
				lua_isnil(L, -1) || (lua_istable(L, -1) && lua_objlen(L, -1) <= 32);
		lua_pop(L, 1);
		if (!valid)
			return invalid("invalid template");
	}
	lua_getfield(L, 2, "sparse_footprint");
	const bool has_sparse = !lua_isnil(L, -1);
	const bool sparse_valid = !has_sparse || lua_type(L, -1) == LUA_TBOOLEAN;
	lua_pop(L, 1);
	if (!sparse_valid)
		return invalid("invalid template");
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "registered_nodes");
	const int registered_nodes = lua_gettop(L);
	lua_getfield(L, core, "registered_items");
	const int registered_items = lua_gettop(L);
	if (!lua_istable(L, registered_nodes) || !lua_istable(L, registered_items))
		return invalid("invalid template");
	lua_newtable(L);
	const int normalized = lua_gettop(L);
	lua_newtable(L);
	lua_setfield(L, normalized, "steps");
	lua_getfield(L, normalized, "steps");
	const int output_steps = lua_gettop(L);
	auto normalize_terrain = [&](const char *source_field, const char *target_field) {
		lua_getfield(L, 2, source_field);
		const int source = lua_gettop(L);
		if (!lua_isnil(L, source) && !lua_istable(L, source))
			return false;
		const std::size_t count = lua_istable(L, source) ? lua_objlen(L, source) : 0;
		if (count > 32)
			return false;
		lua_newtable(L);
		const int target = lua_gettop(L);
		std::set<std::string> seen;
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, source, static_cast<int>(i));
			if (lua_type(L, -1) != LUA_TSTRING) {
				lua_pop(L, 1);
				return false;
			}
			std::size_t length = 0;
			const char *value = lua_tolstring(L, -1, &length);
			const std::string name(value, length);
			lua_pop(L, 1);
			if (length > 128 || !valid_content_name(name) ||
					!registered_name(L, registered_nodes, name) ||
					!seen.insert(name).second)
				return false;
			lua_pushlstring(L, name.data(), name.size());
			lua_pushboolean(L, true);
			lua_settable(L, target);
		}
		if (lua_istable(L, source)) {
			lua_pushnil(L);
			while (lua_next(L, source) != 0) {
				const bool valid_index =
						lua_type(L, -2) == LUA_TNUMBER &&
						std::isfinite(lua_tonumber(L, -2)) &&
						std::floor(lua_tonumber(L, -2)) == lua_tonumber(L, -2) &&
						lua_tonumber(L, -2) >= 1.0 &&
						lua_tonumber(L, -2) <= static_cast<double>(count);
				lua_pop(L, 1);
				if (!valid_index) {
					lua_pop(L, 1);
					return false;
				}
			}
		}
		lua_pushvalue(L, target);
		lua_setfield(L, normalized, target_field);
		lua_settop(L, target - 1);
		return true;
	};
	if (!normalize_terrain("terrain_below_nodes", "terrain_below_nodes"))
		return invalid("invalid terrain support node");
	if (!normalize_terrain("terrain_above_nodes", "terrain_above_nodes"))
		return invalid("invalid terrain clearance node");
	std::set<std::string> occupied;
	for (std::size_t index = 1; index <= step_count; ++index) {
		lua_rawgeti(L, source_steps, static_cast<int>(index));
		if (!lua_istable(L, -1))
			return invalid("invalid template step");
		const int source = lua_gettop(L);
		lua_getfield(L, source, "pos");
		std::array<double, 3> pos{};
		const bool valid_pos = read_template_position(L, -1, false, pos);
		lua_pop(L, 1);
		lua_getfield(L, source, "support");
		std::array<double, 3> support{};
		const bool valid_support = read_template_position(L, -1, false, support);
		lua_pop(L, 1);
		lua_getfield(L, source, "foundation");
		const bool foundation_present = !lua_isnil(L, -1);
		const bool has_foundation = lua_toboolean(L, -1) != 0;
		std::array<double, 3> foundation{};
		const bool valid_foundation =
				!foundation_present ||
				(has_foundation && read_template_position(L, -1, true, foundation));
		lua_pop(L, 1);
		lua_getfield(L, source, "max_down");
		const bool max_down_default = lua_isnil(L, -1);
		const double max_down = max_down_default ? 1.0 : lua_tonumber(L, -1);
		const bool valid_max_down =
				max_down_default || (lua_type(L, -1) == LUA_TNUMBER &&
											(max_down == 1.0 || max_down == 2.0 ||
													max_down == 3.0 || max_down == 4.0));
		lua_pop(L, 1);
		lua_getfield(L, source, "item");
		std::size_t item_length = 0;
		const char *item_value = lua_type(L, -1) == LUA_TSTRING
										 ? lua_tolstring(L, -1, &item_length)
										 : nullptr;
		const std::string item =
				item_value ? std::string(item_value, item_length) : std::string();
		lua_pop(L, 1);
		lua_getfield(L, source, "node");
		const bool node_table = lua_istable(L, -1);
		const int node = lua_gettop(L);
		std::size_t node_name_length = 0;
		std::string node_name;
		if (node_table) {
			lua_getfield(L, node, "name");
			const char *node_name_value =
					lua_type(L, -1) == LUA_TSTRING
							? lua_tolstring(L, -1, &node_name_length)
							: nullptr;
			if (node_name_value)
				node_name.assign(node_name_value, node_name_length);
			lua_pop(L, 1);
		}
		const bool node_valid = node_table && !node_name.empty() &&
								registered_name(L, registered_nodes, node_name);
		if (node_table)
			lua_getfield(L, node, "param2");
		else
			lua_pushnil(L);
		const bool param2_default =
				lua_isnil(L, -1) || lua_isboolean(L, -1) && !lua_toboolean(L, -1);
		const bool param2_is_number = lua_type(L, -1) == LUA_TNUMBER;
		const bool param2_number = param2_default || param2_is_number;
		const double param2 = param2_default ? 0.0 : lua_tonumber(L, -1);
		const double torch_param2 = param2;
		lua_pop(L, 1);
		const bool door = [&]() {
			lua_getfield(L, source, "door");
			const bool value =
					lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return value;
		}();
		const int item_def_base = lua_gettop(L);
		lua_getfield(L, registered_items, item.c_str());
		const bool item_exists = lua_istable(L, -1);
		std::string item_type;
		if (item_exists)
			item_type = field_text(L, -1, "type");
		lua_settop(L, item_def_base);
		const bool valid_door_node =
				node_name == "doors:door_wood_a" || node_name == "doors:door_wood_b" ||
				node_name == "doors:door_wood_c" || node_name == "doors:door_wood_d";
		const bool valid_door =
				door && item == "doors:door_wood" &&
				registered_name(L, registered_nodes, "doors:door_wood_a") &&
				valid_door_node;
		std::string expected_torch;
		if (param2_number && (param2_default || param2_is_number) &&
				std::floor(torch_param2) == torch_param2) {
			if (torch_param2 == 0.0)
				expected_torch = "default:torch_ceiling";
			else if (torch_param2 == 1.0)
				expected_torch = "default:torch";
			else if (torch_param2 >= 2.0 && torch_param2 <= 5.0)
				expected_torch = "default:torch_wall";
		}
		const bool valid_torch = item == "default:torch" && expected_torch == node_name &&
								 registered_name(L, registered_nodes, expected_torch);
		const bool item_matches = item_exists &&
								  (valid_door || valid_torch ||
										  (item_type == "node" && node_name == item)) &&
								  (!door || valid_door);
		std::string position_key = std::to_string(static_cast<int>(pos[0])) + ":" +
								   std::to_string(static_cast<int>(pos[1])) + ":" +
								   std::to_string(static_cast<int>(pos[2]));
		const double manhattan = std::abs(pos[0] - support[0]) +
								 std::abs(pos[1] - support[1]) +
								 std::abs(pos[2] - support[2]);
		if (!valid_pos || !valid_support || !valid_foundation || !valid_max_down ||
				!valid_content_name(item) || !node_valid || !param2_number ||
				std::abs(pos[0]) > 16.0 || std::abs(pos[1]) > 16.0 ||
				std::abs(pos[2]) > 16.0 || manhattan != 1.0 ||
				occupied.count(position_key))
			return invalid("invalid template step");
		if (!item_matches)
			return invalid("template item must place its expected node");
		if (door) {
			const std::string upper_key = std::to_string(static_cast<int>(pos[0])) + ":" +
										  std::to_string(static_cast<int>(pos[1] + 1.0)) +
										  ":" + std::to_string(static_cast<int>(pos[2]));
			if (occupied.count(upper_key))
				return invalid("door upper cell overlaps another template step");
			occupied.insert(upper_key);
		}
		occupied.insert(position_key);
		lua_newtable(L);
		const int normalized_step = lua_gettop(L);
		push_template_position(L, pos);
		lua_setfield(L, normalized_step, "pos");
		push_template_position(L, support);
		lua_setfield(L, normalized_step, "support");
		lua_pushlstring(L, item.data(), item.size());
		lua_setfield(L, normalized_step, "item");
		lua_createtable(L, 0, 2);
		lua_pushlstring(L, node_name.data(), node_name.size());
		lua_setfield(L, -2, "name");
		lua_getfield(L, node, "param2");
		if (param2_default) {
			lua_pop(L, 1);
			lua_pushnumber(L, 0.0);
		}
		lua_setfield(L, -2, "param2");
		lua_setfield(L, normalized_step, "node");
		lua_getfield(L, source, "expected");
		if (lua_toboolean(L, -1)) {
			if (!lua_istable(L, -1))
				return invalid("invalid template step");
			const int expected = lua_gettop(L);
			lua_createtable(L, 0, 2);
			lua_getfield(L, expected, "name");
			lua_setfield(L, -2, "name");
			lua_getfield(L, expected, "param2");
			if (lua_isnil(L, -1) || lua_isboolean(L, -1) && !lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				lua_pushnumber(L, 0.0);
			}
			lua_setfield(L, -2, "param2");
			lua_setfield(L, normalized_step, "expected");
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
			lua_createtable(L, 0, 2);
			lua_pushstring(L, "air");
			lua_setfield(L, -2, "name");
			lua_pushnumber(L, 0.0);
			lua_setfield(L, -2, "param2");
			lua_setfield(L, normalized_step, "expected");
		}
		const char *copied_fields[] = {"bed_id", "bed_standing"};
		for (const char *field : copied_fields) {
			lua_getfield(L, source, field);
			lua_setfield(L, normalized_step, field);
		}
		lua_pushboolean(L, [&]() {
			lua_getfield(L, source, "bed");
			const bool value =
					lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return value;
		}());
		lua_setfield(L, normalized_step, "bed");
		lua_pushboolean(L, door);
		lua_setfield(L, normalized_step, "door");
		if (has_foundation)
			push_template_position(L, foundation);
		else
			lua_pushnil(L);
		lua_setfield(L, normalized_step, "foundation");
		lua_pushnumber(L, max_down);
		lua_setfield(L, normalized_step, "max_down");
		lua_getfield(L, source, "phase");
		if (lua_isnil(L, -1) || lua_isboolean(L, -1) && !lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushnumber(L, pos[1] == 0.0 ? 1.0 : 2.0);
		}
		lua_setfield(L, normalized_step, "phase");
		lua_pushvalue(L, normalized_step);
		lua_rawseti(L, output_steps, static_cast<int>(index));
		lua_pop(L, 3);
	}
	lua_settop(L, normalized);
	return 1;
}
