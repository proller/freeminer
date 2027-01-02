// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_definition_types.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Progression, presentation, spawning, levels, and population limits.
struct FmMobSpawnDefinition
{
	std::vector<std::string> spawn_nodes;
	float spawn_weight = 0.0f;
	float level_hp_multiplier = 0.0f;
	float level_speed_multiplier = 0.0f;
	float knockback_scale = 1.0f;
	float growth_seconds = 0.0f;
	float growth_initial_scale = 1.0f;
	float animation_idle_start = 0.0f;
	float animation_idle_end = 0.0f;
	float animation_idle_fps = 0.0f;
	float animation_walk_start = 0.0f;
	float animation_walk_end = 0.0f;
	float animation_walk_fps = 0.0f;
	float animation_run_start = 0.0f;
	float animation_run_end = 0.0f;
	float animation_run_fps = 0.0f;
	float animation_flight_start = 0.0f;
	float animation_flight_end = 0.0f;
	float animation_flight_fps = 0.0f;
	float animation_attack_start = 0.0f;
	float animation_attack_end = 0.0f;
	float animation_attack_fps = 0.0f;
	float animation_attack_duration = 0.0f;
	float animation_sleep_start = 0.0f;
	float animation_sleep_end = 0.0f;
	float animation_sleep_fps = 0.0f;
	float spawn_level_persistence = 0.5f;
	float spawn_min_player_distance = 4.0f;
	float spawn_max_player_distance = 8.0f;
	float spawn_min_temperature = -32768.0f;
	float spawn_max_temperature = 32767.0f;
	float spawn_min_humidity = 0.0f;
	float spawn_max_humidity = 100.0f;
	int spawn_min_light = 0;
	int spawn_max_light = 15;
	int spawn_min_level = 0;
	int spawn_max_level = 0;
	int spawn_level_spread = 512;
	int spawn_level_octaves = 1;
	std::uint64_t spawn_level_salt = 0;
	unsigned int spawn_max_population = 0;
	unsigned int spawn_max_per_block = 0;
	unsigned int spawn_max_per_region = 0;
	std::string spawn_category;
	unsigned int spawn_max_category_population = 0;
	float spawn_region_radius = 0.0f;
	std::string managed_category;
	unsigned int managed_max_category_population = 0;
	bool spawn_requires_dark = false;
	bool knockback_enabled = false;
};
