// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_definition_types.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Locomotion, schedules, home/roost/den navigation, herding, and following.
struct FmMobMovementDefinition
{
	float avoid_radius = 0.0f;
	float avoid_cost = 1.0f;
	float avoid_flee_radius = 0.0f;
	float hazard_avoid_radius = 0.0f;
	float hazard_avoid_cost = 2.0f;
	float walk_speed = 0.0f;
	float run_speed = 0.0f;
	float jump_height = 0.0f;
	float drop_height = 0.0f;
	float flight_distance = 0.0f;
	float flight_duration = 0.0f;
	float flight_cooldown = 8.0f;
	float decision_interval = 0.25f;
	float sensing_radius = 8.0f;
	float home_radius = 0.0f;
	bool activity_time_enabled = false;
	float activity_time_start = 18000.0f;
	float activity_time_end = 6000.0f;
	float activity_time_variation = 0.0f;
	float home_rest_hot_above = 0.0f;
	float roost_time_start = 18000.0f;
	float roost_time_end = 6000.0f;
	float roost_time_variation = 0.0f;
	float roost_animation_start = 0.0f;
	float roost_animation_end = 0.0f;
	float roost_animation_fps = 0.0f;
	std::vector<std::string> roost_nodes;
	bool roost_hanging = false;
	float parent_follow_distance = 0.0f;
	float den_search_radius = 0.0f;
	float den_search_interval = 15.0f;
	float den_roof_distance = 4.0f;
	std::string den_required_group;
	bool den_require_dark = true;
	float den_cache_radius = 3.0f;
	float den_collect_fraction = 0.95f;
	int den_cache_capacity = 8;
	float herd_strength = 0.0f;
	float juvenile_herd_strength = -1.0f;
	float herd_radius = 12.0f;
	float herd_vertical_radius = 4.0f;
	float herd_spacing = 2.0f;
	float follow_radius = 0.0f;
	float follow_distance = 2.0f;
	float follow_switch_margin = 1.5f;
	float follow_target_dwell_seconds = 3.0f;
	bool roost_at_home = false;
};
