// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_definition_types.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Identity, callbacks, selectors, social behavior, perception, and combat.
struct FmMobBehaviorDefinition
{
	std::string behavior = "wander";
	std::string brain_mode = "rules";
	std::string brain_schema = "fmb1";
	std::string brain_model;
	bool brain_inherit = false;
	unsigned int brain_mutation_chance = 0;
	std::string faction;
	std::vector<std::string> groups;
	std::vector<std::string> npc_name_choices;
	std::string alarm_sound;
	float alarm_sound_gain = 0.35f;
	float alarm_sound_distance = 20.0f;
	std::string hunt_warning_sound;
	float hunt_warning_sound_gain = 0.5f;
	float hunt_warning_sound_distance = 16.0f;
	bool has_alarm_callback = false;
	bool has_hunt_warning_callback = false;
	std::string hunt_player_habitat;
	float hunt_player_near_lava_radius = 6.0f;
	bool has_hunt_player_callback = false;
	bool has_can_hunt_lua_callback = false;
	bool has_can_breed_callback = false;
	bool has_can_follow_player_callback = false;
	bool has_on_eat_callback = false;
	bool has_on_activate_callback = false;
	bool has_on_deactivate_callback = false;
	bool has_on_punch_callback = false;
	bool has_on_rightclick_callback = false;
	bool has_on_death_callback = false;
	bool has_get_staticdata_callback = false;
	bool has_lua_instance_callbacks = false;
	FmMobHuntPlayerRule hunt_player_rule;
	std::vector<std::string> hunt_species;
	std::vector<std::string> flee_species;
	std::vector<std::string> hunt_lua_entities;
	std::vector<std::string> flee_lua_entities;
	std::vector<std::string> hunt_factions;
	std::vector<std::string> ally_factions;
	std::vector<std::string> flee_factions;
	std::vector<std::string> hunt_groups;
	std::vector<std::string> flee_groups;
	std::vector<std::string> hunt_lua_groups;
	std::vector<std::string> flee_lua_groups;
	std::vector<std::string> avoid_nodes;
	std::vector<std::string> avoid_soft_nodes;
	float avoid_soft_cost = 1.0f;
	std::vector<std::string> avoid_species;
	std::vector<std::string> follow_species;
	std::vector<std::string> follow_factions;
	std::vector<std::string> follow_groups;
	std::vector<std::string> follow_lua_entities;
	std::vector<std::string> follow_lua_groups;
	std::vector<std::string> herd_factions;
	std::vector<std::string> herd_groups;
	bool follow_players = false;
	bool feed_on_rightclick = false;
	std::string rightclick_message;
	std::vector<std::string> avoid_factions;
	std::vector<std::string> avoid_groups;
	std::vector<std::string> avoid_lua_entities;
	std::vector<std::string> avoid_lua_groups;
	bool avoid_players = false;
	bool avoid_hard = false;
	float flee_radius = 0.0f;
	float flee_exit_radius = 0.0f;
	float flee_memory = 0.0f;
	float hearing_radius = 0.0f;
	std::vector<std::string> hearing_species;
	std::vector<std::string> hearing_factions;
	std::vector<std::string> hearing_groups;
	float footstep_hearing_radius = 0.0f;
	float footstep_threshold = 0.5f;
	float alarm_radius = 0.0f;
	float alarm_strength = 1.0f;
	float alarm_threshold = 0.5f;
	float alarm_interval = 3.0f;
	float alarm_impact_speed = 6.0f;
	bool alarm_on_impact = false;
	float hunt_radius = 0.0f;
	float hunt_reach = 1.2f;
	float hunt_cover_distance = 0.0f;
	float hunt_damage = 0.0f;
	float hunt_interval = 2.0f;
	float hunt_duration = 20.0f;
	float hunt_warning_seconds = 0.0f;
	float hunt_withdraw_seconds = 0.0f;
	float hunt_recovery_below_hp = 0.0f;
	float hunt_recovery_seconds = 0.0f;
	float hunt_recovery_heal = 0.0f;
	float hunt_leash = 24.0f;
	float hunt_territory_radius = 0.0f;
	float hunt_time_min = -1.0f;
	float hunt_time_max = -1.0f;
	bool hunt_when_satiated = false;
	bool return_home_outside_hunt_time = false;
	bool return_home_at_hunt_end = false;
	bool assist_allies = false;
	float assist_radius = 12.0f;
	bool defend_allies = false;
	float defend_radius = 12.0f;
	float retaliation_seconds = 0.0f;
	float attacker_memory_seconds = 60.0f;
	float attacker_memory_radius = 12.0f;
	float hazard_memory_seconds = 60.0f;
	float hazard_memory_radius = 3.0f;
	bool wander = false;
	bool flee_players = false;
	bool flee_all_native_mobs = false;
	bool flee_to_cover = false;
	bool flee_to_den = false;
	bool attacker_memory_flee = false;
	bool hunt_players = false;
	bool hunt_shore_pursuit = false;
	bool hunt_requires_line_of_sight = false;
	bool flee_ignore_visibility = false;
};
