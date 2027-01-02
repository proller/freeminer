// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{

bool pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool callCore(lua_State *L, const char *name, int arguments, int results)
{
	const int base = lua_gettop(L) - arguments;
	if (!pushCoreFunction(L, name))
		return false;
	lua_insert(L, base + 1);
	lua_call(L, arguments, results);
	return true;
}

bool callMethod(lua_State *L, int object, const char *name, int arguments, int results)
{
	object = object > 0 ? object : lua_gettop(L) + object + 1;
	const int base = lua_gettop(L) - arguments;
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, base + 1);
	lua_pushvalue(L, object);
	lua_insert(L, base + 2);
	lua_call(L, arguments + 1, results);
	return true;
}

std::vector<std::string> splitWords(const std::string &text)
{
	std::istringstream input(text);
	std::vector<std::string> words;
	std::string word;
	while (input >> word)
		words.push_back(std::move(word));
	return words;
}

double numberOr(const std::vector<std::string> &words, std::size_t index, double fallback)
{
	if (index >= words.size())
		return fallback;
	errno = 0;
	char *end = nullptr;
	const double value = std::strtod(words[index].c_str(), &end);
	if (end == words[index].c_str() || *end != '\0' || errno == ERANGE ||
			!std::isfinite(value))
		return fallback;
	return value;
}

double fieldNumber(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	return value;
}

void pushPosition(lua_State *L, double x, double y, double z)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool objectPosition(lua_State *L, int object, double *x, double *y, double *z)
{
	const int base = lua_gettop(L);
	if (!callMethod(L, object, "get_pos", 0, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	*x = fieldNumber(L, -1, "x");
	*y = fieldNumber(L, -1, "y");
	*z = fieldNumber(L, -1, "z");
	lua_settop(L, base);
	return true;
}

bool validSpawnerCommand(lua_State *L, const std::string &command,
		std::string *mob, double *min_light, double *max_light,
		double *max_mobs, double *player_distance, double *y_offset)
{
	const auto words = splitWords(command);
	if (words.empty())
		return false;
	*mob = words[0];
	*min_light = numberOr(words, 1, 0.0);
	*max_light = numberOr(words, 2, 15.0);
	*max_mobs = numberOr(words, 3, 0.0);
	*player_distance = numberOr(words, 4, 0.0);
	*y_offset = numberOr(words, 5, 0.0);
	if (*max_mobs < 0 || *max_mobs > 10 || *min_light < 0 || *min_light > 15 ||
			*max_light < 0 || *max_light > 15 || *player_distance < 0 ||
			*player_distance > 20 || *y_offset < -10 || *y_offset > 10 ||
			*min_light > *max_light)
		return false;
	lua_getglobal(L, "mobs");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, "spawning_mobs");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return false;
	}
	lua_getfield(L, -1, mob->c_str());
	const bool registered = lua_toboolean(L, -1) != 0;
	lua_pop(L, 3);
	return registered;
}

} // namespace

int ModApiFmMob::l_native_mob_spawner_action(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (!lua_isnumber(L, 2) || !lua_isnumber(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const double active_object_count_wider = lua_tonumber(L, 2);
	const double max_per_block = lua_tonumber(L, 3);
	if (active_object_count_wider >= max_per_block) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	if (!callCore(L, "get_meta", 1, 1) ||
			(!lua_istable(L, -1) && !lua_isuserdata(L, -1))) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int meta = lua_gettop(L);
	lua_pushliteral(L, "command");
	if (!callMethod(L, meta, "get_string", 1, 1) || lua_type(L, -1) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t command_length = 0;
	const char *command_text = lua_tolstring(L, -1, &command_length);
	const std::string command(command_text ? command_text : "", command_length);
	std::string mob;
	double min_light = 0.0;
	double max_light = 15.0;
	double max_mobs = 0.0;
	double player_distance = 0.0;
	double y_offset = 0.0;
	if (!validSpawnerCommand(L, command, &mob, &min_light, &max_light,
			&max_mobs, &player_distance, &y_offset) || max_mobs == 0.0) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int pos = 1;
	const double x = fieldNumber(L, pos, "x");
	const double y = fieldNumber(L, pos, "y");
	const double z = fieldNumber(L, pos, "z");
	if (max_mobs > 0.0) {
		pushPosition(L, x, y, z);
		const int center = lua_gettop(L);
		lua_pushnumber(L, 9.0);
		const int radius = lua_gettop(L);
		if (!callCore(L, "get_objects_inside_radius", 2, 1) || !lua_istable(L, -1)) {
			lua_pushboolean(L, false);
			return 1;
		}
		const int objects = lua_gettop(L);
		int count = 0;
		for (int index = 1; index <= static_cast<int>(lua_objlen(L, objects)); ++index) {
			lua_rawgeti(L, objects, index);
			const int object = lua_gettop(L);
			if (callMethod(L, object, "get_luaentity", 0, 1) && lua_istable(L, -1)) {
				lua_getfield(L, -1, "name");
				const char *name = lua_tostring(L, -1);
				if (name && mob == name)
					++count;
				lua_pop(L, 1);
			}
			lua_settop(L, object - 1);
			if (count >= max_mobs) {
				lua_pushboolean(L, false);
				return 1;
			}
		}
		(void)center;
	}
	if (player_distance > 0.0) {
		if (!callCore(L, "get_connected_players", 0, 1) || !lua_istable(L, -1)) {
			lua_pushboolean(L, false);
			return 1;
		}
		const int players = lua_gettop(L);
		bool in_range = false;
		for (int index = 1; index <= static_cast<int>(lua_objlen(L, players)); ++index) {
			lua_rawgeti(L, players, index);
			const int player = lua_gettop(L);
			double player_x = 0.0;
			double player_y = 0.0;
			double player_z = 0.0;
			if (objectPosition(L, player, &player_x, &player_y, &player_z)) {
				const double dx = player_x - x;
				const double dy = player_y - y;
				const double dz = player_z - z;
				if (std::sqrt(dx * dx + dy * dy + dz * dz) <= player_distance)
					in_range = true;
			}
			lua_settop(L, player - 1);
			if (in_range)
				break;
		}
		if (!in_range) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "registered_entities");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, mob.c_str());
	const int entity_definition = lua_gettop(L);
	if (!lua_istable(L, entity_definition)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, entity_definition, "fly_in");
	if (!lua_istable(L, -1) || !lua_toboolean(L, -1)) {
		const int fly_in = lua_gettop(L);
		lua_createtable(L, 1, 0);
		lua_pushvalue(L, fly_in);
		if (lua_isnil(L, fly_in)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "air");
		}
		lua_rawseti(L, -2, 1);
		lua_remove(L, fly_in);
	}
	const int fly_nodes = lua_gettop(L);
	pushPosition(L, x - 5.0, y + y_offset, z - 5.0);
	const int area_min = lua_gettop(L);
	pushPosition(L, x + 5.0, y + y_offset, z + 5.0);
	const int area_max = lua_gettop(L);
	lua_pushvalue(L, fly_nodes);
	if (!callCore(L, "find_nodes_in_area", 3, 1) || !lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int air = lua_gettop(L);
	const int air_count = static_cast<int>(lua_objlen(L, air));
	if (air_count <= 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getglobal(L, "math");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "random");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushinteger(L, air_count);
	lua_call(L, 1, 1);
	const int selected = static_cast<int>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	if (selected < 1 || selected > air_count) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_rawgeti(L, air, selected);
	const int spawn_position = lua_gettop(L);
	if (!lua_istable(L, spawn_position)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const double spawn_x = fieldNumber(L, spawn_position, "x");
	const double spawn_y = fieldNumber(L, spawn_position, "y") + 0.5;
	const double spawn_z = fieldNumber(L, spawn_position, "z");
	pushPosition(L, spawn_x, spawn_y, spawn_z);
	const int adjusted_position = lua_gettop(L);
	if (!callCore(L, "get_node_light", 1, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const double light = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (light < min_light || light > max_light) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, adjusted_position);
	lua_pushlstring(L, mob.data(), mob.size());
	if (!callCore(L, "add_entity", 2, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool spawned = !lua_isnil(L, -1);
	lua_pushboolean(L, spawned);
	return 1;
}
