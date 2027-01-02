#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_select.h"
#include "lua_api/fm_mob_spawn_scheduler_context.h"
#include "lua_api/fm_l_mob_spawn_validation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <limits>
#include <map>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <sstream>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/c_content.h"
#include "common/c_converter.h"
#include "daynightratio.h"
#include "emerge.h"
#include "gamedef.h"
#include "lua_api/l_object.h"
#include "lua_api/fm_l_mob_climate.h"
#include "mapblock.h"
#include "mapgen/mg_biome.h"
#include "server/fm_mob_sao.h"
#include "server/fm_mob_limits.h"
#include "server/fm_mob_path.h"
#include "server/fm_mob_population.h"
#include "server/fm_mob_trace.h"
#include "server.h"
#include "servermap.h"
#include "serverenvironment.h"
#include "server/serveractiveobject.h"
#include "server/luaentity_sao.h"
#include "scripting_server.h"
#include "util/numeric.h"

namespace
{
v3bpos_t nodeBlockPosition(v3pos_t pos)
{
	const auto block = [](pos_t node) {
		pos_t result = node / MAP_BLOCKSIZE;
		if (node % MAP_BLOCKSIZE < 0)
			--result;
		return static_cast<bpos_t>(result);
	};
	return {block(pos.X), block(pos.Y), block(pos.Z)};
}

constexpr const char *FM_MOB_SPAWN_CONTEXT_METATABLE = "freeminer.mob_spawn_context";

struct FmMobSpawnContext
{
	struct RuleGates
	{
		int min_light = 0;
		int max_light = 15;
		bool requires_dark = false;
		std::optional<double> height_min;
		std::optional<double> height_max;
		std::optional<int> water_depth_min;
		std::optional<int> water_depth_max;
		std::optional<int> depth_min;
		std::optional<int> depth_max;
		int surface_search = 128;
		double extra_headroom = 0.0;
		std::optional<double> surface_slope_min;
		std::optional<double> surface_slope_max;
		std::optional<int> entrance_max_distance;
		std::optional<int> lava_edge_radius;
		std::optional<int> roof_max_distance;
		bool requires_adjacent_water = false;
		bool natural_stone_patch = false;
		int chamber_radius = 0;
		int chamber_height = 0;
		bool biome_filter_enabled = false;
		bool biome_check_ground = false;
		bool allow_missing_biome = false;
		std::vector<std::string> biomes;
		std::optional<double> progression_min_radius;
		std::optional<double> progression_max_radius;
		std::optional<int> region_min_band;
		std::optional<int> region_max_band;
		std::vector<std::string> prey_species;
		std::unordered_set<std::string> prey_species_lookup;
		int prey_radius = 16;
		int prey_min_count = 1;
		std::vector<std::string> prey_lua_entities;
		std::unordered_set<std::string> prey_lua_entity_lookup;
		int prey_lua_radius = 16;
		int prey_lua_min_count = 1;
	};
	struct Selector
	{
		std::string name;
		std::string group;
		bool has_group = false;
	};
	std::vector<Selector> selectors;
	struct PlayerPosition
	{
		double x;
		double y;
		double z;
	};
	struct LuaPreyObject
	{
		std::string name;
		v3opos_t position;
		bool is_lua_entity = false;
	};
	std::vector<PlayerPosition> players;
	std::vector<LuaPreyObject> lua_prey_snapshot;
	v3opos_t lua_prey_snapshot_origin;
	bool lua_prey_snapshot_valid = false;
	std::map<std::tuple<pos_t, pos_t, pos_t>, std::optional<double>> surface_depth_cache;
	std::map<std::pair<pos_t, pos_t>, std::optional<double>> surface_slope_cache;
	int entrance_path_checks = 0;
	bool prey_population_refreshed = false;
	std::unordered_map<std::string, int> attempt_rejections;
	bool swims = false;
	bool swims_in_lava = false;
	bool needs_humidity = false;
	bool has_collision_box = false;
	std::array<double, 6> collision_box{};
	bool check_support = false;
	bool check_collision = false;
	double bottom = -0.5;
	std::optional<double> minimum_temperature;
	std::optional<double> maximum_temperature;
	std::optional<double> minimum_humidity;
	std::optional<double> maximum_humidity;
	double water_heat_offset = 0.0;
	double min_player_distance = 0.0;
	double max_player_distance = 0.0;
	double max_per_region = 0.0;
	double region_radius = 0.0;
	bool has_progression_center = false;
	double progression_center_x = 0.0;
	double progression_center_z = 0.0;
	double progression_band_width = 0.0;
	u32 daynight_ratio = 0;
	RuleGates rule_gates;
};

void resetSpawnAttemptState(FmMobSpawnContext &context, ServerEnvironment &env)
{
	context.prey_population_refreshed = false;
	context.attempt_rejections.clear();
	context.lua_prey_snapshot.clear();
	if (context.lua_prey_snapshot.capacity() > 512)
		std::vector<FmMobSpawnContext::LuaPreyObject>().swap(context.lua_prey_snapshot);
	context.lua_prey_snapshot_valid = false;
	context.daynight_ratio = time_to_daynight_ratio(env.getTimeOfDay(), true);
	context.surface_depth_cache.clear();
	context.surface_slope_cache.clear();
	context.entrance_path_checks = 0;
}

bool readSpawnMobRuntimeOptions(lua_State *L, int index, FmMobSpawnContext &context)
{
	if (!lua_istable(L, index))
		return false;
	context.swims = false;
	context.swims_in_lava = false;
	context.needs_humidity = false;
	context.has_collision_box = false;
	context.collision_box = {};
	context.check_support = false;
	context.check_collision = false;
	context.bottom = -0.5;
	context.minimum_temperature.reset();
	context.maximum_temperature.reset();
	context.minimum_humidity.reset();
	context.maximum_humidity.reset();
	context.water_heat_offset = 0.0;
	const auto read_boolean = [L, index](const char *name, bool &value) {
		lua_getfield(L, index, name);
		const bool valid = lua_isnil(L, -1) || lua_isboolean(L, -1);
		value = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return valid;
	};
	if (!read_boolean("swims", context.swims) ||
			!read_boolean("swims_in_lava", context.swims_in_lava))
		return false;
	lua_getfield(L, index, "initial_properties");
	if (!lua_isnil(L, -1) && !lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	if (lua_istable(L, -1)) {
		bool physical = true;
		bool collide_with_objects = true;
		lua_getfield(L, -1, "physical");
		const bool physical_valid = lua_isnil(L, -1) || lua_isboolean(L, -1);
		if (lua_isboolean(L, -1))
			physical = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, -1, "collide_with_objects");
		const bool collide_valid = lua_isnil(L, -1) || lua_isboolean(L, -1);
		if (lua_isboolean(L, -1))
			collide_with_objects = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!physical_valid || !collide_valid) {
			lua_pop(L, 2);
			return false;
		}
		context.check_support = !context.swims && physical;
		context.check_collision = physical && collide_with_objects;
		lua_getfield(L, -1, "collisionbox");
		if (!lua_isnil(L, -1)) {
			if (!lua_istable(L, -1)) {
				lua_pop(L, 2);
				return false;
			}
			for (int i = 0; i < 6; ++i) {
				lua_rawgeti(L, -1, i + 1);
				if (lua_type(L, -1) != LUA_TNUMBER) {
					lua_pop(L, 3);
					return false;
				}
				context.collision_box[i] = lua_tonumber(L, -1);
				lua_pop(L, 1);
				if (!std::isfinite(context.collision_box[i])) {
					lua_pop(L, 2);
					return false;
				}
			}
			if (context.collision_box[0] > context.collision_box[3] ||
					context.collision_box[1] > context.collision_box[4] ||
					context.collision_box[2] > context.collision_box[5]) {
				lua_pop(L, 2);
				return false;
			}
			context.has_collision_box = true;
			context.bottom = context.collision_box[1];
		}
		lua_pop(L, 1);
	} else {
		context.check_support = !context.swims;
	}
	lua_pop(L, 1);
	const auto read_optional_number = [L, index](const char *name,
											  std::optional<double> &value) {
		lua_getfield(L, index, name);
		if (lua_isnil(L, -1)) {
			value.reset();
			lua_pop(L, 1);
			return true;
		}
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	if (!read_optional_number("spawn_min_temperature", context.minimum_temperature) ||
			!read_optional_number("spawn_max_temperature", context.maximum_temperature) ||
			!read_optional_number("spawn_min_humidity", context.minimum_humidity) ||
			!read_optional_number("spawn_max_humidity", context.maximum_humidity))
		return false;
	lua_getfield(L, index, "water_heat_offset");
	if (lua_isnil(L, -1)) {
		context.water_heat_offset = 0.0;
	} else if (lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1))) {
		context.water_heat_offset = lua_tonumber(L, -1);
	} else {
		lua_pop(L, 1);
		return false;
	}
	lua_pop(L, 1);
	context.needs_humidity =
			context.minimum_humidity && context.maximum_humidity &&
			(*context.minimum_humidity > 0.0 || *context.maximum_humidity < 100.0);
	return true;
}

bool pushRegisteredNativeMobDefinition(lua_State *L, int index)
{
	if (lua_istable(L, index)) {
		lua_pushvalue(L, index);
		return true;
	}
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_native_mobs");
	lua_pushvalue(L, index);
	lua_gettable(L, -2);
	lua_replace(L, base + 1);
	lua_pop(L, 1);
	return lua_istable(L, -1);
}

bool readSpawnPlayerPositions(
		lua_State *L, int index, std::vector<FmMobSpawnContext::PlayerPosition> &players)
{
	if (!lua_istable(L, index))
		return false;
	const std::size_t count = lua_objlen(L, index);
	players.clear();
	players.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, index, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			players.clear();
			return false;
		}
		lua_getfield(L, -1, "x");
		const lua_Number x = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "y");
		const lua_Number y = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "z");
		const lua_Number z = lua_tonumber(L, -1);
		lua_pop(L, 2);
		if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
			players.clear();
			return false;
		}
		players.push_back({x, y, z});
	}
	return true;
}

bool readSpawnRuleGates(lua_State *L, int index, FmMobSpawnContext::RuleGates &gates)
{
	if (!lua_istable(L, index))
		return false;
	auto readLight = [&](const char *field, int &value) {
		lua_getfield(L, index, field);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER;
		const double number = valid ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (!valid || !std::isfinite(number) || std::floor(number) != number ||
				number < 0 || number > 15)
			return false;
		value = static_cast<int>(number);
		return true;
	};
	auto readHeight = [&](const char *field, std::optional<double> &value) {
		lua_getfield(L, index, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return true;
		}
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return false;
		}
		const double number = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(number))
			return false;
		value = number;
		return true;
	};
	auto readOptionalRadius = [&](const char *field, std::optional<double> &value) {
		lua_getfield(L, index, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return true;
		}
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return false;
		}
		const double number = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(number) || number < 0.0)
			return false;
		value = number;
		return true;
	};
	auto readOptionalBand = [&](const char *field, std::optional<int> &value) {
		lua_getfield(L, index, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return true;
		}
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return false;
		}
		const double number = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(number) || std::floor(number) != number || number < 0.0 ||
				number > 15.0)
			return false;
		value = static_cast<int>(number);
		return true;
	};
	auto readPositiveInt = [&](const char *field, int &value, int maximum) {
		lua_getfield(L, index, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return true;
		}
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return false;
		}
		const double number = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(number) || std::floor(number) != number || number < 1 ||
				number > maximum)
			return false;
		value = static_cast<int>(number);
		return true;
	};
	auto readWaterDepth = [&](const char *field, std::optional<int> &value) {
		lua_getfield(L, index, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return true;
		}
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return false;
		}
		const double number = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(number) || std::floor(number) != number || number < 0 ||
				number > 128)
			return false;
		value = static_cast<int>(number);
		return true;
	};
	auto readTerrainDepth = [&](const char *field, std::optional<int> &value) {
		lua_getfield(L, index, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return true;
		}
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return false;
		}
		const double number = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(number) || std::floor(number) != number || number < 0 ||
				number > 512)
			return false;
		value = static_cast<int>(number);
		return true;
	};
	if (!readTerrainDepth("depth_min", gates.depth_min) ||
			!readTerrainDepth("depth_max", gates.depth_max) ||
			!readPositiveInt("surface_search", gates.surface_search, 512))
		return false;
	if (!readHeight("surface_slope_min", gates.surface_slope_min) ||
			!readHeight("surface_slope_max", gates.surface_slope_max) ||
			(gates.surface_slope_min && *gates.surface_slope_min < 0.0) ||
			(gates.surface_slope_min && *gates.surface_slope_min > 8.0) ||
			(gates.surface_slope_max && *gates.surface_slope_max < 0.0) ||
			(gates.surface_slope_max && *gates.surface_slope_max > 8.0) ||
			(gates.surface_slope_min.value_or(0.0) >
					gates.surface_slope_max.value_or(8.0)))
		return false;
	lua_getfield(L, index, "entrance_max_distance");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return false;
		}
		const double distance = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(distance) || std::floor(distance) != distance ||
				distance < 1 || distance > 24)
			return false;
		gates.entrance_max_distance = static_cast<int>(distance);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, index, "lava_edge_radius");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return false;
		}
		const double radius = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(radius) || std::floor(radius) != radius || radius < 0 ||
				radius > 6)
			return false;
		gates.lava_edge_radius = static_cast<int>(radius);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, index, "roof_max_distance");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return false;
		}
		const double distance = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(distance) || std::floor(distance) != distance ||
				distance < 0 || distance > 512)
			return false;
		gates.roof_max_distance = static_cast<int>(distance);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, index, "requires_adjacent_water");
	if (lua_type(L, -1) != LUA_TBOOLEAN) {
		lua_pop(L, 1);
		return false;
	}
	gates.requires_adjacent_water = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, index, "natural_stone_patch");
	if (lua_type(L, -1) != LUA_TBOOLEAN) {
		lua_pop(L, 1);
		return false;
	}
	gates.natural_stone_patch = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, index, "chamber_radius");
	const bool has_chamber_radius = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, index, "chamber_height");
	const bool has_chamber_height = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_chamber_radius != has_chamber_height ||
			(has_chamber_radius &&
					(!readPositiveInt("chamber_radius", gates.chamber_radius, 4) ||
							!readPositiveInt("chamber_height", gates.chamber_height, 8) ||
							gates.chamber_radius < 1 || gates.chamber_height < 2)))
		return false;
	lua_getfield(L, index, "biomes");
	if (!lua_isnil(L, -1)) {
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		const int biomes_index = lua_gettop(L);
		const std::size_t biome_count = lua_objlen(L, biomes_index);
		if (biome_count == 0 || biome_count > 256) {
			lua_pop(L, 1);
			return false;
		}
		gates.biomes.reserve(biome_count);
		for (std::size_t i = 1; i <= biome_count; ++i) {
			lua_rawgeti(L, biomes_index, static_cast<int>(i));
			if (lua_type(L, -1) != LUA_TSTRING) {
				lua_pop(L, 2);
				return false;
			}
			const std::size_t length = lua_objlen(L, -1);
			if (length == 0 || length > 128) {
				lua_pop(L, 2);
				return false;
			}
			gates.biomes.emplace_back(lua_tostring(L, -1), length);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		gates.biome_filter_enabled = true;
	}
	auto readOptionalBoolean = [&](const char *field, bool &value) {
		lua_getfield(L, index, field);
		if (!lua_isnil(L, -1) && !lua_isboolean(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		if (lua_isboolean(L, -1))
			value = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return true;
	};
	if (!readOptionalBoolean("biome_check_ground", gates.biome_check_ground) ||
			!readOptionalBoolean("allow_missing_biome", gates.allow_missing_biome))
		return false;
	if (!readLight("min_light", gates.min_light) ||
			!readLight("max_light", gates.max_light) ||
			gates.max_light < gates.min_light ||
			!readHeight("height_min", gates.height_min) ||
			!readHeight("height_max", gates.height_max) ||
			!readWaterDepth("water_depth_min", gates.water_depth_min) ||
			!readWaterDepth("water_depth_max", gates.water_depth_max) ||
			!readOptionalRadius("progression_min_radius", gates.progression_min_radius) ||
			!readOptionalRadius("progression_max_radius", gates.progression_max_radius) ||
			!readOptionalBand("region_min_band", gates.region_min_band) ||
			!readOptionalBand("region_max_band", gates.region_max_band))
		return false;
	lua_getfield(L, index, "prey_lua_entities");
	if (!lua_isnil(L, -1)) {
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		const int prey_index = lua_gettop(L);
		const std::size_t count = lua_objlen(L, prey_index);
		if (count == 0 || count > 16) {
			lua_pop(L, 1);
			return false;
		}
		gates.prey_lua_entities.reserve(count);
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, prey_index, static_cast<int>(i));
			if (lua_type(L, -1) != LUA_TSTRING) {
				lua_pop(L, 2);
				return false;
			}
			gates.prey_lua_entities.emplace_back(lua_tostring(L, -1));
			gates.prey_lua_entity_lookup.emplace(lua_tostring(L, -1));
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (!readPositiveInt("prey_lua_radius", gates.prey_lua_radius, 64) ||
			!readPositiveInt("prey_lua_min_count", gates.prey_lua_min_count, 128))
		return false;
	lua_getfield(L, index, "prey_species");
	if (!lua_isnil(L, -1)) {
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		const int prey_index = lua_gettop(L);
		const std::size_t count = lua_objlen(L, prey_index);
		if (count == 0 || count > 16) {
			lua_pop(L, 1);
			return false;
		}
		gates.prey_species.reserve(count);
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, prey_index, static_cast<int>(i));
			if (lua_type(L, -1) != LUA_TSTRING) {
				lua_pop(L, 2);
				return false;
			}
			gates.prey_species.emplace_back(lua_tostring(L, -1));
			gates.prey_species_lookup.emplace(lua_tostring(L, -1));
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (!readPositiveInt("prey_radius", gates.prey_radius, 64) ||
			!readPositiveInt("prey_min_count", gates.prey_min_count, 128))
		return false;
	lua_getfield(L, index, "extra_headroom");
	if (!lua_isnil(L, -1)) {
		const double extra_headroom = lua_tonumber(L, -1);
		if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(extra_headroom) ||
				extra_headroom < 0.0 || extra_headroom > 16.0 ||
				std::floor(extra_headroom) != extra_headroom) {
			lua_pop(L, 1);
			return false;
		}
		gates.extra_headroom = extra_headroom;
	}
	lua_pop(L, 1);
	lua_getfield(L, index, "requires_dark");
	if (!lua_isnil(L, -1) && lua_type(L, -1) != LUA_TBOOLEAN) {
		lua_pop(L, 1);
		return false;
	}
	gates.requires_dark = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return (!gates.height_min || !gates.height_max ||
				   *gates.height_min <= *gates.height_max) &&
		   (!gates.water_depth_min || !gates.water_depth_max ||
				   *gates.water_depth_min <= *gates.water_depth_max) &&
		   (!gates.depth_min || !gates.depth_max ||
				   *gates.depth_min <= *gates.depth_max) &&
		   (!gates.progression_min_radius || !gates.progression_max_radius ||
				   *gates.progression_min_radius <= *gates.progression_max_radius) &&
		   (!gates.region_min_band || !gates.region_max_band ||
				   *gates.region_min_band <= *gates.region_max_band);
}

bool matchesSpawnWaterDepth(ServerEnvironment &env, Map &map, const NodeDefManager *ndef,
		const v3pos_t &base_pos, int minimum, int maximum)
{
	const pos_t limit = fm_mob_limits::max_position_nodes;
	if (minimum < 0 || maximum < minimum || maximum > 128 ||
			std::abs(static_cast<std::int64_t>(base_pos.X)) > limit ||
			std::abs(static_cast<std::int64_t>(base_pos.Y)) + maximum > limit ||
			std::abs(static_cast<std::int64_t>(base_pos.Z)) > limit)
		return false;
	const auto readNode = [&](pos_t y, MapNode &node) {
		const v3pos_t position(base_pos.X, y, base_pos.Z);
		if (!env.isActiveBlock(nodeBlockPosition(position)))
			return false;
		node = map.getNodeTry(position);
		return node.getContent() != CONTENT_IGNORE;
	};
	std::optional<pos_t> surface_y;
	for (int offset = 0; offset <= maximum; ++offset) {
		const pos_t probe_y = base_pos.Y + offset;
		MapNode node;
		if (!readNode(probe_y, node))
			return false;
		const ContentFeatures &features = ndef->get(node);
		if (features.liquid_type == LIQUID_NONE || features.getGroup("water") <= 0 ||
				features.getGroup("lava") > 0) {
			if (!features.walkable && features.name != "air")
				return false;
			surface_y = probe_y - 1;
			break;
		}
	}
	if (!surface_y)
		return false;
	int depth = 0;
	for (int offset = 0; offset <= maximum; ++offset) {
		const pos_t probe_y = *surface_y - offset;
		MapNode node;
		if (!readNode(probe_y, node))
			return false;
		const ContentFeatures &features = ndef->get(node);
		if (features.liquid_type != LIQUID_NONE && features.getGroup("water") > 0 &&
				features.getGroup("lava") <= 0) {
			++depth;
		} else if (features.walkable && features.liquid_type == LIQUID_NONE &&
				   features.damage_per_second <= 0.0f) {
			return depth >= minimum && depth <= maximum;
		} else {
			return false;
		}
	}
	return false;
}

bool spawnPositionInBounds(const v3pos_t &pos)
{
	const pos_t limit = fm_mob_limits::max_position_nodes;
	return std::abs(static_cast<std::int64_t>(pos.X)) <= limit &&
		   std::abs(static_cast<std::int64_t>(pos.Y)) <= limit &&
		   std::abs(static_cast<std::int64_t>(pos.Z)) <= limit;
}

bool matchesSpawnAdjacentWater(
		Map &map, const NodeDefManager *ndef, const v3pos_t &ground)
{
	const pos_t limit = fm_mob_limits::max_position_nodes;
	if (ground.X <= -limit || ground.X >= limit || ground.Z <= -limit ||
			ground.Z >= limit || ground.Y < -limit + 1 || ground.Y > limit - 2)
		return false;
	constexpr int offsets[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
	for (const auto &offset : offsets) {
		for (pos_t dy = -1; dy <= 2; ++dy) {
			const v3pos_t probe(
					ground.X + offset[0], ground.Y + dy, ground.Z + offset[1]);
			if (!spawnPositionInBounds(probe))
				continue;
			const MapNode node = map.getNodeTry(probe);
			if (node.getContent() == CONTENT_IGNORE)
				continue;
			const ContentFeatures &features = ndef->get(node);
			if (features.liquid_type != LIQUID_NONE && features.getGroup("water") > 0 &&
					features.getGroup("lava") <= 0)
				return true;
		}
	}
	return false;
}

bool matchesSpawnNaturalStone(ServerEnvironment &env, Map &map,
		const NodeDefManager *ndef, const v3opos_t &position)
{
	const pos_t x = static_cast<pos_t>(std::floor(position.X / BS + 0.5));
	const pos_t y = static_cast<pos_t>(std::floor(position.Y / BS - 0.1));
	const pos_t z = static_cast<pos_t>(std::floor(position.Z / BS + 0.5));
	int count = 0;
	for (pos_t dx = -1; dx <= 1; ++dx) {
		for (pos_t dz = -1; dz <= 1; ++dz) {
			const v3pos_t probe(x + dx, y, z + dz);
			if (!spawnPositionInBounds(probe) ||
					!env.isActiveBlock(nodeBlockPosition(probe)))
				return false;
			const MapNode node = map.getNodeTry(probe);
			if (node.getContent() == CONTENT_IGNORE)
				return false;
			const ContentFeatures &features = ndef->get(node);
			const std::string &name = features.name;
			const bool known_stone =
					name == "default:stone" || name == "default:desert_stone" ||
					name == "default:sandstone" || name == "default:desert_sandstone" ||
					name == "default:silver_sandstone" ||
					name.rfind("default:stone_with_", 0) == 0;
			if (features.walkable &&
					(features.getGroup("mob_natural_stone") > 0 || known_stone))
				++count;
		}
	}
	return count >= 5;
}

bool matchesSpawnChamber(ServerEnvironment &env, Map &map, const NodeDefManager *ndef,
		const v3opos_t &position, pos_t radius, pos_t height)
{
	const pos_t x = static_cast<pos_t>(std::floor(position.X / BS + 0.5));
	const pos_t y = static_cast<pos_t>(std::floor(position.Y / BS + 0.01));
	const pos_t z = static_cast<pos_t>(std::floor(position.Z / BS + 0.5));
	for (pos_t dx = -radius; dx <= radius; ++dx) {
		for (pos_t dz = -radius; dz <= radius; ++dz) {
			for (pos_t dy = 0; dy < height; ++dy) {
				const v3pos_t probe(x + dx, y + dy, z + dz);
				if (!spawnPositionInBounds(probe) ||
						!env.isActiveBlock(nodeBlockPosition(probe)))
					return false;
				const MapNode node = map.getNodeTry(probe);
				if (node.getContent() == CONTENT_IGNORE)
					return false;
				const ContentFeatures &features = ndef->get(node);
				if (features.walkable || features.liquid_type != LIQUID_NONE ||
						features.damage_per_second > 0.0f)
					return false;
			}
		}
	}
	return true;
}

std::optional<bool> matchesSpawnBiome(ServerEnvironment &env,
		const FmMobSpawnContext::RuleGates &gates, const v3pos_t &position)
{
	if (position.X < std::numeric_limits<s16>::min() ||
			position.X > std::numeric_limits<s16>::max() ||
			position.Y < std::numeric_limits<s16>::min() ||
			position.Y > std::numeric_limits<s16>::max() ||
			position.Z < std::numeric_limits<s16>::min() ||
			position.Z > std::numeric_limits<s16>::max())
		return gates.allow_missing_biome;
	Server *server = env.getServer();
	EmergeManager *emerge = server ? server->getEmergeManager() : nullptr;
	const BiomeGen *biomegen = emerge ? emerge->getBiomeGen() : nullptr;
	if (!biomegen)
		return std::nullopt;
	const v3s16 biome_position(static_cast<s16>(position.X), static_cast<s16>(position.Y),
			static_cast<s16>(position.Z));
	const Biome *biome = biomegen->calcBiomeAtPoint(biome_position);
	if (!biome || biome->index == OBJDEF_INVALID_INDEX || biome->name.empty())
		return gates.allow_missing_biome;
	return std::find(gates.biomes.begin(), gates.biomes.end(), biome->name) !=
		   gates.biomes.end();
}

std::optional<bool> matchesSpawnEntrance(ServerEnvironment &env,
		FmMobSpawnContext &context, const v3opos_t &position, lua_Integer column_base_y)
{
	const auto &gates = context.rule_gates;
	if (!gates.entrance_max_distance)
		return true;
	const pos_t limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit ||
			std::abs(position.Y) > limit || std::abs(position.Z) > limit ||
			column_base_y < -limit + 8 ||
			column_base_y > limit - gates.surface_search - 10)
		return std::nullopt;
	const pos_t surface_base_y = static_cast<pos_t>(column_base_y);
	const v3pos_t node_position = oposToPos(position * BS, BS);
	if (node_position.X < -limit || node_position.X > limit || node_position.Z < -limit ||
			node_position.Z > limit)
		return std::nullopt;
	const auto cache_key =
			std::make_tuple(node_position.X, node_position.Z, surface_base_y);
	std::optional<double> surface_y;
	const auto cached = context.surface_depth_cache.find(cache_key);
	if (cached != context.surface_depth_cache.end()) {
		surface_y = cached->second;
	} else {
		const double first_y = node_position.Y - 1.0;
		const double last_y = double(surface_base_y) + gates.surface_search + 9.0;
		if (last_y - first_y > 2048.0)
			return std::nullopt;
		Map &map = env.getMap();
		const NodeDefManager *ndef = env.getGameDef()->ndef();
		const auto block_is_loaded = [&](const v3pos_t &probe) {
			const v3bpos_t block = nodeBlockPosition(probe);
			return map.getBlockNoCreateNoEx(v3pos_t(block.X, block.Y, block.Z)) !=
				   nullptr;
		};
		bool complete = true;
		for (double sample_y = first_y; sample_y <= last_y; sample_y += 1.0) {
			const v3pos_t ground_pos =
					doubleToPos(v3d(node_position.X, sample_y, node_position.Z), 1.0);
			const v3pos_t above_pos = doubleToPos(
					v3d(node_position.X, sample_y + 1.0, node_position.Z), 1.0);
			const MapNode ground = map.getNodeTry(ground_pos);
			const MapNode above = map.getNodeTry(above_pos);
			if ((ground.getContent() == CONTENT_IGNORE && !block_is_loaded(ground_pos)) ||
					(above.getContent() == CONTENT_IGNORE &&
							!block_is_loaded(above_pos))) {
				complete = false;
				break;
			}
			if (ground.getContent() != CONTENT_IGNORE && ndef->get(ground).walkable &&
					!(above.getContent() != CONTENT_IGNORE && ndef->get(above).walkable))
				surface_y = sample_y + 1.0;
		}
		if (!complete)
			return std::nullopt;
		context.surface_depth_cache[cache_key] = surface_y;
	}
	if (!surface_y || *surface_y - position.Y < 0.0 ||
			*surface_y - position.Y > gates.surface_search ||
			*surface_y - position.Y > *gates.entrance_max_distance ||
			context.entrance_path_checks >= 4)
		return false;
	Map &map = env.getMap();
	const v3pos_t start = doubleToPos(v3d(position.X, position.Y, position.Z), 1.0);
	const auto routes = fm_mob_find_ground_paths(map, env.getGameDef()->ndef(), start,
			{v3pos_t(start.X, static_cast<pos_t>(*surface_y), start.Z)}, 1, 1, false);
	if (!routes)
		return std::nullopt;
	++context.entrance_path_checks;
	return !routes->empty() && routes->front();
}

int gcFmMobSpawnContext(lua_State *L)
{
	auto *context = static_cast<FmMobSpawnContext *>(lua_touserdata(L, 1));
	if (context)
		context->~FmMobSpawnContext();
	return 0;
}

FmMobSpawnContext *testFmMobSpawnContext(lua_State *L, int index)
{
	if (!lua_isuserdata(L, index) || !lua_getmetatable(L, index))
		return nullptr;
	luaL_getmetatable(L, FM_MOB_SPAWN_CONTEXT_METATABLE);
	const bool matches = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return matches ? static_cast<FmMobSpawnContext *>(lua_touserdata(L, index)) : nullptr;
}

bool matchesSpawnPrey(
		ServerEnvironment &env, FmMobSpawnContext &spawn_context, const v3opos_t &center)
{
	const auto &gates = spawn_context.rule_gates;
	std::size_t found = 0;
	const auto reached_minimum = [](std::size_t count, int minimum) {
		return count >= static_cast<std::size_t>(minimum);
	};
	if (!gates.prey_species.empty()) {
		auto &population = env.getMobEnvironment().getMobPopulationIndex();
		const float radius = static_cast<float>(gates.prey_radius * BS);
		const bool found_active = population.visitActiveSpeciesNear(
				gates.prey_species_lookup, center, radius, [&](u16 id) {
					auto *mob = dynamic_cast<FmMobSAO *>(env.getActiveObject(id));
					if (!mob || mob->isGone() || mob->getHP() <= 0)
						return false;
					++found;
					return reached_minimum(found, gates.prey_min_count);
				});
		if (!found_active) {
			if (!spawn_context.prey_population_refreshed) {
				population.refresh(env.getServerMap());
				spawn_context.prey_population_refreshed = true;
			}
			population.visitStoredSpeciesNear(env.getServerMap(),
					gates.prey_species_lookup, center, radius,
					[&](const std::string &, const v3opos_t &) {
						++found;
						return reached_minimum(found, gates.prey_min_count);
					});
		}
		if (!reached_minimum(found, gates.prey_min_count))
			return false;
	}
	if (gates.prey_lua_entities.empty())
		return true;
	const float radius = static_cast<float>(gates.prey_lua_radius * BS);
	const float radius_squared = radius * radius;
	if (!spawn_context.lua_prey_snapshot_valid ||
			spawn_context.lua_prey_snapshot_origin.X != center.X ||
			spawn_context.lua_prey_snapshot_origin.Z != center.Z ||
			std::abs(spawn_context.lua_prey_snapshot_origin.Y - center.Y) > 18.0 * BS) {
		spawn_context.lua_prey_snapshot.clear();
		thread_local std::vector<ServerActiveObjectPtr> objects;
		objects.clear();
		struct ClearObjectScratch
		{
			std::vector<ServerActiveObjectPtr> &objects;
			~ClearObjectScratch()
			{
				objects.clear();
				if (objects.capacity() > 512)
					std::vector<ServerActiveObjectPtr>().swap(objects);
			}
		} clear_object_scratch{objects};
		// A candidate column probes +/-8 nodes in height; allow two more nodes for
		// support-box offsets so every row can filter this one broader snapshot.
		const float snapshot_radius = radius + 18.0f * BS;
		env.getMobEnvironment().getObjectsInsideRadiusOpos(objects, center,
				snapshot_radius, [](const ServerActiveObjectPtr &object) {
					return object && !object->isGone();
				});
		spawn_context.lua_prey_snapshot.reserve(objects.size());
		for (const auto &object : objects) {
			if (!object)
				continue;
			FmMobSpawnContext::LuaPreyObject sample;
			sample.position = object->getBasePosition();
			if (object->getType() == ACTIVEOBJECT_TYPE_LUAENTITY) {
				if (auto *entity = dynamic_cast<LuaEntitySAO *>(object.get())) {
					sample.name = entity->getName();
					sample.is_lua_entity = true;
				}
			}
			spawn_context.lua_prey_snapshot.push_back(std::move(sample));
		}
		spawn_context.lua_prey_snapshot_origin = center;
		spawn_context.lua_prey_snapshot_valid = true;
	}
	std::size_t nearby_objects = 0;
	for (const auto &sample : spawn_context.lua_prey_snapshot) {
		if ((sample.position - center).getLengthSQ() > radius_squared)
			continue;
		if (++nearby_objects > 256)
			return false;
	}
	found = 0;
	for (const auto &sample : spawn_context.lua_prey_snapshot) {
		if ((sample.position - center).getLengthSQ() > radius_squared)
			continue;
		if (sample.is_lua_entity && sample.name != "__builtin:item" &&
				gates.prey_lua_entity_lookup.count(sample.name) != 0 &&
				++found >= static_cast<std::size_t>(gates.prey_lua_min_count))
			return true;
	}
	return false;
}
}
