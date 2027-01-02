// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_converter.h"
#include "gamedef.h"
#include "map.h"
#include "server/fm_mob_limits.h"
#include "serverenvironment.h"
#include "scripting_server.h"

#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

int ModApiFmMob::l_native_earth_citizen_rest_stand_valid(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3opos_t raw = check_v3o(L, 1);
	const double limit = fm_mob_limits::max_position_nodes - 3;
	if (!std::isfinite(raw.X) || !std::isfinite(raw.Y) || !std::isfinite(raw.Z) ||
			std::abs(raw.X) > limit || std::abs(raw.Y) > limit ||
			std::abs(raw.Z) > limit) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t stand(static_cast<pos_t>(std::floor(raw.X + 0.5)),
			static_cast<pos_t>(std::floor(raw.Y + 0.5)),
			static_cast<pos_t>(std::floor(raw.Z + 0.5)));
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	Map &map = env->getMap();
	auto loaded = [&](const v3pos_t &pos, MapNode &node) {
		node = map.getNodeTry(pos);
		return node.getContent() != CONTENT_IGNORE &&
			   node.getContent() != CONTENT_UNKNOWN;
	};
	auto stable_floor = [&](const v3pos_t &pos) {
		MapNode node;
		if (!loaded(pos, node))
			return false;
		const ContentFeatures &features = ndef->get(node);
		return features.walkable && features.liquid_type == LIQUID_NONE &&
			   features.damage_per_second <= 0.0f &&
			   features.getGroup("falling_node") <= 0;
	};
	auto clear_body = [&](const v3pos_t &pos) {
		MapNode feet, head, roof;
		const v3pos_t roof_pos = pos + v3pos_t(0, 2, 0);
		return loaded(pos, feet) && loaded(pos + v3pos_t(0, 1, 0), head) &&
			   loaded(roof_pos, roof) && ndef->get(feet).name == "air" &&
			   ndef->get(head).name == "air" && stable_floor(roof_pos) &&
			   stable_floor(pos - v3pos_t(0, 1, 0));
	};
	const std::string_view mode(lua_tostring(L, 2));
	bool valid = false;
	if (mode == "floor") {
		valid = stable_floor(stand);
	} else if (mode == "body") {
		valid = clear_body(stand);
	} else if (mode == "shelter") {
		valid = clear_body(stand) && stable_floor(stand - v3pos_t(0, 1, 0)) &&
				!env->getScriptIface()->fm_mob_IsProtected(stand);
		if (valid) {
			int walls = 0;
			for (const v3pos_t &offset : {v3pos_t(1, 0, 0), v3pos_t(-1, 0, 0),
						 v3pos_t(0, 0, 1), v3pos_t(0, 0, -1)}) {
				MapNode node;
				const v3pos_t wall = stand + v3pos_t(offset.X, 1, offset.Z);
				if (loaded(wall, node) && ndef->get(node).walkable)
					++walls;
			}
			valid = walls >= 2;
		}
	}
	lua_pushboolean(L, valid);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_rest_bed_candidates(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || !lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	std::array<double, 3> coordinates{};
	static constexpr const char *axes[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, 1, axes[i]);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			coordinates[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid || std::floor(coordinates[i]) != coordinates[i] ||
				std::abs(coordinates[i]) > fm_mob_limits::max_position_nodes - 3) {
			lua_pushnil(L);
			return 1;
		}
	}
	const v3pos_t bed_pos(static_cast<pos_t>(coordinates[0]),
			static_cast<pos_t>(coordinates[1]), static_cast<pos_t>(coordinates[2]));
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	Map &map = env->getMap();
	auto loaded = [&](const v3pos_t &pos, MapNode &node) {
		node = map.getNodeTry(pos);
		return node.getContent() != CONTENT_IGNORE &&
			   node.getContent() != CONTENT_UNKNOWN;
	};
	auto bed_node = [&](const v3pos_t &pos, MapNode &node) {
		return loaded(pos, node) && ndef->get(node).getGroup("bed") > 0;
	};
	auto stable_floor = [&](const v3pos_t &pos) {
		MapNode node;
		if (!loaded(pos, node))
			return false;
		const ContentFeatures &features = ndef->get(node);
		return features.walkable && features.liquid_type == LIQUID_NONE &&
			   features.damage_per_second <= 0.0f &&
			   features.getGroup("falling_node") <= 0;
	};
	auto clear_body = [&](const v3pos_t &pos) {
		MapNode feet, head, roof;
		const v3pos_t roof_pos = pos + v3pos_t(0, 2, 0);
		return loaded(pos, feet) && loaded(pos + v3pos_t(0, 1, 0), head) &&
			   loaded(roof_pos, roof) && ndef->get(feet).name == "air" &&
			   ndef->get(head).name == "air" && stable_floor(roof_pos) &&
			   stable_floor(pos - v3pos_t(0, 1, 0));
	};
	MapNode bed_node_value;
	if (!bed_node(bed_pos, bed_node_value)) {
		lua_pushnil(L);
		return 1;
	}
	const std::string &name = ndef->get(bed_node_value).name;
	auto ends_with = [](const std::string &value, std::string_view suffix) {
		return value.size() >= suffix.size() &&
			   value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
	};
	if (ends_with(name, "_top")) {
		lua_pushnil(L);
		return 1;
	}
	std::vector<v3pos_t> bed_positions{bed_pos};
	const u8 param2 = bed_node_value.getParam2();
	if (ends_with(name, "_bottom")) {
		const int base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "facedir_to_dir");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, base);
			lua_pushnil(L);
			return 1;
		}
		lua_pushinteger(L, param2);
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
			lua_settop(L, base);
			lua_pushnil(L);
			return 1;
		}
		std::array<pos_t, 3> direction_values{};
		for (int i = 0; i < 3; ++i) {
			lua_getfield(L, -1, axes[i]);
			const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
							   std::isfinite(lua_tonumber(L, -1)) &&
							   std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1) &&
							   std::abs(lua_tonumber(L, -1)) <= 1.0;
			if (valid)
				direction_values[i] = static_cast<pos_t>(lua_tointeger(L, -1));
			lua_pop(L, 1);
			if (!valid) {
				lua_settop(L, base);
				lua_pushnil(L);
				return 1;
			}
		}
		lua_settop(L, base);
		MapNode other;
		const v3pos_t direction(
				direction_values[0], direction_values[1], direction_values[2]);
		const v3pos_t other_pos = bed_pos + direction;
		if (other_pos.X < -fm_mob_limits::max_position_nodes ||
				other_pos.X > fm_mob_limits::max_position_nodes ||
				other_pos.Y < -fm_mob_limits::max_position_nodes ||
				other_pos.Y > fm_mob_limits::max_position_nodes ||
				other_pos.Z < -fm_mob_limits::max_position_nodes ||
				other_pos.Z > fm_mob_limits::max_position_nodes ||
				!bed_node(other_pos, other) || other.getParam2() != param2) {
			lua_pushnil(L);
			return 1;
		}
		bed_positions.push_back(other_pos);
	}
	for (const v3pos_t &position : bed_positions) {
		MapNode node;
		if (!bed_node(position, node) || node.getParam2() != param2 ||
				env->getScriptIface()->fm_mob_IsProtected(position)) {
			lua_pushnil(L);
			return 1;
		}
	}
	if (!stable_floor(bed_pos - v3pos_t(0, 1, 0))) {
		lua_pushnil(L);
		return 1;
	}
	std::vector<v3pos_t> stands;
	for (const v3pos_t &offset :
			{v3pos_t(1, 0, 0), v3pos_t(-1, 0, 0), v3pos_t(0, 0, 1), v3pos_t(0, 0, -1)}) {
		const v3pos_t stand = bed_pos + offset;
		if (!clear_body(stand) || env->getScriptIface()->fm_mob_IsProtected(stand))
			continue;
		int walls = 0;
		for (const v3pos_t &wall_offset : {v3pos_t(1, 0, 0), v3pos_t(-1, 0, 0),
					 v3pos_t(0, 0, 1), v3pos_t(0, 0, -1)}) {
			MapNode wall;
			const v3pos_t wall_pos = stand + v3pos_t(wall_offset.X, 1, wall_offset.Z);
			if (loaded(wall_pos, wall) && ndef->get(wall).walkable)
				++walls;
		}
		if (walls >= 2)
			stands.push_back(stand);
	}
	lua_createtable(L, static_cast<int>(stands.size()), 0);
	for (std::size_t i = 0; i < stands.size(); ++i) {
		push_v3pos(L, stands[i]);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_createtable(L, static_cast<int>(bed_positions.size()), 0);
	for (std::size_t i = 0; i < bed_positions.size(); ++i) {
		push_v3pos(L, bed_positions[i]);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_pushinteger(L, param2);
	return 3;
}
