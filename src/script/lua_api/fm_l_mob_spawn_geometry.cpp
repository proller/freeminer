// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_queries_common.h"

int ModApiFmMob::l_native_mob_spawn_validate_candidate_at(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *context = testFmMobSpawnContext(L, 5);
	if (!env || !context) {
		lua_pushliteral(L, "native_column_unavailable");
		return 1;
	}
	const double x = luaL_checknumber(L, 1);
	const double y = luaL_checknumber(L, 2);
	const double z = luaL_checknumber(L, 3);
	const double ground_y = luaL_checknumber(L, 4);
	static constexpr std::array<double, 6> default_collision_box = {
			-0.5, -0.5, -0.5, 0.5, 0.5, 0.5};
	const auto &box =
			context->has_collision_box ? context->collision_box : default_collision_box;
	const char *failure = fmValidateNativeMobSpawnCandidate(env, x, y, z, ground_y, box,
			context->swims, context->swims_in_lava, context->rule_gates.extra_headroom,
			context->check_support, context->check_collision);
	if (failure)
		lua_pushstring(L, failure);
	else
		lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_surface_depth(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3opos_t position = checkOposPos(L, 1);
	const double limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit * BS ||
			std::abs(position.Y) > limit * BS || std::abs(position.Z) > limit * BS) {
		lua_pushnil(L);
		return 1;
	}
	const v3pos_t node_position = oposToPos(position, BS);
	const lua_Integer search_height = luaL_checkinteger(L, 2);
	const lua_Number column_base_y = luaL_checknumber(L, 3);
	const bool use_cache = lua_istable(L, 4);
	if (!std::isfinite(column_base_y) ||
			std::abs(static_cast<std::int64_t>(node_position.X)) > limit ||
			std::abs(static_cast<std::int64_t>(node_position.Y)) > limit ||
			std::abs(static_cast<std::int64_t>(node_position.Z)) > limit ||
			search_height < 1 || search_height > 512 ||
			std::floor(column_base_y) != column_base_y || column_base_y - 8.0 < -limit ||
			column_base_y + search_height + 10.0 > limit || node_position.X < -limit ||
			node_position.X > limit || node_position.Z < -limit ||
			node_position.Z > limit) {
		lua_pushnil(L);
		return 1;
	}
	std::string cache_key;
	if (use_cache) {
		std::ostringstream key;
		key << std::setprecision(std::numeric_limits<double>::max_digits10) << position.X
			<< ':' << position.Z << ':' << search_height << ':' << column_base_y;
		cache_key = key.str();
		lua_getfield(L, 4, cache_key.c_str());
		if (lua_isnumber(L, -1)) {
			const double surface_y = lua_tonumber(L, -1);
			lua_pop(L, 1);
			const double depth = surface_y - position.Y;
			if (depth < 0.0 || depth > search_height)
				lua_pushnil(L);
			else
				lua_pushnumber(L, depth);
			lua_pushnumber(L, surface_y);
			return 2;
		}
		lua_pop(L, 1);
	}

	const double first_y = node_position.Y - 1.0;
	const double last_y = column_base_y + search_height + 9.0;
	if (last_y - first_y > 2048.0) {
		lua_pushnil(L);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const auto blockIsLoaded = [&](const v3pos_t &node_pos) {
		const v3bpos_t block = nodeBlockPosition(node_pos);
		return map.getBlockNoCreateNoEx(v3pos_t(block.X, block.Y, block.Z)) != nullptr;
	};
	std::optional<double> surface_y;
	for (double sample_y = first_y; sample_y <= last_y; sample_y += 1.0) {
		const v3pos_t ground_pos =
				doubleToPos(v3d(node_position.X, sample_y, node_position.Z), 1.0);
		const v3pos_t above_pos =
				doubleToPos(v3d(node_position.X, sample_y + 1.0, node_position.Z), 1.0);
		const MapNode ground = map.getNodeTry(ground_pos);
		const MapNode above = map.getNodeTry(above_pos);
		if ((ground.getContent() == CONTENT_IGNORE && !blockIsLoaded(ground_pos)) ||
				(above.getContent() == CONTENT_IGNORE && !blockIsLoaded(above_pos))) {
			lua_pushnil(L);
			return 1;
		}
		const bool ground_walkable =
				ground.getContent() != CONTENT_IGNORE && ndef->get(ground).walkable;
		const bool above_walkable =
				above.getContent() != CONTENT_IGNORE && ndef->get(above).walkable;
		if (ground_walkable && !above_walkable)
			surface_y = sample_y + 1.0;
	}
	if (!surface_y) {
		lua_pushnil(L);
		return 1;
	}
	if (use_cache) {
		lua_pushnumber(L, *surface_y);
		lua_setfield(L, 4, cache_key.c_str());
	}
	const double depth = *surface_y - node_position.Y;
	if (depth < 0.0 || depth > search_height) {
		lua_pushnil(L);
		lua_pushnumber(L, *surface_y);
		return 2;
	}
	lua_pushnumber(L, depth);
	lua_pushnumber(L, *surface_y);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_surface_slope(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3opos_t position = checkOposPos(L, 1);
	const double limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit * BS ||
			std::abs(position.Y) > limit * BS || std::abs(position.Z) > limit * BS) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t node_position = oposToPos(position, BS);
	const lua_Number minimum = luaL_checknumber(L, 2);
	const lua_Number maximum = luaL_checknumber(L, 3);
	luaL_checktype(L, 4, LUA_TTABLE);
	if (!std::isfinite(minimum) || !std::isfinite(maximum) || minimum < 0.0 ||
			maximum < minimum ||
			std::abs(static_cast<std::int64_t>(node_position.X)) > limit ||
			std::abs(static_cast<std::int64_t>(node_position.Y)) > limit ||
			std::abs(static_cast<std::int64_t>(node_position.Z)) > limit) {
		lua_pushboolean(L, false);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	double lowest = node_position.Y;
	double highest = node_position.Y;
	for (int dx = -1; dx <= 1; ++dx) {
		for (int dz = -1; dz <= 1; ++dz) {
			if (dx == 0 && dz == 0)
				continue;
			const double x = node_position.X + dx;
			const double z = node_position.Z + dz;
			if (x < -limit || x > limit || z < -limit || z > limit) {
				lua_pushboolean(L, false);
				return 1;
			}
			lua_pushnumber(L, x);
			lua_pushliteral(L, ":");
			lua_pushnumber(L, z);
			lua_concat(L, 3);
			const int key_index = lua_gettop(L);
			lua_pushvalue(L, key_index);
			lua_gettable(L, 4);
			double surface_y = 0.0;
			bool found_surface = false;
			if (lua_isboolean(L, -1)) {
				if (!lua_toboolean(L, -1)) {
					lua_pop(L, 2);
					lua_pushboolean(L, false);
					return 1;
				}
				lua_pop(L, 2);
				lua_pushboolean(L, false);
				return 1;
			}
			if (lua_isnumber(L, -1)) {
				surface_y = lua_tonumber(L, -1);
				found_surface = true;
				lua_pop(L, 1);
			} else if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				for (double sample_y = node_position.Y + 2.0;
						sample_y >= node_position.Y - 4.0; sample_y -= 1.0) {
					const v3pos_t ground_map =
							doubleToPos(v3d(x, sample_y - 1.0, z), 1.0);
					const v3pos_t above_map = doubleToPos(v3d(x, sample_y, z), 1.0);
					if (!env->isActiveBlock(nodeBlockPosition(ground_map)) ||
							!env->isActiveBlock(nodeBlockPosition(above_map))) {
						lua_pop(L, 1);
						lua_pushboolean(L, false);
						return 1;
					}
					const v3pos_t ground_pos =
							doubleToPos(v3d(x, sample_y - 1.0, z), 1.0);
					const v3pos_t above_pos = doubleToPos(v3d(x, sample_y, z), 1.0);
					const MapNode ground = map.getNodeTry(ground_pos);
					const MapNode above = map.getNodeTry(above_pos);
					if (ground.getContent() == CONTENT_IGNORE ||
							above.getContent() == CONTENT_IGNORE) {
						lua_pop(L, 1);
						lua_pushboolean(L, false);
						return 1;
					}
					const bool ground_walkable = ground.getContent() != CONTENT_IGNORE &&
												 ndef->get(ground).walkable;
					const bool above_walkable = above.getContent() != CONTENT_IGNORE &&
												ndef->get(above).walkable;
					const ContentFeatures &ground_features = ndef->get(ground);
					if (ground_walkable && !above_walkable &&
							ground_features.liquid_type == LIQUID_NONE &&
							ground_features.damage_per_second <= 0.0f) {
						surface_y = sample_y;
						found_surface = true;
						break;
					}
				}
				lua_pushvalue(L, key_index);
				if (found_surface)
					lua_pushnumber(L, surface_y);
				else
					lua_pushboolean(L, false);
				lua_rawset(L, 4);
			} else {
				lua_pop(L, 2);
				lua_pushboolean(L, false);
				return 1;
			}
			lua_pop(L, 1); // cache key
			if (!found_surface) {
				lua_pushboolean(L, false);
				return 1;
			}
			lowest = std::min(lowest, surface_y);
			highest = std::max(highest, surface_y);
		}
	}
	const double slope = highest - lowest;
	lua_pushboolean(L, slope >= minimum && slope <= maximum);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_water_depth(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3opos_t position = checkOposPos(L, 1);
	const double limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit * BS ||
			std::abs(position.Y) > limit * BS || std::abs(position.Z) > limit * BS) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t base_pos = oposToPos(position, BS);
	const lua_Integer minimum = luaL_checkinteger(L, 2);
	const lua_Integer maximum = luaL_checkinteger(L, 3);
	luaL_checktype(L, 4, LUA_TTABLE);
	if (minimum < 0 || maximum < minimum || maximum > 512 ||
			std::abs(static_cast<std::int64_t>(base_pos.X)) > limit ||
			std::abs(static_cast<std::int64_t>(base_pos.Y)) + maximum > limit ||
			std::abs(static_cast<std::int64_t>(base_pos.Z)) > limit) {
		lua_pushboolean(L, false);
		return 1;
	}
	// This cache belongs to one spawn attempt, so include all inputs that can
	// change the result. A false value records an already rejected column.
	lua_pushinteger(L, base_pos.X);
	lua_pushliteral(L, ":");
	lua_pushinteger(L, base_pos.Z);
	lua_pushliteral(L, ":");
	lua_pushinteger(L, base_pos.Y);
	lua_pushliteral(L, ":");
	lua_pushinteger(L, minimum);
	lua_pushliteral(L, ":");
	lua_pushinteger(L, maximum);
	lua_concat(L, 9);
	const int key_index = lua_gettop(L);
	lua_pushvalue(L, key_index);
	lua_rawget(L, 4);
	if (lua_isboolean(L, -1)) {
		const bool result = lua_toboolean(L, -1);
		lua_pop(L, 2);
		lua_pushboolean(L, result);
		return 1;
	}
	if (lua_isnumber(L, -1)) {
		const lua_Number depth = lua_tonumber(L, -1);
		lua_pop(L, 2);
		lua_pushboolean(L, depth >= minimum && depth <= maximum);
		return 1;
	}
	lua_pop(L, 1);

	auto finish = [&](bool result, std::optional<lua_Number> depth = std::nullopt) {
		lua_pushvalue(L, key_index);
		if (depth)
			lua_pushnumber(L, *depth);
		else
			lua_pushboolean(L, result);
		lua_rawset(L, 4);
		lua_pop(L, 1); // cache key
		lua_pushboolean(L, result);
		return 1;
	};
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const auto read_node = [&](pos_t y, MapNode *node) {
		const v3pos_t pos(base_pos.X, y, base_pos.Z);
		if (!env->isActiveBlock(nodeBlockPosition(pos)))
			return false;
		*node = map.getNodeTry(pos);
		return node->getContent() != CONTENT_IGNORE;
	};
	std::optional<pos_t> surface_y;
	for (lua_Integer offset = 0; offset <= maximum; ++offset) {
		const pos_t probe_y = base_pos.Y + offset;
		if (probe_y < -limit || probe_y > limit)
			return finish(false);
		MapNode node;
		if (!read_node(probe_y, &node))
			return finish(false);
		const ContentFeatures &features = ndef->get(node);
		if (features.liquid_type == LIQUID_NONE || features.getGroup("water") <= 0 ||
				features.getGroup("lava") > 0) {
			if (!features.walkable && node.getContent() != CONTENT_AIR)
				return finish(false);
			surface_y = probe_y - 1;
			break;
		}
	}
	if (!surface_y)
		return finish(false);
	lua_Integer depth = 0;
	for (lua_Integer offset = 0; offset <= maximum; ++offset) {
		const pos_t y = *surface_y - offset;
		if (y < -limit || y > limit)
			return finish(false);
		MapNode node;
		if (!read_node(y, &node))
			return finish(false);
		const ContentFeatures &features = ndef->get(node);
		if (features.liquid_type != LIQUID_NONE && features.getGroup("water") > 0 &&
				features.getGroup("lava") <= 0) {
			++depth;
		} else if (features.walkable && features.liquid_type == LIQUID_NONE &&
				   features.damage_per_second <= 0.0f) {
			return finish(depth >= minimum && depth <= maximum, depth);
		} else {
			return finish(false);
		}
	}
	return finish(false);
}

int ModApiFmMob::l_native_mob_spawn_roof(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3opos_t position = checkOposPos(L, 1);
	const double limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit * BS ||
			std::abs(position.Y) > limit * BS || std::abs(position.Z) > limit * BS) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t base_pos = oposToPos(position, BS);
	const lua_Integer max_distance = luaL_checkinteger(L, 2);
	if (max_distance < 0 || max_distance > 512 ||
			std::abs(static_cast<std::int64_t>(base_pos.X)) > limit ||
			std::abs(static_cast<std::int64_t>(base_pos.Z)) > limit ||
			base_pos.Y < -limit || base_pos.Y + max_distance > limit) {
		lua_pushboolean(L, false);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	for (lua_Integer offset = 1; offset <= max_distance; ++offset) {
		const MapNode node =
				map.getNodeTry(v3pos_t(base_pos.X, base_pos.Y + offset, base_pos.Z));
		if (node.getContent() == CONTENT_IGNORE) {
			lua_pushboolean(L, false);
			return 1;
		}
		if (ndef->get(node).walkable) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_geometry(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 3;
	}
	const v3opos_t position = checkOposPos(L, 1);
	const v3opos_t ground_position = checkOposPos(L, 2);
	const FmMobSpawnContext *spawn_context = testFmMobSpawnContext(L, 3);
	const bool swims = spawn_context ? readParam<bool>(L, 4) : false;
	const bool check_adjacent_water =
			spawn_context ? spawn_context->rule_gates.requires_adjacent_water && !swims
						  : readParam<bool>(L, 3);
	const bool check_natural_stone =
			spawn_context ? spawn_context->rule_gates.natural_stone_patch
						  : readParam<bool>(L, 4);
	const lua_Integer chamber_radius = spawn_context
											   ? spawn_context->rule_gates.chamber_radius
											   : luaL_checkinteger(L, 5);
	const lua_Integer chamber_height = spawn_context
											   ? spawn_context->rule_gates.chamber_height
											   : luaL_checkinteger(L, 6);
	const double limit = fm_mob_limits::max_position_nodes;
	const auto in_bounds = [&](const v3pos_t &pos) {
		return std::abs(static_cast<std::int64_t>(pos.X)) <= limit &&
			   std::abs(static_cast<std::int64_t>(pos.Y)) <= limit &&
			   std::abs(static_cast<std::int64_t>(pos.Z)) <= limit;
	};
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || !std::isfinite(ground_position.X) ||
			!std::isfinite(ground_position.Y) || !std::isfinite(ground_position.Z) ||
			std::abs(position.X) > limit * BS || std::abs(position.Y) > limit * BS ||
			std::abs(position.Z) > limit * BS ||
			std::abs(ground_position.X) > limit * BS ||
			std::abs(ground_position.Y) > limit * BS ||
			std::abs(ground_position.Z) > limit * BS || chamber_radius < 0 ||
			chamber_radius > 4 || chamber_height < 0 || chamber_height > 8) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 3;
	}
	const v3pos_t ground = oposToPos(ground_position, BS);
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	Map &map = env->getMap();
	bool adjacent_water = !check_adjacent_water;
	if (check_adjacent_water) {
		if (ground.X <= -limit || ground.X >= limit || ground.Z <= -limit ||
				ground.Z >= limit || ground.Y < -limit + 1 || ground.Y > limit - 2) {
			adjacent_water = false;
		} else {
			constexpr int offsets[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
			for (const auto &offset : offsets) {
				for (pos_t dy = -1; dy <= 2 && !adjacent_water; ++dy) {
					const v3pos_t probe(
							ground.X + offset[0], ground.Y + dy, ground.Z + offset[1]);
					if (!in_bounds(probe))
						continue;
					const MapNode node = map.getNodeTry(probe);
					if (node.getContent() == CONTENT_IGNORE)
						continue;
					const ContentFeatures &features = ndef->get(node);
					if (features.liquid_type != LIQUID_NONE &&
							features.getGroup("water") > 0 &&
							features.getGroup("lava") <= 0) {
						adjacent_water = true;
						break;
					}
				}
				if (adjacent_water)
					break;
			}
		}
	}
	bool natural_stone = !check_natural_stone;
	if (check_natural_stone) {
		const pos_t x = static_cast<pos_t>(std::floor(position.X / BS + 0.5));
		const pos_t y = static_cast<pos_t>(std::floor(position.Y / BS - 0.1));
		const pos_t z = static_cast<pos_t>(std::floor(position.Z / BS + 0.5));
		int count = 0;
		natural_stone = true;
		for (pos_t dx = -1; dx <= 1 && natural_stone; ++dx) {
			for (pos_t dz = -1; dz <= 1; ++dz) {
				const v3pos_t probe(x + dx, y, z + dz);
				if (!in_bounds(probe) || !env->isActiveBlock(nodeBlockPosition(probe))) {
					natural_stone = false;
					break;
				}
				const MapNode node = map.getNodeTry(probe);
				if (node.getContent() == CONTENT_IGNORE) {
					natural_stone = false;
					break;
				}
				const ContentFeatures &features = ndef->get(node);
				const std::string &name = features.name;
				const bool known_stone = name == "default:stone" ||
										 name == "default:desert_stone" ||
										 name == "default:sandstone" ||
										 name == "default:desert_sandstone" ||
										 name == "default:silver_sandstone" ||
										 name.rfind("default:stone_with_", 0) == 0;
				if (features.walkable &&
						(features.getGroup("mob_natural_stone") > 0 || known_stone))
					++count;
			}
		}
		natural_stone = natural_stone && count >= 5;
	}
	bool chamber_clear = chamber_radius == 0;
	if (chamber_radius > 0) {
		const pos_t x = static_cast<pos_t>(std::floor(position.X / BS + 0.5));
		const pos_t y = static_cast<pos_t>(std::floor(position.Y / BS + 0.01));
		const pos_t z = static_cast<pos_t>(std::floor(position.Z / BS + 0.5));
		chamber_clear = true;
		for (pos_t dx = -chamber_radius; dx <= chamber_radius && chamber_clear; ++dx) {
			for (pos_t dz = -chamber_radius; dz <= chamber_radius && chamber_clear;
					++dz) {
				for (pos_t dy = 0; dy < chamber_height; ++dy) {
					const v3pos_t probe(x + dx, y + dy, z + dz);
					if (!in_bounds(probe) ||
							!env->isActiveBlock(nodeBlockPosition(probe))) {
						chamber_clear = false;
						break;
					}
					const MapNode node = map.getNodeTry(probe);
					if (node.getContent() == CONTENT_IGNORE) {
						chamber_clear = false;
						break;
					}
					const ContentFeatures &features = ndef->get(node);
					if (features.walkable || features.liquid_type != LIQUID_NONE ||
							features.damage_per_second > 0.0f) {
						chamber_clear = false;
						break;
					}
				}
			}
		}
	}
	lua_pushboolean(L, adjacent_water);
	lua_pushboolean(L, natural_stone);
	lua_pushboolean(L, chamber_clear);
	return 3;
}
