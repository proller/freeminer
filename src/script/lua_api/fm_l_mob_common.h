#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_mob_lua_stat_definition.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/c_content.h"
#include "common/c_converter.h"
#include "cpp_api/s_internal.h"
#include "contrib/itemsao.h"
#include "gamedef.h"
#include "inventory.h"
#include "itemdef.h"
#include "log.h"
#include "lua_api/l_object.h"
#include "mapblock.h"
#include "nodedef.h"
#include "player.h"
#include "server/fm_mob_sao.h"
#include "server/fm_mob_behavior_tree.h"
#include "server/fm_mob_birth_journal.h"
#include "server/fm_mob_limits.h"
#include "server/player_sao.h"
#include "server/fm_mob_level.h"
#include "server/fm_mob_population.h"
#include "server/fm_mob_path.h"
#include "servermap.h"
#include "serverenvironment.h"
#include "server/serveractiveobject.h"
#include "server.h"
#include "settings.h"
#include "staticobject.h"
#include "tool.h"

namespace
{

bool validMobTag(const std::string &tag, bool allow_empty)
{
	if (tag.size() > 64 || (tag.empty() && !allow_empty))
		return false;
	return tag.find_first_not_of(
				   "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_:-") ==
		   std::string::npos;
}

bool readLuaItemStack(lua_State *L, int entity, IItemDefManager *idef,
		const ItemStack *cached, ItemStack *stack)
{
	lua_getfield(L, entity, "itemstring");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		return false;
	}
	const std::string itemstring = lua_tostring(L, -1);
	lua_pop(L, 1);
	if (cached && cached->getItemString() == itemstring) {
		*stack = *cached;
		return !stack->empty();
	}
	stack->deSerialize(itemstring, idef);
	return !stack->empty();
}

void readMobInstanceCallbacks(lua_State *L, int instance, FmMobDefinition *definition)
{
	definition->has_lua_instance_callbacks = false;
	definition->has_can_breed_callback = false;
	definition->has_can_follow_player_callback = false;
	definition->has_on_eat_callback = false;
	definition->has_on_activate_callback = false;
	definition->has_on_deactivate_callback = false;
	definition->has_on_punch_callback = false;
	definition->has_on_rightclick_callback = false;
	definition->has_on_death_callback = false;
	definition->has_get_staticdata_callback = false;
	definition->has_hunt_player_callback = false;
	definition->has_can_hunt_lua_callback = false;
	definition->has_alarm_callback = false;
	definition->has_hunt_warning_callback = false;
	static const char *fields[] = {"on_activate", "on_deactivate", "on_punch",
			"on_rightclick", "on_death", "get_staticdata", "on_eat", "can_hunt_lua",
			"on_hunt_warning", "on_alarm", "can_hunt_player", "can_follow_player",
			"can_breed"};
	for (const char *field : fields) {
		lua_getfield(L, instance, field);
		const bool is_callback = lua_isfunction(L, -1);
		definition->has_lua_instance_callbacks |= is_callback;
		if (std::strcmp(field, "can_breed") == 0)
			definition->has_can_breed_callback = is_callback;
		else if (std::strcmp(field, "can_follow_player") == 0)
			definition->has_can_follow_player_callback = is_callback;
		else if (std::strcmp(field, "on_eat") == 0)
			definition->has_on_eat_callback = is_callback;
		else if (std::strcmp(field, "on_activate") == 0)
			definition->has_on_activate_callback = is_callback;
		else if (std::strcmp(field, "on_deactivate") == 0)
			definition->has_on_deactivate_callback = is_callback;
		else if (std::strcmp(field, "on_punch") == 0)
			definition->has_on_punch_callback = is_callback;
		else if (std::strcmp(field, "on_rightclick") == 0)
			definition->has_on_rightclick_callback = is_callback;
		else if (std::strcmp(field, "on_death") == 0)
			definition->has_on_death_callback = is_callback;
		else if (std::strcmp(field, "get_staticdata") == 0)
			definition->has_get_staticdata_callback = is_callback;
		else if (std::strcmp(field, "can_hunt_player") == 0)
			definition->has_hunt_player_callback = is_callback;
		else if (std::strcmp(field, "can_hunt_lua") == 0)
			definition->has_can_hunt_lua_callback = is_callback;
		else if (std::strcmp(field, "on_alarm") == 0)
			definition->has_alarm_callback = is_callback;
		else if (std::strcmp(field, "on_hunt_warning") == 0)
			definition->has_hunt_warning_callback = is_callback;
		lua_pop(L, 1);
	}
}

void sortMobDefinitionSelectors(FmMobDefinition *definition)
{
	for (auto *selectors : {&definition->hunt_species, &definition->ally_factions,
				 &definition->flee_species, &definition->hearing_species,
				 &definition->follow_species, &definition->follow_factions,
				 &definition->follow_groups, &definition->follow_lua_entities,
				 &definition->follow_lua_groups, &definition->hearing_factions,
				 &definition->hearing_groups, &definition->hunt_lua_entities,
				 &definition->flee_lua_entities}) {
		std::sort(selectors->begin(), selectors->end());
		selectors->erase(
				std::unique(selectors->begin(), selectors->end()), selectors->end());
	}
}

void copyMobInstanceCallbacks(
		const FmMobDefinition &definition, FmMobInstanceCallbacks *callbacks)
{
	if (!callbacks)
		return;
	callbacks->has_lua_instance_callbacks = definition.has_lua_instance_callbacks;
	callbacks->has_alarm_callback = definition.has_alarm_callback;
	callbacks->has_hunt_warning_callback = definition.has_hunt_warning_callback;
	callbacks->has_hunt_player_callback = definition.has_hunt_player_callback;
	callbacks->has_can_hunt_lua_callback = definition.has_can_hunt_lua_callback;
	callbacks->has_can_breed_callback = definition.has_can_breed_callback;
	callbacks->has_can_follow_player_callback = definition.has_can_follow_player_callback;
	callbacks->has_on_eat_callback = definition.has_on_eat_callback;
	callbacks->has_on_activate_callback = definition.has_on_activate_callback;
	callbacks->has_on_deactivate_callback = definition.has_on_deactivate_callback;
	callbacks->has_on_punch_callback = definition.has_on_punch_callback;
	callbacks->has_on_rightclick_callback = definition.has_on_rightclick_callback;
	callbacks->has_on_death_callback = definition.has_on_death_callback;
	callbacks->has_get_staticdata_callback = definition.has_get_staticdata_callback;
}

void readMobLevelFields(lua_State *L, int definition_table, FmMobDefinition *definition)
{
	getintfield(L, definition_table, "spawn_min_level", definition->spawn_min_level);
	getintfield(L, definition_table, "spawn_max_level", definition->spawn_max_level);
	getintfield(
			L, definition_table, "spawn_level_spread", definition->spawn_level_spread);
	getintfield(
			L, definition_table, "spawn_level_octaves", definition->spawn_level_octaves);
	getfloatfield(L, definition_table, "spawn_level_persistence",
			definition->spawn_level_persistence);
	lua_getfield(L, definition_table, "spawn_level_salt");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TNUMBER)
			throw LuaError("Native mob spawn_level_salt must be numeric");
		const lua_Number salt = lua_tonumber(L, -1);
		if (!std::isfinite(salt) || salt < 0.0 || salt > 9007199254740991.0 ||
				std::floor(salt) != salt)
			throw LuaError(
					"Native mob spawn_level_salt must be an exact non-negative integer");
		definition->spawn_level_salt = static_cast<std::uint64_t>(salt);
	}
	lua_pop(L, 1);
}

void readMobReproduction(lua_State *L, int definition_index, FmMobDefinition *definition,
		float hunger_max, const std::string &context)
{
	auto &out = definition->reproduction;
	lua_getfield(L, definition_index, "reproduction");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	if (!lua_istable(L, -1))
		throw LuaError(context + " field 'reproduction' must be a table");
	const int table = lua_gettop(L);
	auto number = [&](const char *field, double fallback, double minimum,
						  double maximum) {
		lua_getfield(L, table, field);
		const bool missing = lua_isnil(L, -1);
		if (!missing && lua_type(L, -1) != LUA_TNUMBER)
			throw LuaError(
					context + " reproduction field '" + field + "' must be numeric");
		const lua_Number value = missing ? fallback : lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(value) || value < minimum || value > maximum)
			throw LuaError(
					context + " reproduction field '" + field + "' is out of range");
		return static_cast<float>(value);
	};
	auto boolean = [&](const char *field, bool fallback) {
		lua_getfield(L, table, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return fallback;
		}
		if (!lua_isboolean(L, -1))
			throw LuaError(
					context + " reproduction field '" + field + "' must be boolean");
		const bool value = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return value;
	};
	out.enabled = boolean("enabled", true);
	out.asexual = boolean("asexual", false);
	out.allow_wild = boolean("allow_wild", false);
	out.radius = number("radius", 8.0, 0.0, 32.0);
	out.reach = number("reach", 1.5, 0.1, 4.0);
	out.satiety = number("satiety", 85.0, 0.0, 100.0);
	out.cost = number("cost", 20.0, 0.0, 100.0);
	out.cooldown = number("cooldown", 60.0, 0.0, 604800.0);
	out.gestation_seconds = number("gestation_seconds", 0.0, 0.0, 604800.0);
	const float level = number("child_level", 0.0, 0.0, 65535.0);
	if (std::floor(level) != level)
		throw LuaError(context + " reproduction child_level must be an integer");
	out.child_level = static_cast<unsigned int>(level);
	lua_pop(L, 1);
	if (out.enabled && hunger_max <= 0.0f)
		throw LuaError(context + " reproduction requires hunger_max");
	if (out.enabled && (out.radius <= 0.0f || out.reach > out.radius))
		throw LuaError(context + " reproduction requires reach <= positive radius");
	lua_getfield(L, definition_index, "can_breed");
	if (!lua_isnil(L, -1) && !lua_isfunction(L, -1))
		throw LuaError(context + " can_breed must be a function");
	lua_pop(L, 1);
}

void readMobGenome(lua_State *L, int definition_index, FmMobDefinition *definition,
		const std::string &context)
{
	lua_getfield(L, definition_index, "genome");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	if (!lua_istable(L, -1))
		throw LuaError(context + " field 'genome' must be a table");
	const int genome = lua_gettop(L);
	static constexpr const char *names[] = {
			"size", "speed", "metabolism", "thermal_tolerance", "caution", "herd_range"};
	for (std::size_t i = 0; i < FM_MOB_GENOME_TRAIT_COUNT; ++i) {
		lua_getfield(L, genome, names[i]);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		if (!lua_istable(L, -1))
			throw LuaError(context + " genome trait '" + names[i] + "' must be a table");
		const int trait = lua_gettop(L);
		auto integer = [&](const char *field, int fallback, int minimum, int maximum) {
			lua_getfield(L, trait, field);
			const bool missing = lua_isnil(L, -1);
			if (!missing && lua_type(L, -1) != LUA_TNUMBER)
				throw LuaError(context + " genome field '" + field + "' must be numeric");
			const double value = missing ? fallback : lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(value) || std::floor(value) != value || value < minimum ||
					value > maximum)
				throw LuaError(context + " genome field '" + field + "' is out of range");
			return static_cast<int>(value);
		};
		auto &rule = definition->genome.traits[i];
		rule.enabled = true;
		const int minimum = integer("minimum", -100, -1000, 1000);
		const int maximum = integer("maximum", 100, -1000, 1000);
		if (minimum > maximum)
			throw LuaError(
					context + " genome trait '" + names[i] + "' has invalid bounds");
		rule.minimum = static_cast<std::int16_t>(minimum);
		rule.maximum = static_cast<std::int16_t>(maximum);
		rule.founder_minimum = static_cast<std::int16_t>(
				integer("founder_minimum", std::clamp(0, minimum, maximum), -1000, 1000));
		rule.founder_maximum = static_cast<std::int16_t>(
				integer("founder_maximum", std::clamp(0, minimum, maximum), -1000, 1000));
		rule.mutation_chance =
				static_cast<std::uint16_t>(integer("mutation_chance", 0, 0, 1000));
		rule.mutation_step_minimum =
				static_cast<std::int16_t>(integer("mutation_step_minimum", 1, 1, 1000));
		rule.mutation_step_maximum =
				static_cast<std::int16_t>(integer("mutation_step_maximum", 1, 1, 1000));
		if (rule.minimum > rule.maximum || rule.founder_minimum > rule.founder_maximum ||
				rule.founder_minimum < rule.minimum ||
				rule.founder_maximum > rule.maximum ||
				rule.mutation_step_minimum > rule.mutation_step_maximum ||
				(rule.mutation_chance > 0 &&
						rule.mutation_step_maximum > rule.maximum - rule.minimum))
			throw LuaError(
					context + " genome trait '" + names[i] + "' has invalid bounds");
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
}

void validateNativeMobDefinition(
		lua_State *L, int definition, const std::string &name, bool check_references)
{
	definition = definition > 0 ? definition : lua_gettop(L);
	auto number = [L, definition, &name](const char *field, double fallback,
						  double minimum, double maximum) {
		lua_getfield(L, definition, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return fallback;
		}
		if (lua_type(L, -1) != LUA_TNUMBER)
			throw LuaError(
					"Native mob '" + name + "' field '" + field + "' must be numeric");
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(value) || value < minimum || value > maximum)
			throw LuaError(
					"Native mob '" + name + "' field '" + field + "' is out of range");
		return value;
	};
	auto integer = [&number, &name](
						   const char *field, int fallback, int minimum, int maximum) {
		const double value = number(field, fallback, minimum, maximum);
		if (std::floor(value) != value)
			throw LuaError(
					"Native mob '" + name + "' field '" + field + "' must be an integer");
		return static_cast<int>(value);
	};
	auto list = [L, definition, &name](const char *field) {
		lua_getfield(L, definition, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		if (!lua_istable(L, -1))
			throw LuaError(
					"Native mob '" + name + "' field '" + field + "' must be a list");
		const int table = lua_gettop(L);
		const size_t count = lua_objlen(L, table);
		const size_t limit = std::string(field) == "flee_lua_entities" ||
											 std::string(field) == "hunt_lua_entities"
									 ? 4096
									 : 64;
		if (count > limit)
			throw LuaError("Native mob '" + name + "' field '" + field + "' exceeds " +
						   std::to_string(limit) + " entries");
		for (size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, table, i);
			if (lua_type(L, -1) != LUA_TSTRING)
				throw LuaError("Native mob '" + name + "' field '" + field +
							   "' entries must be strings");
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	};
	const double hunger_max = number("hunger_max", 0.0, 0.0, 100.0);
	const double hunger_initial = number("hunger_initial", 0.0, 0.0, 100.0);
	const double hunger_drain = number("hunger_drain", 0.0, 0.0, 100.0);
	const double water_max = number("water_max", 0.0, 0.0, 100.0);
	const double water_initial = number("water_initial", 0.0, 0.0, 100.0);
	const double starvation_damage = number("starvation_damage", 0.0, 0.0, 100.0);
	const int level_min = integer("spawn_min_level", 0, 0, 65535);
	const int level_max = integer("spawn_max_level", 0, 0, 65535);
	const int light_min = integer("spawn_min_light", 0, 0, 15);
	const int light_max = integer("spawn_max_light", 15, 0, 15);
	const double player_min = number("spawn_min_player_distance", 4.0, 0.0, 256.0);
	const double player_max = number("spawn_max_player_distance", 8.0, 0.0, 256.0);
	const double temperature_min =
			number("spawn_min_temperature", -32768.0, -32768.0, 32767.0);
	const double temperature_max =
			number("spawn_max_temperature", 32767.0, -32768.0, 32767.0);
	const double humidity_min = number("spawn_min_humidity", 0.0, 0.0, 100.0);
	const double humidity_max = number("spawn_max_humidity", 100.0, 0.0, 100.0);
	const double hunt_time_min = number("hunt_time_min", -1.0, -1.0, 1.0);
	const double hunt_time_max = number("hunt_time_max", -1.0, -1.0, 1.0);
	if (hunger_initial > hunger_max || water_initial > water_max ||
			level_min > level_max || light_min > light_max || player_min > player_max ||
			temperature_min > temperature_max || humidity_min > humidity_max ||
			((hunt_time_min < 0.0) != (hunt_time_max < 0.0)))
		throw LuaError("Native mob '" + name + "' has inverted or inconsistent ranges");
	if (hunger_max == 0.0 &&
			(hunger_initial != 0.0 || hunger_drain != 0.0 || starvation_damage != 0.0))
		throw LuaError(
				"Native mob '" + name + "' has hunger settings while hunger is disabled");
	const double idle_start = number("animation_idle_start", 0.0, 0.0, 10000.0);
	const double idle_end = number("animation_idle_end", 0.0, 0.0, 10000.0);
	const double idle_fps = number("animation_idle_fps", 0.0, 0.0, 120.0);
	const double walk_start = number("animation_walk_start", 0.0, 0.0, 10000.0);
	const double walk_end = number("animation_walk_end", 0.0, 0.0, 10000.0);
	const double walk_fps = number("animation_walk_fps", 0.0, 0.0, 120.0);
	const double run_start = number("animation_run_start", 0.0, 0.0, 10000.0);
	const double run_end = number("animation_run_end", 0.0, 0.0, 10000.0);
	const double run_fps = number("animation_run_fps", 0.0, 0.0, 120.0);
	const double flight_start = number("animation_flight_start", 0.0, 0.0, 10000.0);
	const double flight_end = number("animation_flight_end", 0.0, 0.0, 10000.0);
	const double flight_fps = number("animation_flight_fps", 0.0, 0.0, 120.0);
	const double attack_start = number("animation_attack_start", 0.0, 0.0, 10000.0);
	const double attack_end = number("animation_attack_end", 0.0, 0.0, 10000.0);
	const double attack_fps = number("animation_attack_fps", 0.0, 0.0, 120.0);
	const double attack_duration = number("animation_attack_duration", 0.0, 0.0, 10.0);
	const double sleep_start = number("animation_sleep_start", 0.0, 0.0, 10000.0);
	const double sleep_end = number("animation_sleep_end", 0.0, 0.0, 10000.0);
	const double sleep_fps = number("animation_sleep_fps", 0.0, 0.0, 120.0);
	const double roost_animation_start =
			number("roost_animation_start", 0.0, 0.0, 10000.0);
	const double roost_animation_end = number("roost_animation_end", 0.0, 0.0, 10000.0);
	const double roost_animation_fps = number("roost_animation_fps", 0.0, 0.0, 120.0);
	const double growth_seconds = number("growth_seconds", 0.0, 0.0, 604800.0);
	const double growth_initial_scale = number("growth_initial_scale", 1.0, 0.1, 1.0);
	if (idle_start > idle_end || walk_start > walk_end || run_start > run_end ||
			flight_start > flight_end || attack_start > attack_end ||
			((attack_fps > 0.0) != (attack_duration > 0.0)) || sleep_start > sleep_end ||
			(sleep_fps > 0.0 && (idle_fps <= 0.0 || walk_fps <= 0.0)) ||
			roost_animation_start > roost_animation_end ||
			(attack_fps > 0.0 && (idle_fps <= 0.0 || walk_fps <= 0.0)) ||
			(roost_animation_fps > 0.0 && (idle_fps <= 0.0 || walk_fps <= 0.0)) ||
			((idle_fps > 0.0) != (walk_fps > 0.0)) ||
			(run_fps > 0.0 && (idle_fps <= 0.0 || walk_fps <= 0.0)) ||
			(flight_fps > 0.0 && (idle_fps <= 0.0 || walk_fps <= 0.0)))
		throw LuaError("Native mob '" + name + "' has invalid animation settings");
	if (growth_seconds == 0.0 && growth_initial_scale != 1.0)
		throw LuaError(
				"Native mob '" + name + "' needs growth_seconds for juvenile scale");

	static const struct
	{
		const char *name;
		double fallback, minimum, maximum;
	} float_fields[] = {
			{"walk_speed", 0.0, 0.0, 16.0},
			{"run_speed", 0.0, 0.0, 24.0},
			{"avoid_radius", 0.0, 0.0, 32.0},
			{"avoid_cost", 1.0, 0.0, 8.0},
			{"avoid_flee_radius", 0.0, 0.0, 32.0},
			{"hazard_avoid_radius", 0.0, 0.0, 12.0},
			{"hazard_avoid_cost", 2.0, 0.0, 8.0},
			{"jump_height", 0.0, 0.0, 4.0},
			{"drop_height", 0.0, -1.0, 64.0},
			{"flight_distance", 0.0, 0.0, 32.0},
			{"flight_duration", 0.0, 0.0, 10.0},
			{"flight_cooldown", 8.0, 0.0, 300.0},
			{"decision_interval", 0.25, 0.25, 30.0},
			{"sensing_radius", 8.0, 0.0, 32.0},
			{"home_radius", 0.0, 0.0, 128.0},
			{"activity_time_start", 18000.0, 0.0, 23999.0},
			{"activity_time_end", 6000.0, 0.0, 23999.0},
			{"activity_time_variation", 0.0, 0.0, 3000.0},
			{"home_rest_hot_above", 0.0, 0.0, 200.0},
			{"roost_time_start", 18000.0, 0.0, 23999.0},
			{"roost_time_end", 6000.0, 0.0, 23999.0},
			{"roost_time_variation", 0.0, 0.0, 3000.0},
			{"roost_animation_start", 0.0, 0.0, 10000.0},
			{"roost_animation_end", 0.0, 0.0, 10000.0},
			{"roost_animation_fps", 0.0, 0.0, 120.0},
			{"parent_follow_distance", 0.0, 0.0, 32.0},
			{"follow_radius", 0.0, 0.0, 32.0},
			{"follow_distance", 2.0, 0.5, 32.0},
			{"follow_switch_margin", 1.5, 0.0, 16.0},
			{"follow_target_dwell_seconds", 3.0, 0.0, 30.0},
			{"den_search_radius", 0.0, 0.0, 32.0},
			{"den_search_interval", 15.0, 0.25, 3600.0},
			{"den_roof_distance", 4.0, 1.0, 16.0},
			{"den_cache_radius", 3.0, 1.0, 16.0},
			{"den_collect_fraction", 0.95, 0.0, 1.0},
			{"herd_strength", 0.0, 0.0, 1.0},
			{"juvenile_herd_strength", -1.0, -1.0, 1.0},
			{"herd_radius", 12.0, 1.0, 32.0},
			{"herd_vertical_radius", 4.0, 0.5, 32.0},
			{"herd_spacing", 2.0, 0.5, 32.0},
			{"food_radius", 4.0, 0.0, 16.0},
			{"food_hunger", 20.0, 0.0, 100.0},
			{"food_interval", 0.0, 0.0, 3600.0},
			{"food_handle_seconds", 0.0, 0.0, 60.0},
			{"food_seek_fraction", 0.85, 0.0, 1.0},
			{"food_hp", 0.0, 0.0, 100.0},
			{"hunger_drain", 0.0, 0.0, 100.0},
			{"starvation_damage", 0.0, 0.0, 100.0},
			{"flee_radius", 0.0, 0.0, 32.0},
			{"flee_exit_radius", 0.0, 0.0, 32.0},
			{"flee_memory", 0.0, 0.0, 60.0},
			{"hearing_radius", 0.0, 0.0, 64.0},
			{"footstep_hearing_radius", 0.0, 0.0, 64.0},
			{"footstep_threshold", 0.5, 0.0, 4.0},
			{"alarm_radius", 0.0, 0.0, 64.0},
			{"alarm_strength", 1.0, 0.0, 4.0},
			{"alarm_threshold", 0.5, 0.0, 4.0},
			{"alarm_interval", 3.0, 0.25, 60.0},
			{"alarm_impact_speed", 6.0, 0.0, 256.0},
			{"hunt_radius", 0.0, 0.0, 32.0},
			{"assist_radius", 12.0, 0.0, 32.0},
			{"defend_radius", 12.0, 0.0, 32.0},
			{"hunt_reach", 1.2, 0.1, 4.0},
			{"hunt_cover_distance", 0.0, 0.0, 16.0},
			{"hunt_damage", 0.0, 0.0, 100.0},
			{"hunt_interval", 2.0, 0.25, 60.0},
			{"hunt_duration", 20.0, 1.0, 300.0},
			{"hunt_warning_seconds", 0.0, 0.0, 10.0},
			{"hunt_withdraw_seconds", 0.0, 0.0, 30.0},
			{"hunt_recovery_below_hp", 0.0, 0.0, 1.0},
			{"hunt_recovery_seconds", 0.0, 0.0, 300.0},
			{"hunt_recovery_heal", 0.0, 0.0, 100.0},
			{"hunt_leash", 24.0, 1.0, 128.0},
			{"hunt_territory_radius", 0.0, 0.0, 128.0},
			{"hunt_time_min", -1.0, -1.0, 1.0},
			{"hunt_time_max", -1.0, -1.0, 1.0},
			{"retaliation_seconds", 0.0, 0.0, 30.0},
			{"attacker_memory_seconds", 60.0, 0.0, 3600.0},
			{"attacker_memory_radius", 12.0, 0.0, 64.0},
			{"hazard_memory_seconds", 60.0, 0.0, 3600.0},
			{"hazard_memory_radius", 3.0, 0.0, 32.0},
			{"weight", 1.0, 0.01, 10000.0},
			{"fall_damage_speed", 10.0, 0.0, 256.0},
			{"fall_damage_per_speed", 0.5, 0.0, 100.0},
			{"fall_damage_shallow_water_factor", 0.5, 0.0, 1.0},
			{"fall_damage_deep_water_factor", 0.0, 0.0, 1.0},
			{"fall_damage_deep_water_depth", 2.0, 1.0, 16.0},
			{"cold_damage_rate", 0.0, 0.0, 100.0},
			{"cold_below", 0.0, -1000.0, 1000.0},
			{"hot_damage_rate", 0.0, 0.0, 100.0},
			{"hot_above", 0.0, -1000.0, 1000.0},
			{"lava_heat_floor", 1000.0, -1000.0, 1000.0},
			{"lava_contact_grace", 0.0, 0.0, 60.0},
			{"lava_habitat_radius", 0.0, 0.0, 8.0},
			{"water_cold_damage_rate", 0.0, 0.0, 100.0},
			{"water_cold_below", -1000.0, -1000.0, 1000.0},
			{"water_hot_damage_rate", 0.0, 0.0, 100.0},
			{"water_hot_above", 1000.0, -1000.0, 1000.0},
			{"water_heat_offset", 0.0, -1000.0, 1000.0},
			{"water_depth_heat_per_node", 0.0, -20.0, 20.0},
			{"water_depth_seek_min", 0.0, 0.0, 48.0},
			{"water_depth_seek_max", 0.0, 0.0, 48.0},
			{"out_of_water_grace", 0.0, 0.0, 300.0},
			{"out_of_water_damage", 0.0, 0.0, 100.0},
			{"breath_max", 15.0, 0.0, 300.0},
			{"breath_drain", 1.0, 0.0, 100.0},
			{"breath_recovery", 2.0, 0.0, 100.0},
			{"drowning_damage", 0.0, 0.0, 100.0},
			{"comfort_min_temperature", -1000.0, -1000.0, 1000.0},
			{"comfort_max_temperature", 1000.0, -1000.0, 1000.0},
			{"comfort_seek_delay", 5.0, 0.0, 300.0},
			{"comfort_dwell_seconds", 10.0, 0.0, 300.0},
			{"comfort_return_margin", 1.0, 0.0, 100.0},
			{"spawn_weight", 0.0, 0.0, 1000000.0},
			{"level_hp_multiplier", 0.0, 0.0, 0.25},
			{"level_speed_multiplier", 0.0, 0.0, 0.25},
			{"knockback_scale", 1.0, 0.0, 10.0},
			{"spawn_level_persistence", 0.5, 0.0, 1.0},
	};
	for (const auto &field : float_fields)
		number(field.name, field.fallback, field.minimum, field.maximum);
	const double drop_height = number("drop_height", 0.0, -1.0, 64.0);
	if (drop_height < 0.0 && drop_height != -1.0)
		throw LuaError("Native mob '" + name + "' has invalid drop height");
	if (number("herd_spacing", 2.0, 0.5, 32.0) > number("herd_radius", 12.0, 1.0, 32.0))
		throw LuaError("Native mob '" + name + "' herd spacing exceeds radius");
	const double herd_strength = number("herd_strength", 0.0, 0.0, 1.0);
	const double juvenile_herd_strength =
			number("juvenile_herd_strength", -1.0, -1.0, 1.0);
	if (juvenile_herd_strength >= 0.0 && (growth_seconds <= 0.0 || herd_strength <= 0.0 ||
												 juvenile_herd_strength < herd_strength))
		throw LuaError(
				"Native mob '" + name +
				"' juvenile herd strength requires growth and cannot be below adult strength");
	integer("spawn_level_spread", 512, 1, 10000000);
	integer("food_node_level_step", 0, 0, 255);
	integer("spawn_level_octaves", 1, 1, 8);
	integer("spawn_max_level", 0, 0, 65535);
	integer("spawn_max_population", 0, 0, 100000);
	integer("spawn_max_per_block", 0, 0, 64);
	const int max_per_region = integer("spawn_max_per_region", 0, 0, 100000);
	const double region_radius = number("spawn_region_radius", 0.0, 0.0, 256.0);
	const int managed_category_limit =
			integer("managed_max_category_population", 0, 0, 100000);
	std::string managed_category;
	lua_getfield(L, definition, "managed_category");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError("Native mob '" + name + "' managed_category must be a string");
		managed_category = lua_tostring(L, -1);
	}
	lua_pop(L, 1);
	if ((!managed_category.empty()) != (managed_category_limit > 0) ||
			managed_category.size() > 32 ||
			(!managed_category.empty() &&
					managed_category.find_first_not_of(
							"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
							std::string::npos))
		throw LuaError("Native mob '" + name + "' has invalid managed population limits");
	if ((max_per_region == 0) != (region_radius == 0.0))
		throw LuaError(
				"Native mob '" + name +
				"' has inconsistent regional spawn limits: spawn_max_per_region=" +
				std::to_string(max_per_region) + " and " + std::to_string(region_radius) +
				" for spawn_region_radius; set both to zero or both to positive values");
	number("spawn_min_player_distance", 4.0, 0.0, 256.0);
	number("spawn_max_player_distance", 8.0, 0.0, 256.0);
	integer("spawn_min_light", 0, 0, 15);
	integer("spawn_max_light", 15, 0, 15);
	list("food_items");
	list("food_nodes");
	list("food_nodes_top_only");
	{
		FmMobDefinition stat_config;
		fm_mob_lua::readMobStatTables(L, definition, &stat_config,
				"Native mob '" + name + "'",
				number("food_seek_fraction", 0.85, 0.0, 1.0));
		readMobReproduction(
				L, definition, &stat_config, hunger_max, "Native mob '" + name + "'");
		readMobGenome(L, definition, &stat_config, "Native mob '" + name + "'");
	}
	list("avoid_nodes");
	list("avoid_soft_nodes");
	list("roost_nodes");
	list("spawn_nodes");
	list("hunt_species");
	list("flee_species");
	list("hearing_species");
	list("hearing_factions");
	list("hearing_groups");
	list("avoid_species");
	list("follow_species");
	list("herd_factions");
	list("herd_groups");
	list("avoid_lua_entities");
	list("groups");
	lua_getfield(L, definition, "faction");
	if (!lua_isnil(L, -1) &&
			(lua_type(L, -1) != LUA_TSTRING || !validMobTag(lua_tostring(L, -1), true)))
		throw LuaError("Native mob '" + name + "' has an invalid faction tag");
	lua_pop(L, 1);
	lua_getfield(L, definition, "groups");
	if (lua_istable(L, -1) && lua_objlen(L, -1) > 16)
		throw LuaError("Native mob '" + name + "' exceeds 16 object groups");
	for (size_t i = 1, count = lua_istable(L, -1) ? lua_objlen(L, -1) : 0; i <= count;
			++i) {
		lua_rawgeti(L, -1, i);
		if (lua_type(L, -1) != LUA_TSTRING || !validMobTag(lua_tostring(L, -1), false))
			throw LuaError("Native mob '" + name + "' has an invalid object group tag");
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	auto validate_tag_list = [L, definition, &name](const char *field) {
		lua_getfield(L, definition, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		const int count = lua_objlen(L, -1);
		if (count > 16)
			throw LuaError(
					"Native mob '" + name + "' exceeds 16 tags in '" + field + "'");
		for (int i = 1; i <= count; ++i) {
			lua_rawgeti(L, -1, i);
			if (lua_type(L, -1) != LUA_TSTRING ||
					!validMobTag(lua_tostring(L, -1), false))
				throw LuaError("Native mob '" + name + "' has an invalid tag in '" +
							   field + "'");
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	};
	for (const char *field : {"hunt_factions", "ally_factions", "flee_factions",
				 "hunt_groups", "flee_groups", "hunt_lua_groups", "flee_lua_groups",
				 "avoid_factions", "avoid_groups", "avoid_lua_groups", "hearing_factions",
				 "hearing_groups", "follow_factions", "follow_groups",
				 "follow_lua_groups", "herd_factions", "herd_groups"})
		validate_tag_list(field);
	list("hunt_lua_entities");
	list("flee_lua_entities");
	list("hunt_factions");
	list("ally_factions");
	list("flee_factions");
	list("follow_factions");
	list("follow_groups");
	list("follow_lua_entities");
	list("follow_lua_groups");
	list("hunt_groups");
	list("flee_groups");
	list("hunt_lua_groups");
	list("flee_lua_groups");
	list("avoid_factions");
	list("avoid_groups");
	list("avoid_lua_groups");
	lua_getfield(L, definition, "food_node_regrowth");
	if (!lua_isnil(L, -1) && !lua_istable(L, -1))
		throw LuaError(
				"Native mob '" + name + "' field 'food_node_regrowth' must be a table");
	if (lua_istable(L, -1)) {
		const int regrowth = lua_gettop(L);
		size_t count = 0;
		lua_pushnil(L);
		while (lua_next(L, regrowth)) {
			if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TSTRING ||
					++count > 64)
				throw LuaError("Native mob '" + name +
							   "' has an invalid food_node_regrowth entry");
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, definition, "hunt_players");
	if (lua_toboolean(L, -1)) {
		lua_getfield(L, definition, "can_hunt_player");
		const bool has_callback = lua_isfunction(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, definition, "hunt_player_habitat");
		const bool has_policy = lua_type(L, -1) == LUA_TSTRING;
		lua_pop(L, 1);
		lua_getfield(L, definition, "hunt_player_rule");
		const bool has_rule = lua_istable(L, -1);
		lua_pop(L, 1);
		if (!has_callback && !has_policy && !has_rule)
			throw LuaError("Native mob '" + name + "' requires can_hunt_player");
	}
	lua_pop(L, 1);
	auto validateSelectors = [L, definition, &name](
									 const char *field, bool items, bool allow_groups) {
		lua_getfield(L, definition, field);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		const int table = lua_gettop(L);
		for (size_t i = 1, count = lua_objlen(L, table); i <= count; ++i) {
			lua_rawgeti(L, table, i);
			const std::string selector = lua_tostring(L, -1);
			lua_pop(L, 1);
			if (allow_groups && selector.rfind("group:", 0) == 0) {
				if (selector.size() == 6)
					throw LuaError("Native mob '" + name +
								   "' has an empty group selector in '" + field + "'");
				continue;
			}
			content_t content;
			const bool known =
					items ? ModApiBase::getGameDef(L)->idef()->isKnown(selector)
						  : ModApiBase::getGameDef(L)->ndef()->getId(selector, content);
			if (!known)
				throw LuaError("Native mob '" + name + "' field '" + field +
							   "' references unknown name '" + selector + "'");
		}
		lua_pop(L, 1);
	};
	if (check_references) {
		validateSelectors("food_items", true, true);
		validateSelectors("death_drops", true, false);
		validateSelectors("food_nodes", false, true);
		validateSelectors("food_nodes_top_only", false, true);
		validateSelectors("avoid_nodes", false, true);
		validateSelectors("avoid_soft_nodes", false, true);
		validateSelectors("roost_nodes", false, false);
		validateSelectors("spawn_nodes", false, true);
		for (const char *field : {"hunt_species", "flee_species", "avoid_species",
					 "follow_species", "hearing_species"}) {
			lua_getfield(L, definition, field);
			if (lua_istable(L, -1)) {
				const int species = lua_gettop(L);
				lua_getglobal(L, "core");
				lua_getfield(L, -1, "registered_native_mobs");
				const int registry = lua_gettop(L);
				for (size_t i = 1, count = lua_objlen(L, species); i <= count; ++i) {
					lua_rawgeti(L, species, i);
					const std::string prey = lua_tostring(L, -1);
					lua_gettable(L, registry);
					if (!lua_istable(L, -1))
						throw LuaError("Native mob '" + name + "' " + field +
									   " references unknown native species '" + prey +
									   "'");
					lua_pop(L, 1);
				}
				lua_pop(L, 2); // registry, core
			}
			lua_pop(L, 1); // hunt_species
		}
		for (const char *field : {"hunt_lua_entities", "flee_lua_entities",
					 "avoid_lua_entities", "follow_lua_entities"}) {
			lua_getfield(L, definition, field);
			if (lua_istable(L, -1)) {
				const int entities = lua_gettop(L);
				lua_getglobal(L, "core");
				lua_getfield(L, -1, "registered_entities");
				const int registry = lua_gettop(L);
				for (size_t i = 1, count = lua_objlen(L, entities); i <= count; ++i) {
					lua_rawgeti(L, entities, i);
					const std::string entity = lua_tostring(L, -1);
					lua_gettable(L, registry);
					if (entity == "__builtin:item" || !lua_istable(L, -1))
						throw LuaError("Native mob '" + name + "' " + field +
									   " references invalid entity '" + entity + "'");
					lua_pop(L, 1);
				}
				lua_pop(L, 2);
			}
			lua_pop(L, 1);
		}
		lua_getfield(L, definition, "food_node_regrowth");
		if (lua_istable(L, -1)) {
			const int regrowth = lua_gettop(L);
			lua_pushnil(L);
			while (lua_next(L, regrowth)) {
				const std::string source = lua_tostring(L, -2);
				const std::string target = lua_tostring(L, -1);
				content_t content;
				if (!ModApiBase::getGameDef(L)->ndef()->getId(source, content) ||
						!ModApiBase::getGameDef(L)->ndef()->getId(target, content))
					throw LuaError("Native mob '" + name +
								   "' food_node_regrowth references an unknown node");
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}

	lua_getfield(L, definition, "behavior");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError("Native mob '" + name + "' field 'behavior' must be a string");
		const std::string behavior = lua_tostring(L, -1);
		if (behavior != "wander" && behavior != "rat" && behavior != "cow" &&
				behavior != "bird" && behavior != "npc")
			throw LuaError(
					"Native mob '" + name + "' has unknown behavior '" + behavior + "'");
	}
	lua_pop(L, 1);
	lua_getfield(L, definition, "brain_schema");
	std::string brain_schema = "fmb1";
	const bool has_explicit_brain_schema = !lua_isnil(L, -1);
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError(
					"Native mob '" + name + "' field 'brain_schema' must be a string");
		brain_schema = lua_tostring(L, -1);
	}
	lua_pop(L, 1);
	lua_getfield(L, definition, "brain_mode");
	std::string brain_mode = "rules";
	const bool has_explicit_brain_mode = !lua_isnil(L, -1);
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError(
					"Native mob '" + name + "' field 'brain_mode' must be a string");
		brain_mode = lua_tostring(L, -1);
	}
	lua_pop(L, 1);
	lua_getfield(L, definition, "brain_model");
	const bool has_explicit_brain_model = !lua_isnil(L, -1);
	if (!lua_isnil(L, -1) && (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) > 1024))
		throw LuaError(
				"Native mob '" + name + "' field 'brain_model' must be a path string");
	std::string brain_model = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	lua_getfield(L, definition, "brain_inherit");
	if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
		throw LuaError("Native mob '" + name + "' field 'brain_inherit' must be boolean");
	const bool brain_inherit = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, definition, "brain_mutation_chance");
	const double brain_mutation_value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	if ((!lua_isnil(L, -1) && !lua_isnumber(L, -1)) ||
			!std::isfinite(brain_mutation_value) || brain_mutation_value < 0.0 ||
			brain_mutation_value > 1000.0 ||
			brain_mutation_value != std::floor(brain_mutation_value))
		throw LuaError(
				"Native mob '" + name +
				"' field 'brain_mutation_chance' must be an integer from 0 through 1000");
	const int brain_mutation_chance = static_cast<int>(brain_mutation_value);
	lua_pop(L, 1);
	lua_getfield(L, definition, "behavior");
	const std::string brain_behavior =
			lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "wander";
	lua_pop(L, 1);
	if (!has_explicit_brain_mode && !has_explicit_brain_model && g_settings) {
		const auto numeric_field = [L, definition](const char *field) {
			lua_getfield(L, definition, field);
			const float value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0f;
			lua_pop(L, 1);
			return value;
		};
		const auto list_configured = [L, definition](const char *field) {
			lua_getfield(L, definition, field);
			const bool configured = lua_istable(L, -1) && lua_objlen(L, -1) > 0;
			lua_pop(L, 1);
			return configured;
		};
		lua_getfield(L, definition, "swims");
		const bool swims = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, definition, "amphibious");
		const bool amphibious = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, definition, "follow_players");
		const bool follows = numeric_field("follow_radius") > 0.0f &&
							 (lua_toboolean(L, -1) || list_configured("follow_species") ||
									 list_configured("follow_factions") ||
									 list_configured("follow_groups") ||
									 list_configured("follow_lua_entities") ||
									 list_configured("follow_lua_groups"));
		lua_pop(L, 1);
		const auto tree = fm_mob_behavior_tree::wildlife_tree(brain_behavior, swims,
				numeric_field("home_radius") > 0.0f,
				numeric_field("hunt_damage") > 0.0f &&
						numeric_field("hunt_radius") > 0.0f,
				amphibious, follows);
		const std::string profile(fm_mob_behavior_tree::wildlife_profile_name(tree.kind));
		std::string configured_mode = "rules";
		std::string configured_model;
		std::string configured_schema = "fmb1";
		g_settings->getNoEx("fm_mob_" + profile + "_brain_mode", configured_mode);
		g_settings->getNoEx("fm_mob_" + profile + "_brain_model", configured_model);
		g_settings->getNoEx("fm_mob_" + profile + "_brain_schema", configured_schema);
		if (has_explicit_brain_schema)
			configured_schema = brain_schema;
		const bool valid_model = !configured_model.empty() &&
								 configured_model.size() <= 128 &&
								 configured_model.find('\0') == std::string::npos &&
								 configured_model.find('/') == std::string::npos &&
								 configured_model.find('\\') == std::string::npos &&
								 configured_model != "." && configured_model != "..";
		if ((configured_schema == "fmb1" || configured_schema == "fmb2" ||
					configured_schema == "fmb3") &&
				(configured_mode == "rules" || configured_mode == "shadow" ||
						configured_mode == "active") &&
				(configured_mode == "rules" || valid_model)) {
			brain_schema = configured_schema;
			brain_mode = configured_mode;
			brain_model = configured_mode == "rules" ? "" : configured_model;
		} else {
			brain_schema = "fmb1";
			warningstream << "[freeminer_mobs] invalid brain configuration for profile "
						  << profile << "; using rules" << std::endl;
		}
	}
	if ((brain_schema != "fmb1" && brain_schema != "fmb2" && brain_schema != "fmb3") ||
			(brain_mode != "rules" && brain_mode != "shadow" && brain_mode != "active") ||
			(brain_schema == "fmb3" && brain_inherit) ||
			(brain_inherit && (brain_behavior != "rat" || brain_model.empty())) ||
			brain_mutation_chance < 0 || brain_mutation_chance > 1000 ||
			(brain_mutation_chance > 0 && !brain_inherit))
		throw LuaError("Native mob '" + name + "' has an unsupported brain mode");
	static const char *bool_fields[] = {"wander", "flee_players", "flee_all_native_mobs",
			"flee_to_cover", "flee_to_den", "flee_ignore_visibility",
			"attacker_memory_flee", "hunt_players", "hunt_shore_pursuit",
			"hunt_requires_line_of_sight", "follow_players", "hunt_when_satiated",
			"return_home_outside_hunt_time", "return_home_at_hunt_end", "swims",
			"amphibious", "swims_in_lava", "spawn_requires_dark", "knockback_enabled",
			"fall_damage_immune", "fall_damage_enabled", "fall_damage_weight_scaling",
			"temperature_seek", "roost_at_home", "roost_hanging", "assist_allies",
			"defend_allies", "breathes_in_air", "breathes_in_water",
			"contact_damage_immune", "alarm_on_impact", "brain_inherit"};
	for (const char *field : bool_fields) {
		lua_getfield(L, definition, field);
		if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
			throw LuaError(
					"Native mob '" + name + "' field '" + field + "' must be boolean");
		lua_pop(L, 1);
	}
	FmMobDefinition level_definition;

	readMobLevelFields(L, definition, &level_definition);
	if (level_definition.spawn_level_spread < 1 ||
			level_definition.spawn_level_spread > 10000000 ||
			level_definition.spawn_level_octaves < 1 ||
			level_definition.spawn_level_octaves > 8)
		throw LuaError("Native mob '" + name + "' has invalid level field settings");
}

void ensureNativeMobRegistrationOpen(lua_State *L, const char *function)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_registration_closed");
	const bool closed = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (closed)
		throw LuaError(std::string(function) +
					   ": native mob registration is closed after mods_loaded");
}

void normalizeFreeminerMobProperties(lua_State *L, int properties)
{
	if (properties < 0)
		properties = lua_gettop(L) + properties + 1;

	lua_getfield(L, properties, "visual");
	const bool default_visual =
			lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1));
	const bool is_mesh = lua_type(L, -1) == LUA_TSTRING &&
						 std::strcmp(lua_tostring(L, -1), "mesh") == 0;
	lua_pop(L, 1);
	if (default_visual) {
		lua_pushliteral(L, "sprite");
		lua_setfield(L, properties, "visual");
	}

	lua_pushboolean(L, true);
	lua_setfield(L, properties, "static_save");
	lua_pushnumber(L, 180);
	lua_setfield(L, properties, "automatic_face_movement_max_rotation_per_sec");

	if (is_mesh) {
		lua_getfield(L, properties, "mesh");
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError("Native Freeminer mesh mob requires a mesh name");
		const std::string mesh = lua_tostring(L, -1);
		lua_pop(L, 1);

		static const std::unordered_map<std::string, lua_Number> mesh_yaw_offsets = {
				{"fm_mob_npc.b3d", 90},
				{"fm_mob_rat.b3d", 270},
				{"fm_mob_cow.b3d", 270},
				{"fm_mob_bird.b3d", 270},
				{"fm_mob_bat.b3d", 270},
				{"fm_mob_gull.b3d", 270},
				{"fm_mob_rabbit.b3d", 270},
				{"fm_mob_sheep.b3d", 270},
				{"fm_mob_fish.b3d", 270},
				{"fm_mob_clownfish.b3d", 270},
				{"fm_mob_shark.b3d", 270},
				{"fm_mob_spider.b3d", 270},
				{"fm_mob_bramble_prowler.b3d", 270},
				{"fm_mob_cat.b3d", 270},
				{"fm_mob_fox.b3d", 270},
				{"fm_mob_bee.b3d", 270},
				{"fm_mob_stone_guardian.b3d", 270},
				{"fm_mob_cliff_raptor.b3d", 270},
				{"fm_mob_magma_elemental.b3d", 270},
				{"fm_mob_cave_salamander.b3d", 270},
				{"fm_mob_rock_hyrax.b3d", 270},
				{"fm_mob_wolf.b3d", 270},
				{"fm_mob_horse.x", 270},
				{"fm_mob_butterfly.x", 270},
				{"fm_mob_jellyfish.b3d", 270},
				{"fm_mob_turtle.x", 270},
		};
		auto offset = mesh_yaw_offsets.find(mesh);
		if (offset == mesh_yaw_offsets.end())
			throw LuaError("missing native mob mesh yaw: " + mesh);
		lua_pushnumber(L, offset->second);
		lua_setfield(L, properties, "automatic_face_movement_dir");
	} else {
		lua_getfield(L, properties, "automatic_face_movement_dir");
		const bool needs_default = lua_isnil(L, -1);
		lua_pop(L, 1);
		if (needs_default) {
			lua_pushboolean(L, true);
			lua_setfield(L, properties, "automatic_face_movement_dir");
		}
	}
}

}
