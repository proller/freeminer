// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_queries_common.h"

int ModApiFmMob::l_native_mob_spawn_prey_context(lua_State *L)
{
	auto *context = testFmMobSpawnContext(L, 1);
	if (!context || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const auto &gates = context->rule_gates;
	if (!gates.prey_species.empty()) {
		lua_pushcfunction(L, l_has_native_mob_species_near);
		lua_pushvalue(L, 2);
		lua_createtable(L, static_cast<int>(gates.prey_species.size()), 0);
		for (std::size_t i = 0; i < gates.prey_species.size(); ++i) {
			const auto &name = gates.prey_species[i];
			lua_pushlstring(L, name.data(), name.size());
			lua_rawseti(L, -2, static_cast<int>(i + 1));
		}
		lua_pushinteger(L, gates.prey_radius);
		lua_pushinteger(L, gates.prey_min_count);
		if (lua_pcall(L, 4, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		const bool found = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!found) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	if (gates.prey_lua_entities.empty()) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushcfunction(L, l_native_mob_spawn_lua_prey);
	lua_pushvalue(L, 2);
	lua_createtable(L, static_cast<int>(gates.prey_lua_entities.size()), 0);
	for (std::size_t i = 0; i < gates.prey_lua_entities.size(); ++i) {
		const auto &name = gates.prey_lua_entities[i];
		lua_pushlstring(L, name.data(), name.size());
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_pushinteger(L, gates.prey_lua_radius);
	lua_pushinteger(L, gates.prey_lua_min_count);
	if (lua_pcall(L, 4, 1, 0) != 0)
		return lua_error(L);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_column_impl(lua_State *L, int base_index)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 3;
	}
	const lua_Integer x = luaL_checkinteger(L, base_index + 1);
	const lua_Integer z = luaL_checkinteger(L, base_index + 2);
	const lua_Integer y = luaL_checkinteger(L, base_index + 3);
	const bool swims = readParam<bool>(L, base_index + 4);
	const bool swims_in_lava = readParam<bool>(L, base_index + 5);
	const lua_Number bottom = luaL_checknumber(L, base_index + 6);
	FmMobSpawnContext *spawn_context = testFmMobSpawnContext(L, base_index + 7);
	const lua_Integer column_base_y =
			luaL_checkinteger(L, base_index + (spawn_context ? 8 : 12));
	FmMobSpawnContext::RuleGates fallback_rule_gates;
	const FmMobSpawnContext::RuleGates *rule_gates = nullptr;
	std::size_t selector_count = 0;
	lua_Number min_player_distance, max_player_distance;
	if (spawn_context) {
		selector_count = spawn_context->selectors.size();
		min_player_distance = spawn_context->min_player_distance;
		max_player_distance = spawn_context->max_player_distance;
		rule_gates = &spawn_context->rule_gates;
	} else {
		if (!lua_istable(L, base_index + 7)) {
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushnil(L);
			return 3;
		}
		selector_count = lua_objlen(L, base_index + 7);
		if (!lua_istable(L, base_index + 8)) {
			lua_pushnil(L);
			return 1;
		}
		min_player_distance = luaL_checknumber(L, base_index + 9);
		max_player_distance = luaL_checknumber(L, base_index + 10);
		if (!readSpawnRuleGates(L, base_index + 11, fallback_rule_gates)) {
			lua_pushnil(L);
			return 1;
		}
		rule_gates = &fallback_rule_gates;
	}
	if (!std::isfinite(min_player_distance) || !std::isfinite(max_player_distance)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(bottom) || x < -limit || x > limit || z < -limit || z > limit ||
			y < -limit || y + 1 > limit) {
		lua_pushnil(L);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	// This server-thread API runs once per candidate height; retain collision
	// shape capacity instead of allocating a fresh vector for every column.
	thread_local std::vector<aabb3f> boxes;
	const u32 daynight_ratio =
			spawn_context ? spawn_context->daynight_ratio
						  : time_to_daynight_ratio(env->getTimeOfDay(), true);
	const v3pos_t ground_pos(
			static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z));
	bool ground_loaded = false;
	// The legacy no-emerge map lookup is s16 based; candidate bounds above
	// make this conversion lossless and preserve get_node_or_nil semantics.
	const MapNode ground =
			map.getNode(v3s16(ground_pos.X, ground_pos.Y, ground_pos.Z), &ground_loaded);
	lua_pushboolean(L, true);
	if (ground_loaded && ground.getContent() != CONTENT_IGNORE)
		lua_pushstring(L, ndef->get(ground).name.c_str());
	else
		lua_pushnil(L);

	double mob_y = swims ? static_cast<double>(y) : static_cast<double>(y + 1);
	std::optional<double> support_top;
	if (!swims && ground_loaded && ground.getContent() != CONTENT_IGNORE &&
			ndef->get(ground).walkable) {
		boxes.clear();
		boxes.reserve(4);
		ground.getCollisionBoxes(ndef, &boxes, ground.getNeighbors(ground_pos, &map));
		for (const aabb3f &box : boxes) {
			if (box.MinEdge.X <= 0.0f && box.MinEdge.Z <= 0.0f && box.MaxEdge.X >= 0.0f &&
					box.MaxEdge.Z >= 0.0f)
				support_top =
						std::max<double>(support_top.value_or(-INFINITY), box.MaxEdge.Y);
		}
		if (support_top)
			mob_y = y + *support_top - bottom;
	}
	double player_distance_squared = std::numeric_limits<double>::infinity();
	if (spawn_context) {
		for (const auto &player : spawn_context->players) {
			const double dx = player.x - static_cast<double>(x);
			const double dy = player.y - mob_y;
			const double dz = player.z - static_cast<double>(z);
			player_distance_squared =
					std::min(player_distance_squared, dx * dx + dy * dy + dz * dz);
		}
	} else {
		const std::size_t player_count = lua_objlen(L, base_index + 8);
		for (std::size_t i = 1; i <= player_count; ++i) {
			lua_rawgeti(L, base_index + 8, i);
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				lua_pushnil(L);
				return 1;
			}
			lua_getfield(L, -1, "x");
			const lua_Number player_x = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, -1, "y");
			const lua_Number player_y = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, -1, "z");
			const lua_Number player_z = lua_tonumber(L, -1);
			lua_pop(L, 2);
			if (!std::isfinite(player_x) || !std::isfinite(player_y) ||
					!std::isfinite(player_z)) {
				lua_pushnil(L);
				return 1;
			}
			const double dx = player_x - static_cast<double>(x);
			const double dy = player_y - mob_y;
			const double dz = player_z - static_cast<double>(z);
			player_distance_squared =
					std::min(player_distance_squared, dx * dx + dy * dy + dz * dz);
		}
	}
	const double player_distance = std::sqrt(player_distance_squared);
	lua_pushnumber(L, mob_y);

	const v3pos_t light_pos =
			doubleToPos(v3d(static_cast<double>(x), mob_y, static_cast<double>(z)), 1.0);
	const bool light_pos_supported = light_pos.X >= std::numeric_limits<s16>::min() &&
									 light_pos.X <= std::numeric_limits<s16>::max() &&
									 light_pos.Y >= std::numeric_limits<s16>::min() &&
									 light_pos.Y <= std::numeric_limits<s16>::max() &&
									 light_pos.Z >= std::numeric_limits<s16>::min() &&
									 light_pos.Z <= std::numeric_limits<s16>::max();
	bool light_position_valid = false;
	std::optional<int> light_level;
	if (light_pos_supported) {
		// get_node_light uses the legacy s16 map lookup; bounds-check before
		// this lossless conversion at the API boundary.
		const MapNode light_node = map.getNode(
				v3s16(light_pos.X, light_pos.Y, light_pos.Z), &light_position_valid);
		if (light_position_valid) {
			light_level = light_node.getLightBlend(
					daynight_ratio, ndef->getLightingFlags(light_node));
			lua_pushinteger(L, *light_level);
		} else {
			lua_pushnil(L);
		}
	} else {
		lua_pushnil(L);
	}
	if (support_top)
		lua_pushnumber(L, *support_top);
	else
		lua_pushnil(L);
	const ContentFeatures *ground_features =
			ground_loaded && ground.getContent() != CONTENT_IGNORE ? &ndef->get(ground)
																   : nullptr;
	bool matches_selector = false;
	if (spawn_context) {
		for (const auto &selector : spawn_context->selectors) {
			if (ground_features &&
					(selector.name == ground_features->name ||
							(selector.has_group &&
									ground_features->getGroup(selector.group) > 0)))
				matches_selector = true;
		}
	} else {
		for (std::size_t i = 1; i <= selector_count; ++i) {
			lua_rawgeti(L, base_index + 7, i);
			if (lua_type(L, -1) != LUA_TSTRING) {
				lua_pop(L, 1);
				lua_pushnil(L);
				return 1;
			}
			const std::string_view selector(lua_tostring(L, -1));
			if (ground_features && (selector == ground_features->name ||
										   (selector.compare(0, 6, "group:") == 0 &&
												   ground_features->getGroup(std::string(
														   selector.substr(6))) > 0)))
				matches_selector = true;
			lua_pop(L, 1);
		}
	}
	const v3opos_t mob_opos(static_cast<opos_t>(x) * BS, static_cast<opos_t>(mob_y) * BS,
			static_cast<opos_t>(z) * BS);
	const bool mob_position_in_bounds =
			std::isfinite(mob_opos.X) && std::isfinite(mob_opos.Y) &&
			std::isfinite(mob_opos.Z) &&
			std::abs(mob_opos.X) <= fm_mob_limits::max_position_world &&
			std::abs(mob_opos.Y) <= fm_mob_limits::max_position_world &&
			std::abs(mob_opos.Z) <= fm_mob_limits::max_position_world;
	const bool distance_allowed = player_distance >= min_player_distance &&
								  player_distance <= max_player_distance;
	const char *initial_rejection = nullptr;
	if (!distance_allowed) {
		initial_rejection = "player_distance";
	} else if (!ground_features) {
		initial_rejection = "unloaded";
	} else if (swims &&
			   (!matches_selector || ground_features->liquid_type == LIQUID_NONE ||
					   (swims_in_lava && ground_features->getGroup("lava") <= 0) ||
					   (!swims_in_lava &&
							   (ground_features->getGroup("water") <= 0 ||
									   ground_features->getGroup("lava") > 0)))) {
		initial_rejection = swims_in_lava ? "lava_habitat" : "water_habitat";
	} else if (!swims && (!matches_selector || !ground_features->walkable)) {
		initial_rejection = "ground";
	}
	const char *middle_rejection = nullptr;
	if (!initial_rejection && swims && !swims_in_lava &&
			(rule_gates->water_depth_min || rule_gates->water_depth_max)) {
		const int minimum = rule_gates->water_depth_min.value_or(0);
		const int maximum = rule_gates->water_depth_max.value_or(128);
		if (!matchesSpawnWaterDepth(*env, map, ndef, ground_pos, minimum, maximum))
			middle_rejection = "water_depth";
	}
	// This check used to make a separate Lua-to-C++ call for each applicable
	// candidate. Keep it between water depth and the later hazard/light gates,
	// as that is where the Lua evaluator reports this rejection.
	const char *geometry_rejection = nullptr;
	if (!initial_rejection && !middle_rejection && !swims &&
			rule_gates->requires_adjacent_water) {
		if (!matchesSpawnAdjacentWater(map, ndef, ground_pos))
			geometry_rejection = "water_habitat";
	}
	const bool mob_block_active =
			distance_allowed && mob_position_in_bounds &&
			env->isActiveBlock(nodeBlockPosition(oposToPos(mob_opos, BS)));
	const bool ground_block_active =
			distance_allowed && env->isActiveBlock(nodeBlockPosition(ground_pos));
	std::optional<double> progression_distance;
	std::optional<int> region_band;
	if (spawn_context && spawn_context->has_progression_center) {
		const double dx = static_cast<double>(x) - spawn_context->progression_center_x;
		const double dz = static_cast<double>(z) - spawn_context->progression_center_z;
		const double distance = std::hypot(dx, dz);
		if (std::isfinite(distance)) {
			progression_distance = distance;
			region_band = std::clamp(
					static_cast<int>(
							std::floor(distance / spawn_context->progression_band_width)),
					0, 15);
		}
	}
	std::optional<bool> progression_allowed;
	std::optional<bool> region_band_allowed;
	if (progression_distance && spawn_context) {
		const auto &gates = spawn_context->rule_gates;
		if (gates.progression_min_radius || gates.progression_max_radius) {
			progression_allowed =
					(!gates.progression_min_radius ||
							*progression_distance >= *gates.progression_min_radius) &&
					(!gates.progression_max_radius ||
							*progression_distance <= *gates.progression_max_radius);
		}
		if (region_band && (gates.region_min_band || gates.region_max_band)) {
			region_band_allowed =
					(!gates.region_min_band || *region_band >= *gates.region_min_band) &&
					(!gates.region_max_band || *region_band <= *gates.region_max_band);
		}
	}
	const char *later_rejection = nullptr;
	if (!initial_rejection && !middle_rejection) {
		const bool hazardous =
				(ground_features && ground_features->damage_per_second > 0.0f &&
						!(swims_in_lava && ground_features->getGroup("lava") > 0)) ||
				(ground_features && ground_features->getGroup("lava") > 0 &&
						!swims_in_lava) ||
				(!swims && ground_features &&
						ground_features->liquid_type != LIQUID_NONE);
		if (hazardous)
			later_rejection = "hazard";
		else if (!mob_block_active || !ground_block_active)
			later_rejection = "inactive_block";
		else if (!light_level || *light_level < rule_gates->min_light ||
				 *light_level > rule_gates->max_light ||
				 (rule_gates->requires_dark && *light_level > 7))
			later_rejection = "light";
		else if ((rule_gates->height_min && mob_y < *rule_gates->height_min) ||
				 (rule_gates->height_max && mob_y > *rule_gates->height_max))
			later_rejection = "height";
	}
	const char *terrain_rejection = nullptr;
	if (spawn_context && !initial_rejection && !middle_rejection && !later_rejection &&
			(rule_gates->depth_min || rule_gates->depth_max)) {
		const pos_t base_y = static_cast<pos_t>(column_base_y);
		if (column_base_y - 8 < -limit || column_base_y > limit ||
				column_base_y + rule_gates->surface_search + 10 > limit) {
			terrain_rejection = "terrain_depth";
		} else {
			const auto cache_key =
					std::make_tuple(static_cast<pos_t>(x), static_cast<pos_t>(z), base_y);
			std::optional<double> surface_y;
			bool cache_found = false;
			if (spawn_context) {
				auto cached = spawn_context->surface_depth_cache.find(cache_key);
				if (cached != spawn_context->surface_depth_cache.end()) {
					surface_y = cached->second;
					cache_found = true;
				}
			}
			if (!cache_found && spawn_context) {
				const double first_y = oposToPos(mob_opos, BS).Y - 1.0;
				const double last_y =
						static_cast<double>(base_y) + rule_gates->surface_search + 9.0;
				if (std::isfinite(first_y) && std::isfinite(last_y) &&
						last_y >= first_y && last_y - first_y <= 2048.0) {
					std::optional<double> found_surface;
					bool complete = true;
					for (double sample_y = first_y; sample_y <= last_y; sample_y += 1.0) {
						const v3pos_t ground_sample =
								doubleToPos(v3d(x, sample_y, z), 1.0);
						const v3pos_t above_sample =
								doubleToPos(v3d(x, sample_y + 1.0, z), 1.0);
						if (!env->isActiveBlock(nodeBlockPosition(ground_sample)) ||
								!env->isActiveBlock(nodeBlockPosition(above_sample))) {
							complete = false;
							break;
						}
						const MapNode ground_node = map.getNodeTry(ground_sample);
						const MapNode above_node = map.getNodeTry(above_sample);
						if (ground_node.getContent() == CONTENT_IGNORE ||
								above_node.getContent() == CONTENT_IGNORE) {
							complete = false;
							break;
						}
						if (ndef->get(ground_node).walkable &&
								!ndef->get(above_node).walkable)
							found_surface = sample_y + 1.0;
					}
					if (complete)
						surface_y = found_surface;
				}
				spawn_context->surface_depth_cache[cache_key] = surface_y;
			}
			if (!surface_y) {
				terrain_rejection = "terrain_depth";
			} else {
				const double depth = *surface_y - mob_y;
				if (depth < 0.0 || depth > rule_gates->surface_search ||
						depth < rule_gates->depth_min.value_or(0) ||
						depth > rule_gates->depth_max.value_or(512))
					terrain_rejection = "terrain_depth";
			}
		}
	}
	const char *slope_rejection = nullptr;
	if (spawn_context && !swims && !initial_rejection && !middle_rejection &&
			!later_rejection && !terrain_rejection &&
			(rule_gates->surface_slope_min || rule_gates->surface_slope_max)) {
		const v3pos_t node_position = oposToPos(mob_opos, BS);
		const double limit_nodes = fm_mob_limits::max_position_nodes;
		if (std::abs(static_cast<std::int64_t>(node_position.X)) > limit_nodes ||
				std::abs(static_cast<std::int64_t>(node_position.Y)) > limit_nodes ||
				std::abs(static_cast<std::int64_t>(node_position.Z)) > limit_nodes) {
			slope_rejection = "surface_slope";
		} else {
			double lowest = node_position.Y;
			double highest = node_position.Y;
			for (int dx = -1; dx <= 1 && !slope_rejection; ++dx) {
				for (int dz = -1; dz <= 1 && !slope_rejection; ++dz) {
					if (dx == 0 && dz == 0)
						continue;
					const pos_t x = node_position.X + dx;
					const pos_t z = node_position.Z + dz;
					if (x < -limit_nodes || x > limit_nodes || z < -limit_nodes ||
							z > limit_nodes) {
						slope_rejection = "surface_slope";
						break;
					}
					const auto key = std::make_pair(x, z);
					auto cached = spawn_context->surface_slope_cache.find(key);
					std::optional<double> surface_y;
					bool cache_found = cached != spawn_context->surface_slope_cache.end();
					if (cache_found)
						surface_y = cached->second;
					if (!cache_found) {
						for (int sample_y = node_position.Y + 2;
								sample_y >= node_position.Y - 4; --sample_y) {
							const v3pos_t ground_pos(x, sample_y - 1, z);
							const v3pos_t above_pos(x, sample_y, z);
							if (!env->isActiveBlock(nodeBlockPosition(ground_pos)) ||
									!env->isActiveBlock(nodeBlockPosition(above_pos))) {
								slope_rejection = "surface_slope";
								break;
							}
							const MapNode ground_node = map.getNodeTry(ground_pos);
							const MapNode above_node = map.getNodeTry(above_pos);
							if (ground_node.getContent() == CONTENT_IGNORE ||
									above_node.getContent() == CONTENT_IGNORE) {
								slope_rejection = "surface_slope";
								break;
							}
							const ContentFeatures &ground_features =
									ndef->get(ground_node);
							if (ground_features.walkable &&
									!ndef->get(above_node).walkable &&
									ground_features.liquid_type == LIQUID_NONE &&
									ground_features.damage_per_second <= 0.0f) {
								surface_y = sample_y;
								break;
							}
						}
						spawn_context->surface_slope_cache[key] = surface_y;
					}
					if (slope_rejection)
						break;
					if (!surface_y) {
						slope_rejection = "surface_slope";
						break;
					}
					lowest = std::min(lowest, *surface_y);
					highest = std::max(highest, *surface_y);
				}
			}
			const double minimum = rule_gates->surface_slope_min.value_or(0.0);
			const double maximum = rule_gates->surface_slope_max.value_or(8.0);
			const double slope = highest - lowest;
			if (!slope_rejection && (slope < minimum || slope > maximum))
				slope_rejection = "surface_slope";
		}
	}
	if (!geometry_rejection && !initial_rejection && !middle_rejection &&
			!later_rejection && !terrain_rejection && !slope_rejection &&
			rule_gates->natural_stone_patch &&
			!matchesSpawnNaturalStone(*env, map, ndef, mob_opos))
		geometry_rejection = "natural_stone";
	if (!geometry_rejection && !initial_rejection && !middle_rejection &&
			!later_rejection && !terrain_rejection && !slope_rejection &&
			rule_gates->chamber_radius > 0 &&
			!matchesSpawnChamber(*env, map, ndef, mob_opos,
					static_cast<pos_t>(rule_gates->chamber_radius),
					static_cast<pos_t>(rule_gates->chamber_height)))
		geometry_rejection = "chamber_clearance";
	const char *roof_rejection = nullptr;
	if (spawn_context && rule_gates->roof_max_distance && !initial_rejection &&
			!middle_rejection && !later_rejection && !terrain_rejection &&
			!slope_rejection) {
		const v3pos_t roof_start = oposToPos(mob_opos, BS);
		const int max_distance = *rule_gates->roof_max_distance;
		if (roof_start.Y < -limit || roof_start.Y + max_distance > limit) {
			roof_rejection = "roof";
		} else {
			bool found_roof = false;
			for (int offset = 1; offset <= max_distance; ++offset) {
				const MapNode node = map.getNodeTry(
						v3pos_t(roof_start.X, roof_start.Y + offset, roof_start.Z));
				if (node.getContent() == CONTENT_IGNORE) {
					roof_rejection = "roof";
					break;
				}
				if (ndef->get(node).walkable) {
					found_roof = true;
					break;
				}
			}
			if (!found_roof)
				roof_rejection = "roof";
		}
	}
	std::optional<bool> entrance_matches;
	if (spawn_context && !swims && rule_gates->entrance_max_distance &&
			!initial_rejection && !middle_rejection && !later_rejection &&
			!geometry_rejection && !terrain_rejection && !slope_rejection &&
			!roof_rejection) {
		entrance_matches = matchesSpawnEntrance(*env, *spawn_context,
				v3opos_t(static_cast<opos_t>(x), static_cast<opos_t>(mob_y),
						static_cast<opos_t>(z)),
				column_base_y);
	}
	const bool entrance_allows_biome = swims || !rule_gates->entrance_max_distance ||
									   (entrance_matches && *entrance_matches);
	std::optional<bool> biome_matches;
	std::optional<bool> prey_matches;
	std::optional<bool> protected_position;
	if (spawn_context && !initial_rejection && !middle_rejection && !later_rejection &&
			!geometry_rejection && !terrain_rejection && !slope_rejection &&
			!roof_rejection && entrance_allows_biome &&
			(!progression_allowed || *progression_allowed) &&
			(!region_band_allowed || *region_band_allowed)) {
		prey_matches = matchesSpawnPrey(*env, *spawn_context,
				v3opos_t(static_cast<opos_t>(x) * BS, static_cast<opos_t>(mob_y) * BS,
						static_cast<opos_t>(z) * BS));
	}
	// Keep protection after required-prey evaluation and before biome filtering,
	// matching the Lua candidate gate order without returning to Lua for a
	// position-table based core.is_protected call.
	if (prey_matches && *prey_matches)
		protected_position =
				env->getScriptIface()->fm_mob_IsProtected(oposToPos(mob_opos, BS));
	if (rule_gates->biome_filter_enabled && !initial_rejection && !middle_rejection &&
			!later_rejection && !geometry_rejection && !terrain_rejection &&
			!slope_rejection && !roof_rejection && entrance_allows_biome &&
			(!progression_allowed || *progression_allowed) &&
			(!region_band_allowed || *region_band_allowed)) {
		const v3pos_t biome_position =
				rule_gates->biome_check_ground ? ground_pos : oposToPos(mob_opos, BS);
		biome_matches = matchesSpawnBiome(*env, *rule_gates, biome_position);
	}
	const char *candidate_rejection = nullptr;
	if (initial_rejection)
		candidate_rejection = initial_rejection;
	else if (middle_rejection)
		candidate_rejection = middle_rejection;
	else if (geometry_rejection && std::strcmp(geometry_rejection, "water_habitat") == 0)
		candidate_rejection = geometry_rejection;
	else if (later_rejection)
		candidate_rejection = later_rejection;
	else if (terrain_rejection)
		candidate_rejection = terrain_rejection;
	else if (slope_rejection)
		candidate_rejection = slope_rejection;
	else if (geometry_rejection)
		candidate_rejection = geometry_rejection;
	else if (roof_rejection)
		candidate_rejection = roof_rejection;
	else if (!swims && rule_gates->entrance_max_distance &&
			 (!entrance_matches || !*entrance_matches))
		candidate_rejection = "entrance";
	else if ((rule_gates->progression_min_radius || rule_gates->progression_max_radius) &&
			 (!progression_allowed || !*progression_allowed))
		candidate_rejection = "progression_radius";
	else if ((rule_gates->region_min_band || rule_gates->region_max_band) &&
			 (!region_band_allowed || !*region_band_allowed))
		candidate_rejection = "region_band";
	else if ((!rule_gates->prey_species.empty() ||
					 !rule_gates->prey_lua_entities.empty()) &&
			 (!prey_matches || !*prey_matches))
		candidate_rejection = "prey_unavailable";
	else if (!protected_position)
		candidate_rejection = "protection_unavailable";
	else if (*protected_position)
		candidate_rejection = "protected";
	else if (rule_gates->biome_filter_enabled && (!biome_matches || !*biome_matches))
		candidate_rejection = "biome";
	std::optional<double> climate_temperature;
	std::optional<double> climate_humidity;
	std::optional<double> liquid_heat_adjustment;
	bool temperature_allowed = false;
	bool humidity_allowed = false;
	if (!candidate_rejection && lua_isuserdata(L, base_index + 9)) {
		std::optional<std::array<double, 6>> collision_box;
		bool valid_collision_box = true;
		if (!lua_isnil(L, base_index + 11)) {
			if (!lua_istable(L, base_index + 11)) {
				valid_collision_box = false;
			} else {
				std::array<double, 6> box{};
				for (int i = 0; i < 6; ++i) {
					lua_rawgeti(L, base_index + 11, i + 1);
					if (lua_type(L, -1) != LUA_TNUMBER)
						valid_collision_box = false;
					else
						box[i] = lua_tonumber(L, -1);
					lua_pop(L, 1);
					if (!std::isfinite(box[i]))
						valid_collision_box = false;
				}
				if (box[0] > box[3] || box[1] > box[4] || box[2] > box[5])
					valid_collision_box = false;
				if (valid_collision_box)
					collision_box = box;
			}
		}
		fm_mob_climate::Limits limits;
		limits.has_climate_limits = !lua_isnoneornil(L, base_index + 12) ||
									!lua_isnoneornil(L, base_index + 13) ||
									!lua_isnoneornil(L, base_index + 14) ||
									!lua_isnoneornil(L, base_index + 15) ||
									!lua_isnoneornil(L, base_index + 16);
		limits.temperature_limits_numeric = lua_type(L, base_index + 12) == LUA_TNUMBER &&
											lua_type(L, base_index + 13) == LUA_TNUMBER &&
											lua_type(L, base_index + 16) == LUA_TNUMBER;
		limits.humidity_limits_numeric = lua_type(L, base_index + 14) == LUA_TNUMBER &&
										 lua_type(L, base_index + 15) == LUA_TNUMBER;
		limits.minimum_temperature = limits.temperature_limits_numeric
											 ? lua_tonumber(L, base_index + 12)
											 : 0.0;
		limits.maximum_temperature = limits.temperature_limits_numeric
											 ? lua_tonumber(L, base_index + 13)
											 : 0.0;
		limits.minimum_humidity =
				limits.humidity_limits_numeric ? lua_tonumber(L, base_index + 14) : 0.0;
		limits.maximum_humidity =
				limits.humidity_limits_numeric ? lua_tonumber(L, base_index + 15) : 0.0;
		limits.water_heat_offset = limits.temperature_limits_numeric
										   ? lua_tonumber(L, base_index + 16)
										   : 0.0;
		limits.configured_water_heat_offset =
				lua_isnumber(L, base_index + 16) ? lua_tonumber(L, base_index + 16) : 0.0;
		const fm_mob_climate::Result climate = fm_mob_climate::sample(*env,
				{static_cast<double>(x), mob_y, static_cast<double>(z)}, true,
				lua_toboolean(L, base_index + 10), collision_box, swims_in_lava, limits,
				fm_mob_climate::testContext(L, base_index + 9));
		if (climate.temperature)
			climate_temperature = climate.temperature;
		if (climate.humidity)
			climate_humidity = climate.humidity;
		if (climate.liquid_heat_adjustment)
			liquid_heat_adjustment = climate.liquid_heat_adjustment;
		temperature_allowed =
				valid_collision_box && climate.temperature_allowed.value_or(false);
		humidity_allowed = climate.humidity_allowed.value_or(false);
	}
	if (!candidate_rejection && !temperature_allowed)
		candidate_rejection = "temperature";
	else if (!candidate_rejection && !humidity_allowed)
		candidate_rejection = "humidity";
	else if (!candidate_rejection && !swims && !support_top)
		candidate_rejection = "support";
	lua_pushnumber(L, player_distance);
	if (candidate_rejection)
		lua_pushstring(L, candidate_rejection);
	else
		lua_pushnil(L);
	if (climate_temperature)
		lua_pushnumber(L, *climate_temperature);
	else
		lua_pushnil(L);
	if (climate_humidity)
		lua_pushnumber(L, *climate_humidity);
	else
		lua_pushnil(L);
	if (liquid_heat_adjustment)
		lua_pushnumber(L, *liquid_heat_adjustment);
	else
		lua_pushnil(L);
	lua_pushboolean(L, temperature_allowed);
	lua_pushboolean(L, humidity_allowed);
	return 12;
}

// Evaluate the ordered vertical candidates in one native entry. Untraced calls
// return compact rejection statuses and payloads only for viable candidates;
// trace calls retain the detailed flattened row layout.
int ModApiFmMob::l_native_mob_spawn_column(lua_State *L)
{
	return l_native_mob_spawn_column_impl(L, 0);
}

int ModApiFmMob::l_native_mob_spawn_column_batch_impl(lua_State *L, int base_index)
{
	const lua_Integer start_y = luaL_checkinteger(L, base_index + 3);
	const lua_Integer y_offset = luaL_checkinteger(L, base_index + 7);
	const bool trace_enabled = lua_toboolean(L, base_index + 8) != 0;
	const lua_Integer first_row = luaL_optinteger(L, base_index + 9, 0);
	if (y_offset < -8 || y_offset > 8) {
		lua_pushnil(L);
		return 1;
	}
	if (first_row < 0 || first_row > 17) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer x = luaL_checkinteger(L, base_index + 1);
	const lua_Integer z = luaL_checkinteger(L, base_index + 2);
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *context = testFmMobSpawnContext(L, base_index + 4);
	if (!context) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer column_base_y = luaL_checkinteger(L, base_index + 5);
	lua_settop(L, base_index + 16);
	lua_pushvalue(L, base_index + 4);
	lua_replace(L, base_index + 7);
	lua_pushvalue(L, base_index + 6);
	lua_replace(L, base_index + 9);
	lua_pushinteger(L, column_base_y);
	lua_replace(L, base_index + 8);
	lua_pushboolean(L, context->swims);
	lua_replace(L, base_index + 4);
	lua_pushboolean(L, context->swims_in_lava);
	lua_replace(L, base_index + 5);
	lua_pushnumber(L, context->bottom);
	lua_replace(L, base_index + 6);
	lua_pushboolean(L, context->needs_humidity);
	lua_replace(L, base_index + 10);
	if (context->swims && context->has_collision_box) {
		lua_createtable(L, 6, 0);
		for (int i = 0; i < 6; ++i) {
			lua_pushnumber(L, context->collision_box[i]);
			lua_rawseti(L, -2, i + 1);
		}
		lua_replace(L, base_index + 11);
	} else {
		lua_pushnil(L);
		lua_replace(L, base_index + 11);
	}
	const auto set_optional_number = [L](int index, const std::optional<double> &value) {
		if (value)
			lua_pushnumber(L, *value);
		else
			lua_pushnil(L);
		lua_replace(L, index);
	};
	set_optional_number(base_index + 12, context->minimum_temperature);
	set_optional_number(base_index + 13, context->maximum_temperature);
	set_optional_number(base_index + 14, context->minimum_humidity);
	set_optional_number(base_index + 15, context->maximum_humidity);
	lua_pushnumber(L, context->water_heat_offset);
	lua_replace(L, base_index + 16);
	// Untraced calls stop at the first viable height. If insertion fails, Lua
	// resumes at next_row, so later heights are not probed on common successes.
	int rows_index = 0;
	if (trace_enabled) {
		lua_newtable(L);
		rows_index = lua_gettop(L);
	}
	int next_row = static_cast<int>(first_row);
	bool found_candidate = false;
	std::optional<double> candidate_y;
	const auto record_rejection = [context](const char *reason) {
		++context->attempt_rejections[reason];
	};
	static constexpr std::array<double, 6> default_collision_box = {
			-0.5, -0.5, -0.5, 0.5, 0.5, 0.5};
	const auto &validation_box =
			context->has_collision_box ? context->collision_box : default_collision_box;
	const lua_Integer limit = fm_mob_limits::max_position_nodes;
	for (int row = trace_enabled ? 0 : static_cast<int>(first_row); row < 17; ++row) {
		if (!trace_enabled)
			next_row = row + 1;
		const int delta = row - 8;
		const lua_Integer y = start_y + ((y_offset + delta + 24) % 17) - 8;
		const bool in_bounds = x >= -limit && x <= limit && z >= -limit && z <= limit &&
							   y >= -limit && y + 1 <= limit;
		if (in_bounds) {
			// The column evaluator appends twelve results to the stack. Give it a
			// fresh input frame so those results cannot overwrite persistent batch
			// arguments or the next candidate's y slot.
			const int column_frame = lua_gettop(L);
			lua_pushvalue(L, base_index + 1);
			lua_pushvalue(L, base_index + 2);
			lua_pushinteger(L, y);
			lua_pushvalue(L, base_index + 4);
			lua_pushvalue(L, base_index + 5);
			lua_pushvalue(L, base_index + 6);
			lua_pushvalue(L, base_index + 7);
			lua_pushvalue(L, base_index + 8);
			lua_pushvalue(L, base_index + 9);
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushinteger(L, y);
			lua_replace(L, column_frame + 3);
			const int result_count = l_native_mob_spawn_column_impl(L, column_frame);
			const int first_result = lua_gettop(L) - result_count + 1;
			const char *rejection = nullptr;
			if (!trace_enabled && result_count == 12) {
				if (lua_type(L, first_result + 6) == LUA_TSTRING)
					rejection = lua_tostring(L, first_result + 6);
				else if (!lua_toboolean(L, first_result + 10))
					rejection = "temperature";
				else if (!lua_toboolean(L, first_result + 11))
					rejection = "humidity";
			}
			const char *volume_rejection = nullptr;
			if (!trace_enabled && !rejection && result_count == 12) {
				volume_rejection = fmValidateNativeMobSpawnCandidate(env,
						static_cast<double>(x), lua_tonumber(L, first_result + 2),
						static_cast<double>(z), static_cast<double>(y), validation_box,
						context->swims, context->swims_in_lava,
						context->rule_gates.extra_headroom, context->check_support,
						context->check_collision);
				if (volume_rejection)
					rejection = volume_rejection;
			}
			if (!trace_enabled && (rejection || result_count != 12)) {
				record_rejection(rejection ? rejection : "native_column_unavailable");
			} else if (!trace_enabled) {
				candidate_y = lua_tonumber(L, first_result + 2);
				found_candidate = true;
				next_row = row + 1;
			} else {
				for (int field = 1; field <= 12; ++field) {
					if (field <= result_count)
						lua_pushvalue(L, first_result + field - 1);
					else
						lua_pushnil(L);
					lua_rawseti(L, rows_index, row * 13 + field);
				}
				lua_pushboolean(L, true);
				lua_rawseti(L, rows_index, row * 13 + 13);
			}
			lua_settop(L, column_frame - 1);
			if (found_candidate)
				break;
		} else {
			if (!trace_enabled) {
				record_rejection("position_bounds");
				next_row = row + 1;
			} else {
				for (int field = 1; field <= 12; ++field) {
					if (field == 3)
						lua_pushnumber(
								L, static_cast<double>(y) + (context->swims ? 0.0 : 1.0));
					else if (field == 7)
						lua_pushliteral(L, "position_bounds");
					else
						lua_pushnil(L);
					lua_rawseti(L, rows_index, row * 13 + field);
				}
				lua_pushboolean(L, false);
				lua_rawseti(L, rows_index, row * 13 + 13);
			}
		}
	}
	if (!trace_enabled) {
		if (candidate_y)
			lua_pushnumber(L, *candidate_y);
		else
			lua_pushnil(L);
		lua_pushinteger(L, next_row);
	}
	lua_pushinteger(L, start_y);
	lua_replace(L, base_index + 3);
	return trace_enabled ? 1 : 2;
}

int ModApiFmMob::l_native_mob_spawn_column_batch(lua_State *L)
{
	return l_native_mob_spawn_column_batch_impl(L, 0);
}
