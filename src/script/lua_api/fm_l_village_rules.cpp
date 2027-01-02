// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_rules_common.h"

int ModApiFmMob::l_native_village_filter_standing_candidates(lua_State *L)
{
	luaL_checkstack(L, 16, "native standing candidate filter stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			(!lua_isnil(L, 3) && !lua_isfunction(L, 3))) {
		lua_pushnil(L);
		lua_pushstring(L, "invalid native standing-position input");
		return 2;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		lua_pushstring(L, "native standing-position query failed");
		return 2;
	}
	const char *actor_value = lua_tostring(L, 2);
	const std::string actor = actor_value ? actor_value : "";
	const bool first_only = lua_toboolean(L, 4) != 0;
	const std::size_t count = lua_objlen(L, 1);
	if (count > 512) {
		lua_pushnil(L);
		lua_pushstring(L, "invalid native standing-position result");
		return 2;
	}
	lua_newtable(L);
	const int result = lua_gettop(L);
	int output_index = 1;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pushnil(L);
			lua_pushstring(L, "invalid native standing-position result");
			return 2;
		}
		const int record = lua_gettop(L);
		lua_getfield(L, record, "position");
		const int position = lua_gettop(L);
		lua_getfield(L, record, "feet");
		const int feet = lua_gettop(L);
		if (!safe_position_table(L, position) || !lua_istable(L, feet)) {
			lua_pushnil(L);
			lua_pushstring(L, "invalid native standing-position result");
			return 2;
		}
		v3pos_t position_nodes = read_v3pos(L, position);
		const v3pos_t floor_nodes = position_nodes - v3pos_t(0, 1, 0);
		const bool valid =
				floor_nodes.Y >= -32767 && floor_nodes.Y <= 32766 &&
				!env->getScriptIface()->fm_mob_IsProtected(position_nodes, actor) &&
				!env->getScriptIface()->fm_mob_IsProtected(floor_nodes, actor);
		bool accepted = valid;
		if (accepted && lua_isfunction(L, 3)) {
			lua_pushvalue(L, 3);
			lua_pushvalue(L, position);
			lua_pushvalue(L, feet);
			lua_call(L, 2, 1);
			accepted = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		if (accepted) {
			lua_pushvalue(L, position);
			lua_rawseti(L, result, output_index++);
		}
		lua_pop(L, 3);
		if (accepted && first_only)
			break;
	}
	return 1;
}

int ModApiFmMob::l_native_village_area_for(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 1, "resource_areas");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int areas = lua_gettop(L);
	const std::size_t count = lua_objlen(L, areas);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, areas, static_cast<int>(i));
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "id");
			const bool matches = lua_equal(L, -1, 2) != 0;
			lua_pop(L, 1);
			if (matches)
				return 1;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_village_in_approved_area(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 1, "resource_areas");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int areas = lua_gettop(L);
	const std::size_t count = lua_objlen(L, areas);
	const bool filter_by_id = lua_toboolean(L, 3) != 0;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, areas, static_cast<int>(i));
		if (lua_istable(L, -1)) {
			const int area = lua_gettop(L);
			bool id_matches = !filter_by_id;
			if (filter_by_id) {
				lua_getfield(L, area, "id");
				id_matches = lua_equal(L, -1, 3) != 0;
				lua_pop(L, 1);
			}
			if (id_matches && inside_bounds(L, 2, area))
				return 1;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_village_near(lua_State *L)
{
	bool near = false;
	if (lua_istable(L, 1) && lua_istable(L, 2) && lua_isnumber(L, 3)) {
		const char *axes[] = {"x", "y", "z"};
		double delta[3] = {};
		bool valid = true;
		for (int axis = 0; axis < 3; ++axis) {
			lua_getfield(L, 1, axes[axis]);
			const bool first_valid = lua_isnumber(L, -1);
			const double first = first_valid ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			lua_getfield(L, 2, axes[axis]);
			const bool second_valid = lua_isnumber(L, -1);
			const double second = second_valid ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			valid = valid && first_valid && second_valid;
			delta[axis] = first - second;
		}
		const double radius = lua_tonumber(L, 3);
		near = valid && delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2] <=
								radius * radius;
	}
	lua_pushboolean(L, near);
	return 1;
}

int ModApiFmMob::l_native_village_line_to_node_clear(lua_State *L)
{
	double from_values[3] = {};
	double target_values[3] = {};
	Environment *env = getEnv(L);
	if (!env || !point_values(L, 1, from_values) || !point_values(L, 2, target_values)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3f from(static_cast<float>(from_values[0]), static_cast<float>(from_values[1]),
			static_cast<float>(from_values[2]));
	const v3f target(static_cast<float>(target_values[0]),
			static_cast<float>(target_values[1]), static_cast<float>(target_values[2]));
	v3s16 blocked;
	const bool clear = env->line_of_sight(from * BS, target * BS, &blocked);
	const bool destination_is_first_obstacle = !clear && blocked.X == target_values[0] &&
											   blocked.Y == target_values[1] &&
											   blocked.Z == target_values[2];
	lua_pushboolean(L, clear || destination_is_first_obstacle);
	return 1;
}

int ModApiFmMob::l_native_village_standing_candidates(lua_State *L)
{
	luaL_checkstack(L, 12, "native village standing query stack");
	if (!safe_position_table(L, 1)) {
		lua_pushnil(L);
		lua_pushliteral(L, "worksite outside node API range");
		return 2;
	}
	if (lua_type(L, 2) != LUA_TSTRING || (!lua_isnil(L, 3) && !lua_isfunction(L, 3))) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid native standing-position input");
		return 2;
	}
	auto bounded_integer = [L](int index) {
		if (lua_type(L, index) != LUA_TNUMBER)
			return 1;
		const double value = lua_tonumber(L, index);
		if (!std::isfinite(value) || std::floor(value) != value)
			return 1;
		return static_cast<int>(std::clamp(value, 1.0, 4.0));
	};
	const int max_down = bounded_integer(4);
	const int max_radius = bounded_integer(5);
	const bool first_only = lua_toboolean(L, 6) != 0;
	auto push_core_function = [L](const char *name) {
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
	};
	if (!push_core_function("native_mob_standing_candidates")) {
		lua_pushnil(L);
		lua_pushliteral(L, "native standing-position query failed");
		return 2;
	}
	lua_pushvalue(L, 1);
	lua_pushinteger(L, max_down);
	lua_pushinteger(L, max_radius);
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_istable(L, -1)) {
		if (!lua_istable(L, -1))
			lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "native standing-position query failed");
		return 2;
	}
	const int native_candidates = lua_gettop(L);
	if (!push_core_function("native_village_filter_standing_candidates")) {
		lua_pushnil(L);
		lua_pushliteral(L, "native standing-position query failed");
		return 2;
	}
	lua_pushvalue(L, native_candidates);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushboolean(L, first_only);
	if (lua_pcall(L, 4, 2, 0) != 0) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "native standing-position query failed");
		return 2;
	}
	return 2;
}

int ModApiFmMob::l_native_village_reachable_candidate(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_objlen(L, 1) == 0) {
		lua_pushnil(L);
		return 1;
	}
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, -1, "native_mob_first_reachable_position");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	if (lua_isnil(L, 4) || lua_isboolean(L, 4) && !lua_toboolean(L, 4))
		lua_pushinteger(L, 1);
	else
		lua_pushvalue(L, 4);
	if (lua_isnil(L, 5) || lua_isboolean(L, 5) && !lua_toboolean(L, 5))
		lua_pushinteger(L, 1);
	else
		lua_pushvalue(L, 5);
	lua_pushinteger(L, 2);
	if (lua_pcall(L, 6, 1, 0) != 0 || lua_type(L, -1) != LUA_TNUMBER ||
			std::floor(lua_tonumber(L, -1)) != lua_tonumber(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer index = static_cast<lua_Integer>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	lua_rawgeti(L, 1, static_cast<int>(index));
	return 1;
}

int ModApiFmMob::l_native_village_find_reachable_standing(lua_State *L)
{
	luaL_checkstack(L, 20, "native reachable standing query stack");
	if (!lua_isnil(L, 5) && !lua_isfunction(L, 5)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, -1, "native_village_standing_candidates");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 6);
	lua_pushvalue(L, 9);
	lua_pushboolean(L, false);
	if (lua_pcall(L, 6, 2, 0) != 0) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "native standing-position query failed");
		return 2;
	}
	const int candidates = lua_gettop(L) - 1;
	if (!lua_istable(L, candidates))
		return 2;
	if (lua_isfunction(L, 5)) {
		const std::size_t count = lua_objlen(L, candidates);
		if (count > 512) {
			lua_pushnil(L);
			lua_pushliteral(L, "invalid native standing-position result");
			return 2;
		}
		lua_newtable(L);
		const int filtered = lua_gettop(L);
		int output = 1;
		for (std::size_t i = 1; i <= count; ++i) {
			lua_pushvalue(L, 5);
			lua_rawgeti(L, candidates, static_cast<int>(i));
			if (lua_pcall(L, 1, 1, 0) != 0) {
				lua_pop(L, 1);
				lua_pushnil(L);
				return 1;
			}
			const bool accepted = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (accepted) {
				lua_rawgeti(L, candidates, static_cast<int>(i));
				lua_rawseti(L, filtered, output++);
			}
		}
		// Keep the filtered list at the same stack index as the original list.
		lua_pushvalue(L, filtered);
		lua_replace(L, candidates);
		lua_pop(L, 1);
	}
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, -1, "native_village_reachable_candidate");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, candidates);
	lua_pushvalue(L, 1);
	lua_pushboolean(L, false);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	if (lua_pcall(L, 5, 1, 0) != 0) {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	return 1;
}

int ModApiFmMob::l_native_village_inside(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int village = 1;
	const int position = 2;
	lua_getfield(L, village, "boundary");
	const bool has_boundary = lua_toboolean(L, -1) != 0;
	const bool in_boundary = has_boundary && inside_bounds(L, position, -1);
	lua_pop(L, 1);
	if (in_boundary) {
		lua_pushboolean(L, true);
		return 1;
	}
	if (!has_boundary) {
		lua_getfield(L, village, "meeting");
		const bool meeting_present = !lua_isnil(L, -1);
		if (meeting_present && inside_xz_radius(L, position, -1, 48.0)) {
			lua_pop(L, 1);
			lua_pushboolean(L, true);
			return 1;
		}
		lua_pop(L, 1);
		if (meeting_present) {
			lua_getfield(L, village, "stockpile");
			const bool near_stockpile =
					!lua_isnil(L, -1) && inside_xz_radius(L, position, -1, 48.0);
			lua_pop(L, 1);
			if (near_stockpile) {
				lua_pushboolean(L, true);
				return 1;
			}
		}
	}
	lua_getfield(L, village, "sector_approach_bounds");
	const bool in_approach = inside_bounds(L, position, -1);
	lua_pop(L, 1);
	if (in_approach) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, village, "sectors");
	if (lua_istable(L, -1)) {
		const int sectors = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, sectors) != 0) {
			if (lua_istable(L, -1)) {
				const int sector = lua_gettop(L);
				lua_getfield(L, sector, "boundary");
				const bool in_sector = inside_bounds(L, position, -1);
				lua_pop(L, 1);
				if (in_sector) {
					lua_pop(L, 3);
					lua_pushboolean(L, true);
					return 1;
				}
				lua_getfield(L, sector, "path");
				if (lua_istable(L, -1)) {
					lua_getfield(L, -1, "cells");
					if (lua_istable(L, -1)) {
						const int cells = lua_gettop(L);
						const std::size_t cell_count = lua_objlen(L, cells);
						for (std::size_t i = 1; i <= cell_count; ++i) {
							lua_rawgeti(L, cells, static_cast<int>(i));
							double cell_position[3] = {};
							const bool valid = point_values(L, -1, cell_position);
							lua_pop(L, 1);
							double target_position[3] = {};
							if (valid && point_values(L, position, target_position) &&
									target_position[0] == cell_position[0] &&
									target_position[2] == cell_position[2] &&
									target_position[1] >= cell_position[1] - 1.0 &&
									target_position[1] <= cell_position[1] + 2.0) {
								lua_pop(L, 4);
								lua_pushboolean(L, true);
								return 1;
							}
						}
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int areas = lua_gettop(L);
		const std::size_t count = lua_objlen(L, areas);
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, areas, static_cast<int>(i));
			if (lua_istable(L, -1)) {
				const int area = lua_gettop(L);
				if (inside_bounds(L, position, area)) {
					lua_pop(L, 2);
					lua_pushboolean(L, true);
					return 1;
				}
				lua_getfield(L, area, "kind");
				const bool road = lua_type(L, -1) == LUA_TSTRING &&
								  std::string_view(lua_tostring(L, -1)) == "road";
				lua_pop(L, 1);
				lua_getfield(L, area, "min");
				double minimum[3] = {};
				const bool valid_min = point_values(L, -1, minimum);
				lua_pop(L, 1);
				double point[3] = {};
				const bool valid_point = point_values(L, position, point);
				lua_getfield(L, area, "max");
				double maximum[3] = {};
				const bool valid_max = point_values(L, -1, maximum);
				lua_pop(L, 1);
				const bool road_extension =
						road && valid_min && valid_max && valid_point &&
						point[1] == minimum[1] - 1.0 && point[0] >= minimum[0] &&
						point[0] <= maximum[0] && point[2] >= minimum[2] &&
						point[2] <= maximum[2];
				lua_pop(L, 1);
				if (road_extension) {
					lua_pop(L, 1);
					lua_pushboolean(L, true);
					return 1;
				}
			} else {
				lua_pop(L, 1);
			}
		}
	}
	lua_pop(L, 1);
	lua_pushboolean(L, false);
	return 1;
}
