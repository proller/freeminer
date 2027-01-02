// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"
#include "server/fm_mob_behavior_tree.h"

using namespace fm_mob_sao_detail;

float FmMobSAO::getHomeDistanceNormalized() const
{
	if (!m_has_home)
		return 0.0f;
	const float radius = m_definition->home_radius > 0.0f ? m_definition->home_radius
						 : m_definition->sensing_radius > 0.0f
								 ? m_definition->sensing_radius
								 : 32.0f;
	const v3opos_t home = intToFloat(m_home_position, BS);
	return std::clamp(
			static_cast<float>(getBasePosition().getDistanceFrom(home)) / (radius * BS),
			0.0f, 1.0f);
}

bool FmMobSAO::setVillageResting(bool resting)
{
	if (m_definition->behavior != "npc")
		return false;
	if (resting) {
		m_path.clear();
		if (m_path_cancel)
			m_path_cancel->store(true, std::memory_order_relaxed);
		m_has_wander_goal = false;
		m_wander_remaining = 0.0f;
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		setVelocity(velocity);
		m_current_goal = "village_rest";
	} else if (m_current_goal == "village_rest") {
		m_current_goal = "idle";
	}
	return true;
}

fm_village_brain::Activity FmMobSAO::applyVillageActivity(
		fm_village_brain::TreeKind tree, fm_village_brain::Activity selected)
{
	using fm_village_brain::Activity;
	if (tree == fm_village_brain::TreeKind::EarthCitizen) {
		const bool sleeping = selected == Activity::Sleep;
		if (!setSleepPose(sleeping) && sleeping)
			selected = Activity::Work;
	}
	if ((tree == fm_village_brain::TreeKind::Villager ||
				tree == fm_village_brain::TreeKind::EarthCitizen) &&
			(selected == Activity::Rest || selected == Activity::Work)) {
		setVillageResting(selected == Activity::Rest);
	}
	return selected;
}

bool FmMobSAO::applyVillageMandatory(
		fm_village_brain::TreeKind tree, fm_village_brain::Mandatory mandatory)
{
	using fm_village_brain::Mandatory;
	if (mandatory == Mandatory::Sleep)
		return tree == fm_village_brain::TreeKind::EarthCitizen && setSleepPose(true);
	if (mandatory == Mandatory::Wake)
		return setSleepPose(false);
	return true;
}

bool FmMobSAO::tickShelterTreeLeaf()
{
	if (!m_prop.physical || m_definition->swims || m_is_flying)
		return false;
	if (m_has_brain_shelter_position) {
		const v3opos_t shelter = intToFloat(m_brain_shelter_position, BS);
		aabb3f collisionbox = m_prop.collisionbox;
		collisionbox.MinEdge *= BS;
		collisionbox.MaxEdge *= BS;
		bool valid =
				hasGroundSupport(shelter) && !isAvoidedAt(shelter) &&
				!isDangerousAt(shelter) &&
				!collision_check_intersection(m_env, m_env->getGameDef(), collisionbox,
						oposToV3f(shelter), this, m_prop.collideWithObjects);
		const v3opos_t roof_probe =
				shelter + v3opos_t(0, m_prop.collisionbox.MaxEdge.Y * BS + 0.1f * BS, 0);
		bool roof_found = false;
		for (pos_t height = 1; valid && height <= 4; ++height) {
			const MapNode roof = m_env->getMap().getNodeTry(
					oposToPos(roof_probe + v3opos_t(0, height * BS, 0), BS));
			if (roof.getContent() == CONTENT_IGNORE) {
				valid = false;
				break;
			}
			if (m_env->getGameDef()->ndef()->get(roof).walkable) {
				roof_found = true;
				break;
			}
		}
		if (!valid || !roof_found)
			m_has_brain_shelter_position = false;
	}
	if (!m_has_brain_shelter_position) {
		m_has_hunt_recovery_position = false;
		if (!findHuntRecoveryCover(getBasePosition()))
			return false;
		m_brain_shelter_position = m_hunt_recovery_position;
		m_has_brain_shelter_position = true;
		m_has_hunt_recovery_position = false;
	}
	const v3opos_t shelter = intToFloat(m_brain_shelter_position, BS);
	if (getBasePosition().getDistanceFrom(shelter) <= 0.75f * BS) {
		m_has_brain_shelter_position = false;
		m_current_goal = "idle";
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		setVelocity(velocity);
		return true;
	}
	m_current_goal = "seek_shelter";
	moveToward(shelter, false);
	if (!m_path_deferred && m_path_failed) {
		m_has_brain_shelter_position = false;
		m_brain_shelter_retry_remaining = 5.0f;
		m_current_goal = "idle";
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		setVelocity(velocity);
	}
	return true;
}

bool FmMobSAO::tickReturnHomeTreeLeaf(const char *goal, float radius, bool rest_at_home)
{
	if (!m_has_home)
		return false;
	const v3opos_t home = intToFloat(m_home_position, BS);
	const float distance = static_cast<float>(getBasePosition().getDistanceFrom(home));
	if (rest_at_home && distance <= 0.75f * BS) {
		v3f velocity = getVelocity();
		velocity.X = velocity.Y = velocity.Z = 0.0f;
		setVelocity(velocity);
		m_path.clear();
		if (m_path_cancel)
			m_path_cancel->store(true, std::memory_order_relaxed);
		m_current_goal = "day_rest";
		return true;
	}
	if (!rest_at_home && radius > 0.0f && distance <= radius * BS)
		return false;
	m_current_goal = goal;
	moveToward(home, false);
	return true;
}

bool FmMobSAO::tickMandatoryHomeTreeLeaf(const v3opos_t &position, bool hunt_time_open)
{
	if (m_definition->return_home_at_hunt_end && !hunt_time_open && m_has_home) {
		m_goal_evaluated[2] = true;
		m_goal_eligible[2] = true;
		m_goal_scores[2] = 40.0f;
		m_goal_reasons[2] = "hunt_window_closed";
		tickReturnHomeTreeLeaf("return_home_day", 0.0f, true);
		return true;
	}
	if (m_definition->return_home_outside_hunt_time && !hunt_time_open &&
			m_definition->home_radius > 0.0f && m_has_home &&
			position.getDistanceFrom(intToFloat(m_home_position, BS)) >
					m_definition->home_radius * BS) {
		m_goal_evaluated[2] = true;
		m_goal_eligible[2] = true;
		m_goal_scores[2] = 40.0f;
		m_goal_reasons[2] = "outside_home_radius";
		tickReturnHomeTreeLeaf("return_home", m_definition->home_radius);
		return true;
	}
	if (m_definition->behavior == "npc" && m_has_home) {
		const v3opos_t home = intToFloat(m_home_position, BS);
		const float distance = static_cast<float>(position.getDistanceFrom(home));
		m_goal_evaluated[2] = true;
		m_goal_eligible[2] = distance > 10.0f * BS;
		m_goal_scores[2] = m_goal_eligible[2] ? 40.0f : 0.0f;
		m_goal_reasons[2] =
				m_goal_eligible[2] ? "outside_npc_home_radius" : "within_npc_home_radius";
		if (m_goal_eligible[2]) {
			tickReturnHomeTreeLeaf("return_home", 10.0f);
			return true;
		}
	}
	return false;
}

bool FmMobSAO::tickThermalSafetyTreeLeaf(const v3opos_t &position)
{
	if (!thermalShelterIsUrgent())
		return false;
	cancelFoodAction("temperature_seek");
	cancelMating();
	cancelHunt(false, "thermal_safety");
	if (m_task_movement_status == "moving" || m_task_movement_status == "arrived") {
		m_task_movement_status = "interrupted";
		cancelTaskMovement();
		m_task_movement_status = "interrupted";
	}
	return seekComfortTemperature(position);
}

void FmMobSAO::tickThreatFleeTreeLeaf(bool water_refuge_found,
		const v3opos_t &water_refuge, bool den_escape_found,
		const v3opos_t &den_escape_target, bool cover_route_found,
		const v3f &cover_direction, const v3opos_t &position, const char *threat_relation,
		bool den_validated, bool den_is_safer)
{
	if (isLogSelected(FmMobTraceFamily::Decision) && tracestream &&
			m_diag_trace_elapsed >= 4.0f) {
		const char *escape_route = water_refuge_found  ? "water_refuge"
								   : den_escape_found  ? "den"
								   : cover_route_found ? "cover"
													   : "direct";
		tracestream << "[fm_mob] event=flee_route species=" << m_init_name
					<< " guid=" << getGUID() << " id=" << m_id
					<< " seq=" << m_diag_decision_sequence << " route=" << escape_route
					<< " relation=" << threat_relation
					<< " den_enabled=" << m_definition->flee_to_den
					<< " den_valid=" << den_validated << " den_safer=" << den_is_safer
					<< " threat_id=" << m_threat_object_id << std::endl;
	}
	if (water_refuge_found) {
		moveToward(water_refuge, false, 1.35f);
		if (m_path_failed) {
			if (isLogSelected(FmMobTraceFamily::Decision) && tracestream &&
					m_diag_trace_elapsed >= 4.0f)
				tracestream << "[fm_mob] event=flee_route_fallback species="
							<< m_init_name << " guid=" << getGUID() << " id=" << m_id
							<< " from=water_refuge to=direct" << std::endl;
			moveToward(m_nearest_threat, true);
		}
	} else if (den_escape_found) {
		moveToward(den_escape_target, false, 1.35f);
		if (m_path_failed) {
			if (isLogSelected(FmMobTraceFamily::Decision) && tracestream &&
					m_diag_trace_elapsed >= 4.0f)
				tracestream << "[fm_mob] event=flee_route_fallback species="
							<< m_init_name << " guid=" << getGUID() << " id=" << m_id
							<< " from=den to=" << (cover_route_found ? "cover" : "direct")
							<< std::endl;
			if (cover_route_found) {
				const v3opos_t retreat_target =
						position - v3opos_t(cover_direction.X * 4.0f * BS, 0,
										   cover_direction.Z * 4.0f * BS);
				moveToward(retreat_target, true);
			} else {
				moveToward(m_nearest_threat, true);
			}
		}
	} else if (cover_route_found) {
		const v3opos_t retreat_target =
				position -
				v3opos_t(cover_direction.X * 4.0f * BS, 0, cover_direction.Z * 4.0f * BS);
		moveToward(retreat_target, true);
	} else {
		moveToward(m_nearest_threat, true);
	}
}

bool FmMobSAO::tickHuntRecoveryTreeLeaf(const v3opos_t &position)
{
	if (m_hunt_recovery_remaining <= 0.0f)
		return false;
	if (!m_has_hunt_recovery_position)
		findHuntRecoveryCover(position);
	if (m_has_hunt_recovery_position) {
		const v3opos_t cover = intToFloat(m_hunt_recovery_position, BS);
		if (position.getDistanceFrom(cover) > 0.75f * BS) {
			m_current_goal = "hunt_recover_move";
			moveToward(cover, false);
			if (!m_path_deferred && m_path_failed) {
				m_has_hunt_recovery_position = false;
				m_hunt_recovery_remaining =
						std::max(0.0f, m_hunt_recovery_remaining - m_decision_interval);
			}
			return true;
		}
		m_current_goal = "hunt_recover";
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		setVelocity(velocity);
		m_hunt_recovery_remaining =
				std::max(0.0f, m_hunt_recovery_remaining - m_decision_interval);
		m_hunt_recovery_heal_fraction +=
				m_definition->hunt_recovery_heal * m_decision_interval;
		const int heal = static_cast<int>(m_hunt_recovery_heal_fraction);
		if (heal > 0) {
			m_hunt_recovery_heal_fraction -= heal;
			setHP(std::min(static_cast<s32>(m_prop.hp_max),
						  static_cast<s32>(getHP()) + heal),
					PlayerHPChangeReason(PlayerHPChangeReason::SET_HP));
		}
	} else {
		m_current_goal = "hunt_recover_search";
		m_hunt_recovery_remaining =
				std::max(0.0f, m_hunt_recovery_remaining - m_decision_interval);
	}
	return true;
}

bool FmMobSAO::tickHuntWithdrawTreeLeaf()
{
	if (m_hunt_withdraw_remaining <= 0.0f)
		return false;
	m_current_goal = "hunt_withdraw";
	moveToward(m_hunt_withdraw_from, true);
	return true;
}

bool FmMobSAO::tickTaskMovementTreeLeaf(const v3opos_t &position)
{
	if (m_task_movement_status == "arrived") {
		if (position.getDistanceFrom(m_task_target) > m_task_reach * BS) {
			m_task_movement_status = "interrupted";
			return true;
		}
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		setVelocity(velocity);
		m_current_goal = "task_arrived";
		return true;
	}
	if (m_task_movement_status != "moving")
		return false;
	const float distance =
			static_cast<float>(position.getDistanceFrom(m_task_target)) / BS;
	if (distance <= m_task_reach) {
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		setVelocity(velocity);
		m_task_movement_status = "arrived";
		m_current_goal = "task_arrived";
		return true;
	}
	if (distance + 0.2f < m_task_best_distance) {
		m_task_best_distance = distance;
		m_task_stalled = 0.0f;
		m_task_escape_retry = 0.0f;
	} else {
		m_task_stalled += m_decision_interval;
		m_task_escape_retry = std::max(0.0f, m_task_escape_retry - m_decision_interval);
	}
	if (m_task_stalled >= 2.0f && m_task_escape_retry <= 0.0f && !m_is_jumping &&
			m_definition->jump_height >= 0.25f) {
		m_task_escape_retry = 2.0f;
		const v3opos_t offset = m_task_target - position;
		v3f forward(offset.X, 0.0f, offset.Z);
		if (forward.getLengthSQ() > 0.001f) {
			forward.normalize();
			constexpr float pi = 3.14159265f;
			const std::array<float, 9> angles = {0.0f, pi / 4.0f, -pi / 4.0f, pi / 2.0f,
					-pi / 2.0f, pi / 8.0f, -pi / 8.0f, 3.0f * pi / 8.0f,
					-3.0f * pi / 8.0f};
			for (const float angle : angles) {
				const float cosine = std::cos(angle);
				const float sine = std::sin(angle);
				const v3f trial(forward.X * cosine - forward.Z * sine, 0.0f,
						forward.X * sine + forward.Z * cosine);
				if (tryStartJump(trial)) {
					m_task_best_distance = distance;
					m_task_stalled = 0.0f;
					m_current_goal = "task_escape_jump";
					return true;
				}
			}
		}
	}
	if (m_task_stalled >= 12.0f) {
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		setVelocity(velocity);
		m_task_movement_status = "blocked";
		m_current_goal = "task_blocked";
		return true;
	}
	m_current_goal = "task_move";
	moveToward(m_task_target, false);
	return true;
}

bool FmMobSAO::tickBehaviorTreeFallback()
{
	const auto &tree = m_behavior_tree;
	const bool wandering_enabled = m_wander;
	std::uint32_t eligible = fm_mob_behavior_tree::goal_bit(fm_mob_brain::Goal::Idle) |
							 (wandering_enabled ? fm_mob_behavior_tree::goal_bit(
														  fm_mob_brain::Goal::Wander)
												: 0u);
	if (m_definition->follow_radius > 0.0f || m_definition->herd_radius > 0.0f)
		eligible |= fm_mob_behavior_tree::goal_bit(fm_mob_brain::Goal::Regroup);
	return fm_mob_behavior_tree::tick_fallback_selector(
			tree, eligible, [&](fm_mob_brain::Goal goal) {
				return tickWildlifeActionTreeLeaf(goal, true, nullptr, false, v3pos_t());
			});
}

std::uint32_t FmMobSAO::wildlifeTreeEligibleActions(bool has_food, bool current_hazard,
		bool has_regroup_target, std::uint32_t tree_allowed)
{
	using fm_mob_brain::Goal;
	std::uint32_t eligible = fm_mob_behavior_tree::goal_bit(Goal::Idle);
	if (m_wander && m_walk_speed > 0.0f)
		eligible |= fm_mob_behavior_tree::goal_bit(Goal::Wander);
	if (has_food)
		eligible |= fm_mob_behavior_tree::goal_bit(Goal::Forage);
	if (m_has_home && m_definition->home_radius > 0.0f &&
			getBasePosition().getDistanceFrom(intToFloat(m_home_position, BS)) >
					m_definition->home_radius * BS)
		eligible |= fm_mob_behavior_tree::goal_bit(Goal::ReturnHome);
	if (m_prop.physical && !usesWaterMovement() && !m_is_flying &&
			m_brain_shelter_retry_remaining <= 0.0f &&
			(m_has_brain_shelter_position || m_current_goal == "seek_shelter") &&
			(m_current_goal == "seek_shelter" || current_hazard))
		eligible |= fm_mob_behavior_tree::goal_bit(Goal::SeekShelter);
	if (has_regroup_target)
		eligible |= fm_mob_behavior_tree::goal_bit(Goal::Regroup);

	return eligible & tree_allowed;
}

bool FmMobSAO::tickWildlifeActionTreeLeaf(fm_mob_brain::Goal goal, bool fallback,
		ServerActiveObject *food, bool has_node_food, const v3pos_t &node_food_position)
{
	switch (goal) {
	case fm_mob_brain::Goal::Idle: {
		m_current_goal = "idle";
		if (fallback) {
			m_goal_evaluated[3] = true;
			m_goal_eligible[3] = false;
			m_goal_scores[3] = 0.0f;
			m_goal_reasons[3] = "wandering_disabled";
			m_has_wander_goal = false;
			m_wander_remaining = 0.0f;
		}
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		if (fallback && usesWaterMovement())
			velocity.Y = 0.0f;
		setVelocity(velocity);
		return true;
	}
	case fm_mob_brain::Goal::Wander:
		return tickWanderTreeLeaf(fallback);
	case fm_mob_brain::Goal::Regroup:
		return tickRegroupTreeLeaf();
	case fm_mob_brain::Goal::Forage:
		return tickForageTreeLeaf(food, has_node_food, node_food_position);
	case fm_mob_brain::Goal::ReturnHome:
		return m_definition->home_radius > 0.0f &&
			   tickReturnHomeTreeLeaf("return_home", m_definition->home_radius);
	case fm_mob_brain::Goal::SeekShelter:
		return tickShelterTreeLeaf();
	default:
		return false;
	}
}

bool FmMobSAO::tickWanderTreeLeaf(bool fallback)
{
	if ((!fallback && !m_wander) || (!fallback && m_walk_speed <= 0.0f))
		return false;
	const bool start_wander = m_current_goal != "wander" || m_wander_remaining <= 0.0f;
	m_current_goal = "wander";
	if (fallback) {
		m_goal_evaluated[3] = true;
		m_goal_eligible[3] = true;
		m_goal_scores[3] = 10.0f;
		m_goal_reasons[3] = "fallback";
	}
	if (start_wander)
		updateWalkVelocity();
	if (fallback && m_has_wander_goal) {
		const v3opos_t position = getBasePosition();
		if (position.getDistanceFrom(m_wander_goal) <= 0.65f * BS) {
			m_has_wander_goal = false;
			m_wander_remaining = 0.0f;
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			if (usesWaterMovement())
				velocity.Y = 0.0f;
			setVelocity(velocity);
		} else {
			moveToward(m_wander_goal, false, m_walk_factor);
			if (m_path_failed) {
				m_has_wander_goal = false;
				m_wander_remaining = 0.0f;
			}
		}
	}
	if (fallback && start_wander && m_definition->behavior == "bird" && !m_is_flying &&
			m_flight_cooldown <= 0.0f && nextRandom() % 4 == 0) {
		v3f velocity = getVelocity();
		const v3f direction(velocity.X, 0.0f, velocity.Z);
		if (tryStartBirdFlight(direction, 1.25f, m_definition->flight_duration))
			velocity = getVelocity();
		setVelocity(velocity);
	}
	return true;
}

bool FmMobSAO::findCurrentHerdTarget(v3opos_t *target) const
{
	const float herd_strength = getHerdStrength();
	if (!target || herd_strength <= 0.0f || m_definition->herd_radius <= 0.0f ||
			m_walk_speed <= 0.0f)
		return false;
	const v3opos_t position = getBasePosition();
	double center_x = position.X;
	double center_z = position.Z;
	unsigned int neighbors = 0;
	unsigned int examined = 0;
	for (const ServerActiveObjectPtr &object : m_nearby_objects) {
		auto *other = object ? dynamic_cast<FmMobSAO *>(object.get()) : nullptr;
		if (!other || other->isGone() || !isHerdCompatibleWith(*other) ||
				m_env->getActiveObject(other->getId()) != other)
			continue;
		if (++examined > 64)
			break;
		const v3opos_t other_position = other->getBasePosition();
		const double distance =
				std::hypot(other_position.X - position.X, other_position.Z - position.Z);
		const double vertical_distance = std::abs(other_position.Y - position.Y);
		const double herd_radius = m_definition->herd_radius * BS;
		const double herd_vertical_radius = m_definition->herd_vertical_radius * BS;
		if (!std::isfinite(distance) || !std::isfinite(vertical_distance) ||
				distance >= herd_radius || vertical_distance >= herd_vertical_radius)
			continue;
		center_x += other_position.X;
		center_z += other_position.Z;
		++neighbors;
	}
	if (!neighbors)
		return false;
	center_x /= neighbors + 1;
	center_z /= neighbors + 1;
	if (std::hypot(center_x - position.X, center_z - position.Z) <= getHerdSpacing() * BS)
		return false;
	*target = v3opos_t(center_x, position.Y, center_z);
	return true;
}

bool FmMobSAO::tickRegroupTreeLeaf()
{
	const bool follow_is_separate_neural_goal = m_definition->brain_schema == "fmb3" &&
												m_definition->brain_mode == "active" &&
												static_cast<bool>(m_brain_model_v3) &&
												m_behavior_tree.allows_follow;
	if (!follow_is_separate_neural_goal && tickFollowTreeLeaf(getBasePosition()))
		return true;
	v3opos_t target;
	if (!findCurrentHerdTarget(&target))
		return false;
	const bool changed_goal = m_current_goal != "regroup";
	m_current_goal = "regroup";
	moveToward(target, false);
	if (changed_goal && isLogSelected(FmMobTraceFamily::Decision) && tracestream) {
		tracestream << "[fm_mob] event=goal_selected species=" << m_init_name
					<< " guid=" << getGUID() << " seq=" << m_diag_decision_sequence
					<< " goal=regroup reason=herd_center target=" << target
					<< " target_unit=world path_failed=" << m_path_failed << std::endl;
	}
	return true;
}

bool FmMobSAO::tickForageTreeLeaf(
		ServerActiveObject *food, bool has_node_food, const v3pos_t &node_food_position)
{
	if (m_food_route_waiting)
		return false;
	const v3opos_t position = getBasePosition();
	const float item_distance =
			food && !food->isGone()
					? static_cast<float>(
							  food->getBasePosition().getDistanceFrom(position))
					: std::numeric_limits<float>::max();
	const float node_distance = has_node_food
										? static_cast<float>(position.getDistanceFrom(
												  intToFloat(node_food_position, BS)))
										: std::numeric_limits<float>::max();
	if (m_definition->behavior == "rat" && m_home_is_den && m_den_cache_food_count > 0) {
		const float den_distance = static_cast<float>(
				position.getDistanceFrom(intToFloat(m_home_position, BS)));
		if (den_distance < item_distance && den_distance < node_distance)
			return false;
	}
	if (food && item_distance <= node_distance) {
		if (item_distance <= 1.3f * BS)
			return false;
		if (!m_env || m_env->getActiveObject(food->getId()) != food ||
				!canEatItemAt(food->getBasePosition()))
			return false;
		cancelHunt(false, "den_food_return");
		m_food_object_id = food->getId();
		m_food_object_guid = food->getGUID();
		m_food_target = food->getBasePosition();
		m_has_food_target = true;
		m_current_goal = "food";
		moveToward(m_food_target, false);
		if (!m_path_deferred && (m_last_decision_failure == "no_path" ||
										m_last_decision_failure == "path_obstructed" ||
										m_last_decision_failure == "unsafe_ground" ||
										m_last_decision_failure == "unsafe_water"))
			rememberFailedFood(m_food_object_guid, m_food_target);
		return true;
	}
	if (!has_node_food || node_distance <= 1.5f * BS)
		return false;
	cancelHunt(false, "food_target");
	m_food_node_target = node_food_position;
	m_has_food_node_target = true;
	m_current_goal = "food";
	moveToward(intToFloat(node_food_position, BS), false);
	if (!m_path_deferred && m_path_failed)
		rememberFailedFood("", intToFloat(node_food_position, BS));
	return true;
}

bool FmMobSAO::tickRoostTreeLeaf(const v3opos_t &pos, bool needs_food)
{
	if (!m_definition->roost_at_home || !m_has_home || needs_food)
		return false;

	const u32 time_of_day = m_env->getTimeOfDay() % 24000;
	u32 roost_start = static_cast<u32>(m_definition->roost_time_start);
	u32 roost_end = static_cast<u32>(m_definition->roost_time_end);
	const s32 roost_variation = static_cast<s32>(m_definition->roost_time_variation);
	if (roost_variation > 0) {
		const s32 offset = static_cast<s32>(hashGuid(getGUID()) %
											(static_cast<u32>(roost_variation) * 2 + 1)) -
						   roost_variation;
		auto shift_time = [offset](u32 time) {
			return static_cast<u32>((static_cast<s32>(time) + offset + 24000) % 24000);
		};
		roost_start = shift_time(roost_start);
		roost_end = shift_time(roost_end);
	}
	const bool roost_time =
			roost_start == roost_end ? false
			: roost_start < roost_end
					? time_of_day >= roost_start && time_of_day < roost_end
					: time_of_day >= roost_start || time_of_day < roost_end;
	if (!roost_time) {
		if (m_current_goal == "roost") {
			if (m_definition->roost_hanging) {
				v3f rotation = getRotation();
				rotation.X = 0.0f;
				setRotation(rotation);
			}
			m_path.clear();
			m_path_retry_timer = 0.0f;
		}
		m_has_roost_position = false;
		m_roost_retry_remaining = 0.0f;
		m_failed_roost_positions.clear();
		m_path_failed = false;
		return false;
	} else {
		const v3opos_t home = intToFloat(m_home_position, BS);
		const aabb3f &box = m_prop.collisionbox;
		const NodeDefManager *ndef = m_env->getGameDef()->ndef();
		auto safe_roost = [&](const v3opos_t &candidate) {
			if (!ndef || (!m_definition->roost_hanging && !hasGroundSupport(candidate)) ||
					isAvoidedAt(candidate) || isDangerousAt(candidate))
				return false;
			const v3pos_t min = oposToPos(
					candidate + v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS),
					BS);
			const v3pos_t max = oposToPos(
					candidate + v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS),
					BS);
			for (pos_t x = min.X; x <= max.X; ++x)
				for (pos_t y = min.Y; y <= max.Y; ++y)
					for (pos_t z = min.Z; z <= max.Z; ++z) {
						const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
						if (node.getContent() == CONTENT_IGNORE)
							return false;
						const ContentFeatures &features = ndef->get(node);
						if (features.walkable || features.liquid_type != LIQUID_NONE ||
								features.damage_per_second > 0 ||
								itemgroup_get(features.groups, "lava") > 0)
							return false;
					}
			if (m_definition->roost_hanging) {
				const v3pos_t ceiling_pos = oposToPos(
						candidate + v3opos_t(0.0f, box.MaxEdge.Y * BS + 0.02f * BS, 0.0f),
						BS);
				const MapNode ceiling = m_env->getMap().getNodeTry(ceiling_pos);
				if (ceiling.getContent() == CONTENT_IGNORE ||
						!ndef->get(ceiling).walkable)
					return false;
			}
			return !collision_check_intersection(m_env, m_env->getGameDef(),
					aabb3f(box.MinEdge * BS, box.MaxEdge * BS), oposToV3f(candidate),
					this, m_prop.collideWithObjects);
		};
		auto is_favorite_roost = [&](const v3opos_t &candidate) {
			if (!ndef)
				return false;
			const v3opos_t probe =
					m_definition->roost_hanging
							? candidate + v3opos_t(0.0f,
												  m_prop.collisionbox.MaxEdge.Y * BS +
														  0.02f * BS,
												  0.0f)
							: candidate - v3opos_t(0.0f, 0.02f * BS, 0.0f);
			const MapNode support = m_env->getMap().getNodeTry(oposToPos(probe, BS));
			if (support.getContent() == CONTENT_IGNORE)
				return false;
			const ContentFeatures &features = ndef->get(support);
			if (itemgroup_get(features.groups, "mob_roost") > 0)
				return true;
			const std::string &support_name = features.name;
			return std::find(m_definition->roost_nodes.begin(),
						   m_definition->roost_nodes.end(),
						   support_name) != m_definition->roost_nodes.end();
		};
		if (m_has_roost_position && !safe_roost(m_roost_position)) {
			if (m_definition->roost_hanging) {
				v3f rotation = getRotation();
				rotation.X = 0.0f;
				setRotation(rotation);
			}
			m_has_roost_position = false;
			m_path.clear();
			m_path_retry_timer = 0.0f;
			m_path_failed = false;
		}
		if (m_has_roost_position && m_current_goal == "roost" && m_path_failed) {
			const v3pos_t failed = oposToPos(m_roost_position, BS);
			if (std::find(m_failed_roost_positions.begin(),
						m_failed_roost_positions.end(),
						failed) == m_failed_roost_positions.end())
				m_failed_roost_positions.push_back(failed);
			m_has_roost_position = false;
			m_path.clear();
			m_path_retry_timer = 0.0f;
			m_path_failed = false;
		}
		if (!m_has_roost_position) {
			if (m_roost_retry_remaining > 0.0f) {
				v3f velocity = getVelocity();
				velocity.X = velocity.Y = velocity.Z = 0.0f;
				setVelocity(velocity);
				m_current_goal = "roost";
				return true;
			}
			float best_score = std::numeric_limits<float>::max();
			v3opos_t best_roost = home;
			for (pos_t dx = -2; dx <= 2; ++dx)
				for (pos_t dz = -2; dz <= 2; ++dz)
					for (pos_t dy = m_definition->roost_hanging ? -2 : 0; dy <= 2; ++dy) {
						const v3pos_t node_pos = m_home_position + v3pos_t(dx, dy, dz);
						if (std::find(m_failed_roost_positions.begin(),
									m_failed_roost_positions.end(),
									node_pos) != m_failed_roost_positions.end())
							continue;
						const v3opos_t candidate = intToFloat(node_pos, BS);
						if (!safe_roost(candidate))
							continue;
						const float distance =
								static_cast<float>(home.getDistanceFrom(candidate)) / BS;
						const float height = static_cast<float>(dy);
						const float favorite_bonus =
								is_favorite_roost(candidate) ? 16.0f : 0.0f;
						const float score =
								distance +
								std::abs(height -
										 (m_definition->roost_hanging ? -1.0f : 1.0f)) *
										0.75f -
								favorite_bonus;
						if (score < best_score) {
							best_score = score;
							best_roost = candidate;
						}
					}
			if (best_score == std::numeric_limits<float>::max()) {
				m_roost_retry_remaining = 30.0f;
				v3f velocity = getVelocity();
				velocity.X = velocity.Y = velocity.Z = 0.0f;
				setVelocity(velocity);
				m_current_goal = "roost";
				return true;
			}
			m_roost_position = best_roost;
			m_has_roost_position = true;
		}
		if (pos.getDistanceFrom(m_roost_position) <= 0.75f * BS) {
			v3f velocity = getVelocity();
			velocity.X = velocity.Y = velocity.Z = 0.0f;
			setVelocity(velocity);
			m_is_flying = false;
			if (m_definition->roost_hanging) {
				v3f rotation = getRotation();
				rotation.X = 180.0f;
				setRotation(rotation);
			}
			m_flight_timer = 0.0f;
			m_has_flight_landing = false;
			m_has_flight_waypoint = false;
			m_flight_route.clear();
			m_flight_route_index = 0;
			m_current_goal = "roost";
		} else {
			m_current_goal = "roost";
			moveToward(m_roost_position, false);
		}
		return true;
	}
	return true;
}
