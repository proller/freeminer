// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_definition_types.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Diet, needs, reproduction, genetics, contact, weather, and survival rules.
struct FmMobSurvivalDefinition
{
	std::vector<FmMobStatDefinition> stat_defaults;
	std::vector<std::pair<std::string, float>> food_stat_effects;
	FmMobReproductionDefinition reproduction;
	FmMobGenomeDefinition genome;
	std::vector<std::string> food_items;
	std::vector<std::string> death_drops;
	std::vector<std::string> food_nodes;
	std::vector<std::string> food_nodes_top_only;
	std::vector<std::pair<std::string, std::string>> food_node_regrowth;
	float food_radius = 4.0f;
	float food_hunger = 20.0f;
	float food_interval = 0.0f;
	float food_handle_seconds = 0.0f;
	uint8_t food_node_level_step = 0;
	float food_seek_fraction = 0.85f;
	float food_hp = 0.0f;
	float hunger_max = 0.0f;
	float hunger_initial = 0.0f;
	float hunger_drain = 0.0f;
	float water_max = 0.0f;
	float water_initial = 0.0f;
	float water_drain = 0.0f;
	float water_drink_amount = 0.0f;
	float water_damage = 0.0f;
	float water_damage_start_fraction = 0.9f;
	float water_seek_fraction = 0.35f;
	float water_seek_radius = 12.0f;
	float water_min_quality = 0.0f;
	float starvation_damage = 0.0f;
	float weight = 1.0f;
	float fall_damage_speed = 10.0f;
	float fall_damage_per_speed = 0.5f;
	bool fall_damage_enabled = true;
	bool fall_damage_weight_scaling = true;
	float fall_damage_shallow_water_factor = 0.5f;
	float fall_damage_deep_water_factor = 0.0f;
	float fall_damage_deep_water_depth = 2.0f;
	float cold_damage_rate = 0.0f;
	float cold_below = 0.0f;
	float hot_damage_rate = 0.0f;
	float hot_above = 0.0f;
	float lava_heat_floor = 1000.0f;
	float lava_contact_grace = 0.0f;
	float lava_habitat_radius = 0.0f;
	float water_cold_damage_rate = 0.0f;
	float water_cold_below = -1000.0f;
	float water_hot_damage_rate = 0.0f;
	float water_hot_above = 1000.0f;
	float water_heat_offset = 0.0f;
	float water_depth_heat_per_node = 0.0f;
	float water_depth_seek_min = 0.0f;
	float water_depth_seek_max = 0.0f;
	float out_of_water_grace = 0.0f;
	float out_of_water_damage = 0.0f;
	float breath_max = 15.0f;
	float breath_drain = 1.0f;
	float breath_recovery = 2.0f;
	float drowning_damage = 0.0f;
	float comfort_min_temperature = -1000.0f;
	float comfort_max_temperature = 1000.0f;
	float comfort_seek_delay = 5.0f;
	float comfort_dwell_seconds = 10.0f;
	float comfort_return_margin = 1.0f;
	bool swims = false;
	bool amphibious = false;
	bool swims_in_lava = false;
	bool breathes_in_air = true;
	bool breathes_in_water = false;
	bool contact_damage_immune = false;
	bool fall_damage_immune = false;
	bool temperature_seek = false;
};
