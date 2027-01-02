// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_queries_common.h"

int ModApiFmMob::l_native_mob_spawn_biome_name(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || !lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	const char *axes[] = {"x", "y", "z"};
	for (const char *axis : axes) {
		lua_getfield(L, 1, axis);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
						   std::isfinite(lua_tonumber(L, -1)) &&
						   lua_tonumber(L, -1) >= std::numeric_limits<s16>::min() &&
						   lua_tonumber(L, -1) <= std::numeric_limits<s16>::max();
		lua_pop(L, 1);
		if (!valid) {
			lua_pushnil(L);
			return 1;
		}
	}
	const v3pos_t position = check_v3pos(L, 1);
	Server *server = env->getServer();
	EmergeManager *emerge = server ? server->getEmergeManager() : nullptr;
	const BiomeGen *biomegen = emerge ? emerge->getBiomeGen() : nullptr;
	if (!biomegen) {
		lua_pushnil(L);
		return 1;
	}
	const v3s16 biome_position(static_cast<s16>(position.X), static_cast<s16>(position.Y),
			static_cast<s16>(position.Z));
	const Biome *biome = biomegen->calcBiomeAtPoint(biome_position);
	if (!biome || biome->index == OBJDEF_INVALID_INDEX || biome->name.empty()) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, biome->name.data(), biome->name.size());
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_context_biome_matches(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *context = testFmMobSpawnContext(L, 2);
	if (!env || !context || !context->rule_gates.biome_filter_enabled ||
			!lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	const char *axes[] = {"x", "y", "z"};
	for (const char *axis : axes) {
		lua_getfield(L, 1, axis);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
						   std::isfinite(lua_tonumber(L, -1)) &&
						   lua_tonumber(L, -1) >= std::numeric_limits<s16>::min() &&
						   lua_tonumber(L, -1) <= std::numeric_limits<s16>::max();
		lua_pop(L, 1);
		if (!valid) {
			lua_pushnil(L);
			return 1;
		}
	}
	const v3pos_t position = check_v3pos(L, 1);
	Server *server = env->getServer();
	EmergeManager *emerge = server ? server->getEmergeManager() : nullptr;
	const BiomeGen *biomegen = emerge ? emerge->getBiomeGen() : nullptr;
	if (!biomegen) {
		lua_pushnil(L);
		return 1;
	}
	const v3s16 biome_position(static_cast<s16>(position.X), static_cast<s16>(position.Y),
			static_cast<s16>(position.Z));
	const Biome *biome = biomegen->calcBiomeAtPoint(biome_position);
	if (!biome || biome->index == OBJDEF_INVALID_INDEX || biome->name.empty()) {
		lua_pushnil(L);
		return 1;
	}
	const bool matches = std::find(context->rule_gates.biomes.begin(),
								 context->rule_gates.biomes.end(),
								 biome->name) != context->rule_gates.biomes.end();
	lua_pushboolean(L, matches);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_context_dominant_rejection(lua_State *L)
{
	auto *context = testFmMobSpawnContext(L, 1);
	if (!context || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	std::map<std::string, int> counts;
	for (const auto &[reason, count] : context->attempt_rejections)
		counts[reason] = count;
	const int failures = 2;
	std::size_t entries = 0;
	lua_pushnil(L);
	while (lua_next(L, failures)) {
		if (lua_type(L, -2) != LUA_TSTRING || !lua_isnumber(L, -1) || ++entries > 64) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const lua_Number count = lua_tonumber(L, -1);
		if (!std::isfinite(count) || count < 1 || std::floor(count) != count ||
				count > 1000000) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const std::string reason = lua_tostring(L, -2);
		counts[reason] += static_cast<int>(count);
		lua_pop(L, 1);
	}
	std::string most_common = "no_candidate";
	int most_common_count = 0;
	for (const auto &[reason, count] : counts) {
		if (reason != "ground" &&
				(count > most_common_count ||
						(count == most_common_count && reason < most_common))) {
			most_common = reason;
			most_common_count = count;
		}
	}
	if (most_common_count == 0 && counts.count("ground") != 0)
		most_common = "ground";
	lua_pushlstring(L, most_common.data(), most_common.size());
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_context_entrance(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *context = testFmMobSpawnContext(L, 2);
	if (!env || !context || !lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	if (!context->rule_gates.entrance_max_distance) {
		lua_pushboolean(L, true);
		return 1;
	}
	const v3opos_t position = check_v3o(L, 1);
	const lua_Integer column_base_y = luaL_checkinteger(L, 3);
	const auto matches = matchesSpawnEntrance(*env, *context, position, column_base_y);
	if (matches)
		lua_pushboolean(L, *matches);
	else
		lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_context_lava_edge(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *context = testFmMobSpawnContext(L, 2);
	if (!env || !context || !context->rule_gates.lava_edge_radius) {
		lua_pushnil(L);
		return 1;
	}
	const v3pos_t center = check_v3pos(L, 1);
	const int radius = *context->rule_gates.lava_edge_radius;
	const pos_t limit = fm_mob_limits::max_position_nodes;
	if (radius < 1 || radius > 6 || center.X - radius < -limit ||
			center.X + radius > limit || center.Y - radius < -limit ||
			center.Y + radius > limit || center.Z - radius < -limit ||
			center.Z + radius > limit) {
		lua_pushboolean(L, false);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	constexpr int offsets[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
	std::vector<v3pos_t> path_targets;
	path_targets.reserve(4);
	for (pos_t dx = -radius; dx <= radius; ++dx) {
		for (pos_t dy = -radius; dy <= radius; ++dy) {
			for (pos_t dz = -radius; dz <= radius; ++dz) {
				if (dx * dx + dy * dy + dz * dz > radius * radius)
					continue;
				const v3pos_t lava_position(center.X + dx, center.Y + dy, center.Z + dz);
				if (!env->isActiveBlock(nodeBlockPosition(lava_position))) {
					lua_pushnil(L);
					return 1;
				}
				const MapNode lava_node = map.getNodeTry(lava_position);
				if (lava_node.getContent() == CONTENT_IGNORE) {
					lua_pushnil(L);
					return 1;
				}
				if (ndef->get(lava_node).getGroup("lava") <= 0)
					continue;
				for (const auto &offset : offsets) {
					const v3pos_t ground_position(center.X + dx + offset[0],
							center.Y + dy, center.Z + dz + offset[1]);
					const v3pos_t body_position(
							ground_position.X, ground_position.Y + 1, ground_position.Z);
					if (!env->isActiveBlock(nodeBlockPosition(ground_position)) ||
							!env->isActiveBlock(nodeBlockPosition(body_position))) {
						lua_pushnil(L);
						return 1;
					}
					const MapNode ground_node = map.getNodeTry(ground_position);
					const MapNode body_node = map.getNodeTry(body_position);
					if (ground_node.getContent() == CONTENT_IGNORE ||
							body_node.getContent() == CONTENT_IGNORE)
						continue;
					const ContentFeatures &ground = ndef->get(ground_node);
					const ContentFeatures &body = ndef->get(body_node);
					if (ground_node.getContent() == CONTENT_UNKNOWN ||
							body_node.getContent() == CONTENT_UNKNOWN ||
							ground.name.empty() || body.name.empty() ||
							!ground.walkable || ground.liquid_type != LIQUID_NONE ||
							ground.getGroup("lava") > 0 ||
							ground.damage_per_second > 0.0f || body.walkable ||
							body.liquid_type != LIQUID_NONE ||
							body.getGroup("lava") > 0 || path_targets.size() >= 4)
						continue;
					path_targets.emplace_back(
							ground_position.X, ground_position.Y + 1, ground_position.Z);
				}
			}
		}
	}
	if (path_targets.empty()) {
		lua_pushboolean(L, false);
		return 1;
	}
	const auto routes =
			fm_mob_find_ground_paths(map, ndef, center, path_targets, 1, 1, true);
	if (!routes) {
		lua_pushnil(L);
		return 1;
	}
	if (std::find(routes->begin(), routes->end(), true) != routes->end()) {
		lua_pushboolean(L, true);
		return 1;
	}
	// stop_after_first may return only a prefix; a partial negative answer must
	// fall back to the full Lua compatibility path.
	if (routes->size() != path_targets.size()) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_lua_prey(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || !lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	auto readPositionField = [L](const char *field) {
		lua_getfield(L, 1, field);
		const lua_Number value = lua_isnumber(L, -1)
										 ? lua_tonumber(L, -1)
										 : std::numeric_limits<lua_Number>::quiet_NaN();
		lua_pop(L, 1);
		return value;
	};
	const lua_Number x = readPositionField("x");
	const lua_Number y = readPositionField("y");
	const lua_Number z = readPositionField("z");
	const lua_Number radius = luaL_checknumber(L, 3);
	const lua_Integer minimum = luaL_checkinteger(L, 4);
	if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
			!std::isfinite(radius) || radius < 0.0 || radius > 64.0 || minimum < 1 ||
			minimum > 128 || std::abs(x) > fm_mob_limits::max_position_nodes ||
			std::abs(y) > fm_mob_limits::max_position_nodes ||
			std::abs(z) > fm_mob_limits::max_position_nodes) {
		lua_pushnil(L);
		return 1;
	}
	std::unordered_set<std::string> wanted;
	const std::size_t name_count = lua_objlen(L, 2);
	if (name_count == 0 || name_count > 16) {
		lua_pushnil(L);
		return 1;
	}
	for (std::size_t i = 1; i <= name_count; ++i) {
		lua_rawgeti(L, 2, static_cast<int>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		wanted.emplace(lua_tostring(L, -1));
		lua_pop(L, 1);
	}
	const v3opos_t center(x * BS, y * BS, z * BS);
	std::vector<ServerActiveObjectPtr> objects;
	env->getMobEnvironment().getObjectsInsideRadiusOpos(objects, center,
			static_cast<float>(radius * BS), [](const ServerActiveObjectPtr &object) {
				return object && !object->isGone();
			});
	if (objects.size() > 256) {
		lua_pushboolean(L, false);
		return 1;
	}
	int found = 0;
	for (const auto &object : objects) {
		if (!object || object->getType() != ACTIVEOBJECT_TYPE_LUAENTITY)
			continue;
		auto *entity = dynamic_cast<LuaEntitySAO *>(object.get());
		if (!entity)
			continue;
		const std::string name = entity->getName();
		if (name != "__builtin:item" && wanted.count(name) && ++found >= minimum) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}
