// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_sao_movement_state.h"
#include "server/fm_mob_behavior_tree.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class FmMobSAO;

// Perception, decisions, food, threats, and environmental simulation state.
class FmMobSAORuntime : public FmMobSAOMovementState
{
	friend class FmMobEnvironment;
	friend class TestFmMobLifecycle;

protected:
	struct PreyCandidate
	{
		ServerActiveObject *object = nullptr;
		float distance = 0.0f;
		float attacker_severity = 0.0f;
		bool defending_ally = false;
		bool assisting_ally = false;
		bool ally_alarm = false;
		unsigned int relationship_priority = 0;
	};
	struct HuntTargetSelection
	{
		ServerActiveObject *prey = nullptr;
		float distance = 0.0f;
		bool aborted = false;
	};
	struct ThreatSelection
	{
		float distance = std::numeric_limits<float>::max();
		float severity = 0.0f;
		bool remembered_attacker = false;
		bool alarm = false;
		const char *relation = "flee_selector";
	};
	struct ThreatRouteSelection
	{
		bool water_refuge_found = false;
		v3opos_t water_refuge;
		bool den_escape_found = false;
		bool den_validated = false;
		bool den_is_safer = false;
		v3opos_t den_escape_target;
		bool cover_route_found = false;
		v3f cover_direction;
	};
	struct ActivityNeeds
	{
		bool can_collect_food = false;
		bool activity_time_open = false;
	};
	struct AllyCandidate
	{
		FmMobSAO *mob = nullptr;
		float distance = 0.0f;
		bool hunting = false;
	};
	struct AttackerMemory
	{
		std::string identity;
		v3pos_t last_position;
		float severity = 0.0f;
		float remaining = 0.0f;
	};
	struct HazardMemory
	{
		std::string source;
		v3pos_t position;
		float severity = 0.0f;
		float remaining = 0.0f;
	};
	struct ComfortCandidate
	{
		v3opos_t position;
		float temperature = 0.0f;
		float deviation = 0.0f;
		float distance = 0.0f;
		float heuristic_score = 0.0f;
		float heuristic_route_cost = 0.0f;
		bool direct_route = false;
	};
	struct NodeFoodCandidate
	{
		v3pos_t food_position;
		v3pos_t route_target;
		content_t content = CONTENT_IGNORE;
		float herd_penalty = 0.0f;
	};
	struct ContactStateSample
	{
		bool water_available = false;
		bool water_navigable = false;
		bool contact_available = false;
		bool lava_contact = false;
		float immersion = 0.0f;
		float liquid_heat_offset = 0.0f;
		float node_contact_damage = 0.0f;
	};

	struct FailedFoodMemory
	{
		std::string guid;
		v3pos_t position;
		float remaining = 0.0f;
	};

	using FmMobSAOMovementState::FmMobSAOMovementState;
	~FmMobSAORuntime() override = default;

public:
	bool isHuntingTarget(u16 target_id, const std::string &target_guid) const
	{
		return m_hunt_target_id == target_id && m_hunt_target_guid == target_guid &&
			   m_hunt_remaining > 0.0f;
	}
	bool hasActiveHuntTarget() const
	{
		return m_hunt_target_id != 0 && !m_hunt_target_guid.empty() &&
			   m_hunt_remaining > 0.0f;
	}
	const std::string &getCurrentGoal() const { return m_current_goal; }
	u8 getDistanceTier() const { return m_distance_tier; }
	float getLastHeat() const { return m_last_heat; }
	float getThermalDamage() const { return m_thermal_damage; }
	float getNodeContactDamage() const { return m_node_contact_damage; }
	float getLastNodeContactRate() const { return m_last_node_contact_rate; }
	float getLavaContactElapsed() const { return m_lava_contact_elapsed; }
	float getBreathRemaining() const { return m_breath_remaining; }
	const std::array<float, 4> &getGoalScores() const { return m_goal_scores; }
	const std::array<bool, 4> &getGoalEvaluated() const { return m_goal_evaluated; }
	const std::array<bool, 4> &getGoalEligible() const { return m_goal_eligible; }
	const std::array<std::string, 4> &getGoalReasons() const { return m_goal_reasons; }
	const std::string &getLastDecisionFailure() const { return m_last_decision_failure; }
	bool hasFoodReceipt(const std::string &receipt_id) const
	{
		return !receipt_id.empty() &&
			   std::find(m_food_receipts.begin(), m_food_receipts.end(), receipt_id) !=
					   m_food_receipts.end();
	}
	const std::string &getTaskMovementStatus() const { return m_task_movement_status; }

protected:
	float m_decision_interval = 0.25f;
	float m_decision_timer = 0.0f;
	bool m_decision_queued = false;
	float m_den_search_timer = 0.0f;
	float m_den_cache_refresh_timer = 0.0f;
	int m_den_cache_food_count = 0;
	unsigned int m_den_route_failures = 0;
	float m_distance_tier_timer = 0.0f;
	float m_perception_timer = 0.0f;
	float m_perception_interval = 0.5f;
	std::vector<ServerActiveObjectPtr> m_nearby_objects;
	std::vector<PreyCandidate> m_prey_candidate_scratch;
	std::vector<AllyCandidate> m_ally_candidate_scratch;
	std::vector<FmMobSAO *> m_defendable_ally_scratch;
	std::vector<FmMobPathObjectAvoidance> m_nearby_hazards;
	v3pos_t m_hazard_snapshot_origin;
	v3opos_t m_lava_habitat_escape_origin;
	v3pos_t m_last_prey_memory_position;
	v3pos_t m_hunt_target_last_position;
	float m_hazard_snapshot_timer = 0.0f;
	bool m_perception_snapshot_valid = false;
	bool m_hazard_snapshot_valid = false;
	float m_stats_timer = 0.0f;
	float m_stats_interval = 1.0f;
	bool m_has_periodic_stats = false;
	float m_weather_timer = 0.0f;
	float m_weather_interval = 1.0f;
	float m_lava_habitat_check_timer = 0.0f;
	float m_engagement_timer = 0.0f;
	float m_food_cooldown = 0.0f;
	float m_food_action_remaining = 0.0f;
	bool m_food_action_is_node = false;
	bool m_food_action_collect = false;
	u16 m_food_action_id = 0;
	std::string m_food_action_key;
	std::string m_food_action_guid;
	v3opos_t m_food_action_pos;
	MapNode m_food_action_node{CONTENT_IGNORE};
	float m_starvation_damage = 0.0f;
	float m_thermal_damage = 0.0f;
	float m_out_of_water_elapsed = 0.0f;
	float m_out_of_water_damage = 0.0f;
	float m_breath_remaining = 0.0f;
	float m_drowning_damage = 0.0f;
	float m_node_contact_damage = 0.0f;
	float m_lava_contact_elapsed = 0.0f;
	float m_node_contact_sample_timer = 0.0f;
	float m_last_node_contact_rate = 0.0f;
	v3bpos_t m_last_contact_block;
	bool m_contact_sample_attempted = false;
	float m_last_prey_memory_remaining = 0.0f;
	float m_hunt_cooldown = 0.0f;
	float m_hunt_remaining = 0.0f;
	float m_alarm_cooldown = 0.0f;
	float m_hunt_recovery_remaining = 0.0f;
	float m_hunt_recovery_heal_fraction = 0.0f;
	float m_hunt_warning_remaining = 0.0f;
	float m_hunt_withdraw_remaining = 0.0f;
	v3opos_t m_hunt_withdraw_from;
	float m_retaliation_remaining = 0.0f;
	float m_follow_target_dwell_remaining = 0.0f;
	std::vector<AttackerMemory> m_attacker_memories;
	HazardMemory m_hazard_memory;
	bool m_hazard_memory_trace_logged = false;
	float m_mate_remaining = 0.0f;
	float m_mate_retry_remaining = 0.0f;
	float m_last_heat = 0.0f;
	float m_water_immersion = 0.0f;
	float m_water_liquid_heat_offset = 0.0f;
	float m_water_depth = 0.0f;
	float m_water_depth_seek_retry_remaining = 0.0f;
	v3opos_t m_water_depth_goal;
	bool m_has_water_depth_goal = false;
	std::vector<v3pos_t> m_failed_water_depth_goals;
	v3bpos_t m_last_heat_block;
	float m_comfort_seek_elapsed = 0.0f;
	float m_comfort_dwell_elapsed = 0.0f;
	float m_comfort_goal_remaining = 0.0f;
	float m_comfort_search_remaining = 0.0f;
	float m_roost_retry_remaining = 0.0f;
	std::vector<std::pair<v3opos_t, float>> m_failed_comfort_goals;
	std::vector<ComfortCandidate> m_comfort_route_candidates;
	std::vector<FmMobPathBlockRevision> m_comfort_route_revisions;
	std::future<FmMobPathCostResult> m_comfort_route_future;
	std::shared_ptr<std::atomic_bool> m_comfort_route_cancel;
	v3pos_t m_comfort_route_start;
	std::vector<NodeFoodCandidate> m_food_route_candidates;
	std::vector<FmMobPathObjectAvoidance> m_food_object_avoidance_scratch;
	std::vector<FmMobPathBlockRevision> m_food_route_revisions;
	std::future<FmMobPathCostResult> m_food_route_future;
	std::shared_ptr<std::atomic_bool> m_food_route_cancel;
	v3pos_t m_food_route_start;
	std::vector<v3pos_t> m_failed_roost_positions;
	bool m_has_heat_sample = false;
	bool m_has_water_immersion = false;
	bool m_step_water_sampled = false;
	bool m_step_water_available = false;
	bool m_step_water_navigation_sampled = false;
	bool m_step_water_navigable = false;
	float m_step_water_immersion = 0.0f;
	bool m_has_water_depth = false;
	bool m_lava_contact = false;
	bool m_lava_habitat_lost = false;
	bool m_lava_habitat_escape = false;
	bool m_has_last_prey_memory = false;
	bool m_hunt_target_last_position_valid = false;
	bool m_hunt_target_was_player = false;
	bool m_weather_sample_attempted = false;
	bool m_temperature_seeking = false;
	bool m_heat_resting = false;
	bool m_comfort_route_pending = false;
	bool m_food_route_pending = false;
	bool m_food_route_waiting = false;
	bool m_has_comfort_goal = false;
	bool m_has_roost_position = false;
	bool m_has_watering_position = false;
	v3pos_t m_watering_position;
	float m_water_damage = 0.0f;
	float m_water_search_remaining = 0.0f;
	float m_diag_goal_cooldown = 0.0f;
	float m_diag_trace_elapsed = 0.0f;
	float m_relationship_trace_elapsed = 0.0f;
	float m_brain_trace_elapsed = 0.0f;
	u32 m_diag_goal_suppressed = 0;
	u32 m_diag_decision_sequence = 0;
	bool m_diag_selected = true;
	FmMobTraceSelection m_trace_selection;
	mutable std::array<u32, static_cast<std::size_t>(FmMobTraceFamily::Count)>
			m_diag_filtered_logs{};
	float m_task_reach = 1.0f;
	float m_task_best_distance = std::numeric_limits<float>::max();
	float m_task_stalled = 0.0f;
	float m_task_escape_retry = 0.0f;
	float m_nearest_player_distance = std::numeric_limits<float>::max();
	bool m_flee_active = false;
	std::vector<ServerActiveObjectPtr> m_perceived_objects;
	bool m_perceived_objects_capped = false;
	std::array<float, 4> m_goal_scores{};
	std::array<bool, 4> m_goal_evaluated{};
	std::array<bool, 4> m_goal_eligible{};
	std::array<std::string, 4> m_goal_reasons{};
	ItemStack m_carried_food;
	std::string m_current_goal = "idle";
	fm_mob_behavior_tree::TreeDefinition m_behavior_tree =
			fm_mob_behavior_tree::wildlife_tree("generic", false, false, false);
	std::future<FmMobBrainResult> m_brain_future;
	std::future<FmMobBrainV2Result> m_brain_future_v2;
	std::future<FmMobBrainV3Result> m_brain_future_v3;
	u16 m_brain_v2_pending_hunt_id = 0;
	std::string m_brain_v2_pending_hunt_guid;
	std::int16_t m_brain_v2_pending_threat_present = 0;
	std::int16_t m_brain_v2_pending_threat_proximity = 0;
	std::array<std::int16_t, fm_mob_brain::FMB2_OUTPUTS> m_brain_v2_pending_base_scores{};
	std::int16_t m_brain_v2_pending_switch_margin = 0;
	u16 m_brain_v3_pending_hunt_id = 0;
	std::string m_brain_v3_pending_hunt_guid;
	u16 m_brain_v3_pending_follow_id = 0;
	std::string m_brain_v3_pending_follow_guid;
	std::int16_t m_brain_v3_pending_threat_present = 0;
	std::int16_t m_brain_v3_pending_threat_proximity = 0;
	std::array<std::int16_t, fm_mob_brain::FMB3_OUTPUTS> m_brain_v3_pending_base_scores{};
	std::int16_t m_brain_v3_pending_switch_margin = 0;
	std::shared_ptr<std::atomic_bool> m_brain_cancel;
	std::string m_brain_pending_goal;
	fm_mob_behavior_tree::WildlifeTree m_brain_pending_tree =
			fm_mob_behavior_tree::WildlifeTree::Generic;
	u32 m_brain_pending_eligible = 0;
	std::int16_t m_brain_pending_threat_present = 0;
	std::int16_t m_brain_pending_threat_proximity = 0;
	std::array<std::int16_t, fm_mob_brain::OUTPUTS> m_brain_pending_base_scores{};
	std::int16_t m_brain_pending_switch_margin = 0;
	bool m_brain_pending_trace = false;
	std::string m_goal_elapsed_name;
	float m_goal_elapsed = 0.0f;
	float m_brain_pending_remaining = 0.0f;
	u32 m_brain_pending_id = 0;
	u32 m_brain_next_id = 0;
	std::vector<content_t> m_food_node_ids;
	std::vector<content_t> m_avoid_node_ids;
	std::vector<content_t> m_avoid_soft_node_ids;
	std::vector<content_t> m_food_node_top_only_ids;
	std::vector<std::pair<content_t, content_t>> m_food_node_regrowth;
	std::vector<FailedFoodMemory> m_failed_food;
	std::vector<std::pair<std::string, float>> m_failed_hunts;
	u8 m_distance_tier = 2;
	v3opos_t m_nearest_threat;
	v3opos_t m_hunt_origin;
	v3opos_t m_food_target;
	v3opos_t m_task_target;
	v3opos_t m_comfort_goal;
	v3opos_t m_roost_position;
	std::string m_task_movement_status = "idle";
	v3pos_t m_food_node_target;
	u16 m_food_object_id = 0;
	std::string m_food_object_guid;
	std::string m_threat_object_guid;
	std::string m_hunt_target_guid;
	u32 m_hunt_trace_sequence = 0;
	std::string m_retaliation_target_guid;
	std::string m_last_decision_failure;
	std::vector<std::string> m_food_receipts;
	u16 m_threat_object_id = 0;
	u16 m_hunt_target_id = 0;
	u16 m_follow_target_id = 0;
	std::string m_follow_target_guid;
	float m_follow_target_distance = 0.0f;
	v3pos_t m_hunt_recovery_position;
	bool m_has_hunt_recovery_position = false;
	v3pos_t m_heat_rest_position;
	bool m_has_heat_rest_position = false;
	float m_heat_rest_search_remaining = 0.0f;
	float m_heat_rest_validate_remaining = 0.0f;
	v3pos_t m_brain_shelter_position;
	bool m_has_brain_shelter_position = false;
	float m_brain_shelter_retry_remaining = 0.0f;
	u16 m_retaliation_target_id = 0;
	bool m_in_direct_punch = false;
	bool m_suppress_hazard_memory = false;
	bool m_has_threat = false;
	std::int16_t m_neural_threat_present = 0;
	std::int16_t m_neural_threat_proximity = 0;
	float m_threat_memory_remaining = 0.0f;
	bool m_has_food_target = false;
	bool m_has_food_node_target = false;
	bool m_hunt_route_failed = false;
	bool m_hunt_shore_ground_leg = false;
	bool m_hunt_shore_has_bank = false;
	bool m_hunt_shore_has_water_approach = false;
	v3pos_t m_hunt_shore_bank;
	v3pos_t m_hunt_shore_water_approach;
};
