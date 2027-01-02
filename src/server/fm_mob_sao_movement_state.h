// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_sao_state.h"

#include <limits>
#include <memory>
#include <string>
#include <vector>

// Locomotion, routing, water traversal, jumping, falling, and flight state.
class FmMobSAOMovementState : public FmMobSAOState
{
	friend class FmMobEnvironment;
	friend class TestFmMobLifecycle;

protected:
	using FmMobSAOState::FmMobSAOState;
	~FmMobSAOMovementState() override = default;

	struct FailedBreathExit
	{
		v3pos_t ground;
		v3pos_t water_approach;
		bool has_water_approach = false;
		float remaining = 0.0f;
	};

public:
	bool hasWanderGoal() const { return m_has_wander_goal; }
	v3opos_t getWanderGoal() const { return m_wander_goal; }
	float getWalkSpeed() const { return m_walk_speed; }
	float getRunSpeed() const { return m_run_speed; }
	bool isSeekingWater() const { return m_seeking_water; }
	bool isSeekingAir() const { return m_seeking_air; }
	bool canSetSleepPose() const
	{
		return m_definition->animation_sleep_fps > 0.0f &&
			   m_definition->animation_idle_fps > 0.0f &&
			   m_definition->animation_walk_fps > 0.0f;
	}
	bool setSleepPose(bool sleeping)
	{
		if (sleeping && !canSetSleepPose())
			return false;
		m_sleep_pose_requested = sleeping;
		return true;
	}

protected:
	float m_walk_speed = 0.0f;
	float m_run_speed = 0.0f;
	float m_path_speed_factor = 1.0f;
	float m_walk_factor = 0.0f;
	float m_walk_angle = 0.0f;
	bool m_has_walk_heading = false;
	v3opos_t m_wander_goal;
	bool m_has_wander_goal = false;
	float m_target_yaw = 0.0f;
	bool m_has_target_yaw = false;
	float m_jump_speed = 0.0f;
	float m_jump_remaining = 0.0f;
	float m_jump_cooldown = 0.0f;
	v3f m_jump_direction;
	float m_wander_remaining = 0.0f;
	float m_water_rescue_search_remaining = 0.0f;
	float m_breath_escape_search_remaining = 0.0f;
	float m_ground_breath_escape_search_remaining = 0.0f;
	float m_fall_damage_peak_speed = 0.0f;
	float m_flight_timer = 0.0f;
	float m_flight_cooldown = 0.0f;
	float m_path_retry_timer = 0.0f;
	float m_path_lifetime = 0.0f;
	std::vector<v3pos_t> m_path;
	std::vector<FmMobPathBlockRevision> m_path_terrain_revisions;
	std::future<FmMobPathResult> m_path_future;
	bool m_path_future_is_water = false;
	std::shared_ptr<std::atomic_bool> m_path_cancel;
	v3pos_t m_path_start;
	v3pos_t m_path_request_target;
	v3pos_t m_path_request_segment_target;
	u32 m_path_next_request = 0;
	u32 m_path_active_request = 0;
	u32 m_path_cancellation_reported = 0;
	std::vector<v3pos_t> m_failed_water_rescue_goals;
	std::vector<FailedBreathExit> m_failed_breath_escape_goals;
	std::vector<v3pos_t> m_failed_water_waypoints;
	std::vector<std::pair<v3pos_t, v3pos_t>> m_failed_ground_segments;
	std::size_t m_path_index = 0;
	std::size_t m_path_approach_next = 0;
	v3pos_t m_path_target;
	v3pos_t m_ground_route_target;
	v3pos_t m_ground_segment_goal;
	bool m_ground_full_drop_retry = false;
	v3pos_t m_ground_full_drop_retry_segment;
	std::vector<FmMobPathBlockRevision> m_ground_safe_drop_revisions;
	v3pos_t m_water_route_target;
	v3pos_t m_water_segment_goal;
	v3pos_t m_water_path_goal;
	v3pos_t m_water_rescue_goal;
	v3pos_t m_path_progress_target;
	std::size_t m_path_progress_index = 0;
	float m_path_progress_distance = std::numeric_limits<float>::max();
	float m_path_stalled_elapsed = 0.0f;
	float m_crowd_refresh_remaining = 0.0f;
	float m_crowd_wait_elapsed = 0.0f;
	unsigned int m_crowd_backtracks = 0;
	std::string m_crowd_blocker_guid;
	bool m_path_progress_active = false;
	bool m_has_water_path_goal = false;
	bool m_has_water_route_target = false;
	bool m_has_ground_route_target = false;
	bool m_ground_projection_failed = false;
	bool m_seeking_water = false;
	bool m_has_water_rescue_goal = false;
	int m_animation_state = -1;
	bool m_sleep_pose_requested = false;
	float m_attack_animation_remaining = 0.0f;
	v3bpos_t m_gravity_block;
	v3opos_t m_jump_landing;
	v3opos_t m_flight_landing;
	std::vector<v3opos_t> m_flight_route;
	bool m_wander = false;
	bool m_path_deferred = false;
	bool m_path_failed = false;
	bool m_path_risky_drop_fallback = false;
	bool m_is_flying = false;
	bool m_amphibious_in_water = false;
	bool m_flight_gravity_disabled = false;
	bool m_has_flight_landing = false;
	bool m_has_flight_waypoint = false;
	std::size_t m_flight_route_index = 0;
	bool m_is_jumping = false;
	bool m_is_dropping = false;
	bool m_fall_damage_has_support_state = false;
	bool m_fall_damage_was_supported = false;
	bool m_has_gravity_block = false;
	bool m_seeking_air = false;
	bool m_breathable_head = false;
	bool m_breath_depletion_logged = false;
	bool m_has_breath_escape_goal = false;
	bool m_breath_escape_goal_is_ground = false;
	bool m_breath_escape_has_water_approach = false;
	v3pos_t m_breath_escape_goal;
	// Preserve the collision-resolved bank height; integer coordinates cannot
	// represent the required body-base clearance above a slab or other floor.
	v3opos_t m_breath_escape_ground_position;
	v3pos_t m_breath_escape_water_approach;
};
