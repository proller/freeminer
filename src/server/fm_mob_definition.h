// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_behavior_definition.h"
#include "server/fm_mob_definition_types.h"
#include "server/fm_mob_movement_definition.h"
#include "server/fm_mob_spawn_definition.h"
#include "server/fm_mob_survival_definition.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

struct FmMobInstanceOverrides
{
	std::optional<float> visual_scale;
	std::optional<bool> scale_collisionbox;
	std::optional<float> initial_hunger;
	std::optional<u16> level;
	std::optional<v3pos_t> home;
	std::optional<std::string> faction;
	std::optional<std::string> npc_display_name;
	std::optional<std::string> earth_home_key;
	std::optional<std::string> village_id;
	std::optional<std::string> resident_id;
	std::optional<std::vector<std::string>> groups;
	std::vector<std::pair<std::string, float>> initial_stats;
};

struct FmMobLegacyNpcState
{
	std::string display_name;
	bool earth_citizen = false;
	std::string earth_home_key;
	std::vector<std::string> familiar;
};

// Keep the registration-facing field layout source-compatible while separating
// independent definition domains. This is a value type, not a polymorphic API.
struct FmMobDefinition final : public FmMobBehaviorDefinition,
							   public FmMobMovementDefinition,
							   public FmMobSurvivalDefinition,
							   public FmMobSpawnDefinition
{
};

struct FmMobInstanceCallbacks
{
	bool has_lua_instance_callbacks = false;
	bool has_alarm_callback = false;
	bool has_hunt_warning_callback = false;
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
};
