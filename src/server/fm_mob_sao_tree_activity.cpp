// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"
#include "server/fm_mob_behavior_tree.h"

using namespace fm_mob_sao_detail;

bool FmMobSAO::tickFoodAndHuntTree(const v3opos_t &pos, bool needs_food,
		bool can_collect_food, bool hunt_time_open,
		const std::vector<ServerActiveObjectPtr> &nearby)
{
	const bool retaliating = !m_retaliation_target_guid.empty();
	if (needs_food || can_collect_food || retaliating || m_definition->defend_allies ||
			m_definition->assist_allies ||
			(m_definition->hunt_when_satiated && hunt_time_open)) {
		if (m_food_cooldown > 0.0f) {
			cancelHunt(false, "food_action");
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			if (usesWaterMovement())
				velocity.Y = 0.0f;
			setVelocity(velocity);
			m_current_goal = "eat_wait";
			return true;
		}
		float best_distance = std::numeric_limits<float>::max();
		ServerActiveObject *best_food =
				findBestFoodItem(pos, can_collect_food, &best_distance);

		v3pos_t node_food_pos;
		content_t node_food_content = CONTENT_IGNORE;
		const bool has_node_food = findNodeFood(&node_food_pos, &node_food_content);
		m_goal_evaluated[1] = true;
		m_goal_eligible[1] = best_food || has_node_food;
		m_goal_scores[1] = m_goal_eligible[1] ? 70.0f : 0.0f;
		m_goal_reasons[1] = m_goal_eligible[1] ? "food_available" : "no_food_available";
		if (m_food_route_waiting) {
			cancelHunt(false, "food_route_wait");
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			if (usesWaterMovement())
				velocity.Y = 0.0f;
			setVelocity(velocity);
			m_current_goal = "food_route_check";
			return true;
		}
		const float node_distance = has_node_food
											? static_cast<float>(pos.getDistanceFrom(
													  intToFloat(node_food_pos, BS)))
											: std::numeric_limits<float>::max();
		// Rat den cache retrieval is a species-specific tree condition. Resolve it
		// before the optional neural selector so a forage proposal cannot starve
		// the validated cache-return branch when the den is the nearest food source.
		if (tickDenCacheRetrieveTreeLeaf(pos, needs_food, best_distance, node_distance))
			return true;
		if (m_definition->behavior != "npc" && (best_food || has_node_food) &&
				updateBrainDecision(true, std::min(best_distance, node_distance),
						best_food, has_node_food, node_food_pos))
			return true;

		if (best_food && best_distance <= node_distance) {
			cancelHunt(false, "den_food_return");
			m_goal_scores[1] = 70.0f;
			ServerActiveObject *food = best_food;
			if (food && best_distance <= 1.3f * BS) {
				if (m_definition->food_handle_seconds > 0.0f) {
					const std::string food_guid = food->getGUID();
					const std::string key = "item:" + food_guid;
					if (!m_env->getMobEnvironment().reserveMobFood(key, getGUID(),
								m_definition->food_handle_seconds + 0.5f)) {
						m_last_decision_failure = "food_reserved";
						m_current_goal = "eat_wait";
						return true;
					}
					m_food_action_key = key;
					m_food_action_guid = food_guid;
					m_food_action_id = food->getId();
					m_food_action_pos = food->getBasePosition();
					m_food_action_is_node = false;
					m_food_action_collect = can_collect_food;
					m_food_action_node = MapNode(CONTENT_IGNORE);
					m_food_action_remaining = m_definition->food_handle_seconds;
					m_current_goal = can_collect_food ? "collect_food" : "eat";
					return true;
				}
				ItemStack consumed;
				bool empty = false;
				const u16 food_id = food->getId();
				const std::string food_guid = food->getGUID();
				const v3opos_t food_pos = food->getBasePosition();
				const bool protected_food = m_env->getScriptIface()->fm_mob_IsProtected(
						oposToPos(food_pos, BS));
				if (isGone() || m_env->getActiveObject(food_id) != food ||
						food->isGone() || food->getGUID() != food_guid ||
						food->getBasePosition() != food_pos || getBasePosition() != pos ||
						!canEatItemAt(food_pos))
					return true;
				if (protected_food || !interactionLineClear(food_pos, false)) {
					rememberFailedFood(food_guid, food_pos);
					m_last_decision_failure =
							protected_food ? "food_protected" : "food_obstructed";
					return true;
				}
				const std::uint64_t transfer_id =
						m_env->getMobEnvironment().prepareMobFoodTransferPair(this, food);
				if (!transfer_id) {
					m_last_decision_failure = "food_transfer_prepare_failed";
					return true;
				}
				bool native_item_handled = false;
				bool took_food = takeNativeFoodItem(
						food_id, &consumed, &empty, &native_item_handled, true);
				if (!native_item_handled)
					took_food = m_env->getScriptIface()->fm_mob_TakeFood(
							m_id, food_id, &consumed, &empty, true);
				if (took_food) {
					if (empty) {
						ServerActiveObject *current = m_env->getActiveObject(food_id);
						if (current && current->getGUID() == food_guid)
							current->markForRemoval();
					}
					if (can_collect_food && !isGone()) {
						m_carried_food = consumed;
						m_current_goal = "return_den";
						if (!m_env->getMobEnvironment().finishMobFoodTransferPair(
									transfer_id, this, food)) {
							warningstream
									<< "[fm_mob] food pickup commit failed; prepared transfer will roll back species="
									<< m_init_name << " guid=" << getGUID() << std::endl;
							return true;
						}
						continueCarriedFood();
					} else if (!isGone()) {
						startEating(consumed.name, {}, false);
						m_current_goal = "eat";
						if (m_env->getMobEnvironment().finishMobFoodTransferPair(
									transfer_id, this, food)) {
							if (!isGone() && m_instance_callbacks.has_on_eat_callback)
								m_env->getScriptIface()->fm_mob_Ate(m_id, consumed.name);
						} else {
							warningstream
									<< "[fm_mob] food consumption commit failed; prepared transfer will roll back species="
									<< m_init_name << " guid=" << getGUID() << std::endl;
							return true;
						}
					}
				} else {
					if (!m_env->getMobEnvironment().abortMobFoodTransferPair(
								transfer_id, this, food_guid))
						warningstream
								<< "[fm_mob] rejected food pickup remains pending transfer="
								<< transfer_id << " species=" << m_init_name
								<< " guid=" << getGUID() << std::endl;
					warningstream
							<< "[fm_mob] prepared food pickup did not commit species="
							<< m_init_name << " guid=" << getGUID() << std::endl;
					m_last_decision_failure = "food_changed_or_unavailable";
				}
				if (!can_collect_food)
					m_current_goal = "eat";
				return true;
			}
			if (food) {
				m_food_object_id = food->getId();
				m_food_object_guid = food->getGUID();
				m_food_target = food->getBasePosition();
				m_has_food_target = true;
				m_current_goal = "food";
				moveToward(m_food_target, false);
				if (!m_path_deferred &&
						(m_last_decision_failure == "no_path" ||
								m_last_decision_failure == "path_obstructed" ||
								m_last_decision_failure == "unsafe_ground" ||
								m_last_decision_failure == "unsafe_water")) {
					rememberFailedFood(m_food_object_guid, m_food_target);
				}
				return true;
			}
		}
		if (tickNodeForageTreeLeaf(node_food_pos, has_node_food, node_distance))
			return true;

		if (retaliating && (m_hunt_target_id != m_retaliation_target_id ||
								   m_hunt_target_guid != m_retaliation_target_guid))
			cancelHunt(false, "food_node");
		if (tickHuntSelectionTreeLeaf(pos, needs_food, hunt_time_open, retaliating))
			return true;

		if (!needs_food && !retaliating && !m_definition->hunt_when_satiated)
			cancelHunt(false, "retaliation_target_changed");
	}
	return false;
}

bool FmMobSAO::tickHuntSelectionTreeLeaf(
		const v3opos_t &position, bool needs_food, bool hunt_time_open, bool retaliating)
{
	const float pursuit_radius = std::max(m_definition->hunt_radius,
			std::max(m_definition->defend_allies ? m_definition->defend_radius : 0.0f,
					m_definition->assist_allies ? m_definition->assist_radius : 0.0f));
	if (!hunt_time_open || pursuit_radius <= 0.0f || m_definition->hunt_damage <= 0.0f ||
			(m_definition->hunt_species.empty() &&
					m_definition->hunt_lua_entities.empty() &&
					m_definition->hunt_factions.empty() &&
					m_definition->hunt_groups.empty() &&
					m_definition->hunt_lua_groups.empty() &&
					!m_definition->hunt_players && !m_definition->defend_allies &&
					!m_definition->assist_allies))
		return false;
	auto &candidates = collectHuntCandidates(position, retaliating);
	considerHuntPrioritySwitch(candidates, retaliating);
	const HuntTargetSelection selection =
			validateHuntCandidates(candidates, position, retaliating);
	if (selection.aborted)
		return true;
	return tickSelectedHuntTargetTreeLeaf(selection.prey, selection.distance, candidates,
			position, needs_food, retaliating);
}

bool FmMobSAO::tickSelectedHuntTargetTreeLeaf(ServerActiveObject *prey, float distance,
		const std::vector<PreyCandidate> &candidates, const v3opos_t &position,
		bool needs_food, bool retaliating)
{
	const v3opos_t &pos = position;
	const float nearest = distance;
	if (prey) {
		const u16 prey_id = prey->getId();
		const std::string prey_guid = prey->getGUID();
		bool neural_hunt_selected = false;
		if (m_definition->brain_schema == "fmb2" &&
				updateBrainDecisionV2(false, 0.0f, nullptr, false, v3pos_t{}, prey,
						&neural_hunt_selected) &&
				!neural_hunt_selected)
			return true;
		if (m_definition->brain_schema == "fmb3" &&
				updateBrainDecisionV3(false, 0.0f, nullptr, false, v3pos_t{}, prey,
						&neural_hunt_selected) &&
				!neural_hunt_selected)
			return true;
		const v3opos_t prey_pos = prey->getBasePosition();
		bool hunt_started = false;
		if (!m_hunt_target_id) {
			m_hunt_target_last_position_valid = false;
			m_hunt_target_was_player = false;
			m_has_last_prey_memory = false;
			m_hunt_target_id = prey_id;
			if (++m_hunt_trace_sequence == 0)
				++m_hunt_trace_sequence;
			m_hunt_origin = pos;
			m_hunt_remaining = m_definition->hunt_duration;
			m_hunt_warning_remaining = m_definition->hunt_warning_seconds;
			m_hunt_withdraw_remaining = 0.0f;
			hunt_started = true;
		}
		m_hunt_target_guid = prey_guid;
		m_hunt_target_last_position = oposToPos(prey_pos, BS);
		m_hunt_target_last_position_valid = true;
		m_hunt_target_was_player = prey->getType() == ACTIVEOBJECT_TYPE_PLAYER;
		const bool defending_ally = std::any_of(
				candidates.begin(), candidates.end(), [&](const PreyCandidate &entry) {
					return entry.object == prey && entry.defending_ally;
				});
		const bool defending_ally_alarm = std::any_of(
				candidates.begin(), candidates.end(), [&](const PreyCandidate &entry) {
					return entry.object == prey && entry.ally_alarm;
				});
		const auto selected_candidate = std::find_if(candidates.begin(), candidates.end(),
				[&](const PreyCandidate &entry) { return entry.object == prey; });
		if (hunt_started && isLogSelected(FmMobTraceFamily::Combat) && tracestream) {
			const char *target_type =
					prey->getType() == ACTIVEOBJECT_TYPE_PLAYER		 ? "player"
					: prey->getType() == ACTIVEOBJECT_TYPE_LUAENTITY ? "lua_mob"
																	 : "native_mob";
			tracestream << "[fm_mob] event=hunt_target_acquired species=" << m_init_name
						<< " id=" << m_id << " hunt_seq=" << m_hunt_trace_sequence
						<< " target_id=" << prey_id << " target_type=" << target_type
						<< " assist_ally="
						<< (selected_candidate != candidates.end() &&
												   selected_candidate->assisting_ally
										   ? 1
										   : 0)
						<< " defend_ally=" << (defending_ally ? 1 : 0)
						<< " defend_ally_alarm=" << (defending_ally_alarm ? 1 : 0)
						<< " selector_priority="
						<< (selected_candidate != candidates.end()
										   ? selected_candidate->relationship_priority
										   : 0)
						<< " warning_seconds=" << m_definition->hunt_warning_seconds
						<< std::endl;
		}
		if (m_hunt_warning_remaining > 0.0f) {
			m_current_goal = "hunt_warning";
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			setVelocity(velocity);
			if (hunt_started) {
				if (!m_definition->hunt_warning_sound.empty())
					playDefinitionSound(m_definition->hunt_warning_sound,
							m_definition->hunt_warning_sound_gain,
							m_definition->hunt_warning_sound_distance, pos);
				if (m_instance_callbacks.has_hunt_warning_callback)
					m_env->getScriptIface()->fm_mob_HuntWarning(m_id, prey);
				if (isGone() || getBasePosition() != pos)
					return true;
				if (m_hunt_target_id != prey_id || m_hunt_target_guid != prey_guid ||
						m_env->getActiveObject(prey_id) != prey || prey->isGone() ||
						prey->getGUID() != prey_guid) {
					cancelHunt(false, "warning_callback_changed_target");
					return true;
				}
			}
			return true;
		}
		if (tickHuntPursuitTreeLeaf(prey, prey_pos, nearest))
			return true;
		if (nearest <= m_definition->hunt_reach * BS) {
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			setVelocity(velocity);
			if (m_hunt_cooldown <= 0.0f && isWithinHuntTime() &&
					interactionLineClear(prey_pos, false)) {
				ToolCapabilities bite;
				bite.damageGroups["fleshy"] =
						static_cast<s16>(std::ceil(m_definition->hunt_damage));
				v3f direction = oposToV3f(prey_pos - getBasePosition());
				if (direction.getLengthSQ() > 0.0f)
					direction.normalize();
				m_hunt_cooldown = m_definition->hunt_interval;
				m_attack_animation_remaining = m_definition->animation_attack_duration;
				const u16 hp_before = prey->getHP();
				prey->punch(direction, bite, this, m_definition->hunt_interval);
				if (isLogSelected(FmMobTraceFamily::Combat) && tracestream)
					tracestream
							<< "[fm_mob] event=hunt_bite_result species=" << m_init_name
							<< " id=" << m_id << " hunt_seq=" << m_hunt_trace_sequence
							<< " target_id=" << prey_id << " hp_before=" << hp_before
							<< " hp_after=" << prey->getHP() << std::endl;
				if (m_definition->hunt_withdraw_seconds > 0.0f) {
					m_hunt_withdraw_from = prey_pos;
					m_hunt_withdraw_remaining = m_definition->hunt_withdraw_seconds;
					cancelHunt(true, "strike_and_retreat");
					m_current_goal = "hunt_withdraw";
					moveToward(m_hunt_withdraw_from, true);
					return true;
				}
			}
			return true;
		}
	}
	if (tickPreyMemoryTreeLeaf(pos, needs_food, retaliating))
		return true;
	if (prey)
		return true;
	m_last_decision_failure = retaliating ? "attacker_unavailable" : "no_food_available";
	return false;
}

void FmMobSAO::refreshPerceptionTreeNode(
		const v3opos_t &position, float active_flee_radius)
{
	const float sense_radius =
			std::max({m_definition->sensing_radius, active_flee_radius,
					m_definition->avoid_flee_radius,
					m_definition->attacker_memory_flee
							? m_definition->attacker_memory_radius
							: 0.0f,
					m_definition->food_radius, m_definition->hunt_radius,
					m_definition->defend_allies ? m_definition->defend_radius : 0.0f,
					m_definition->avoid_radius, m_definition->parent_follow_distance,
					m_definition->follow_radius,
					getHerdStrength() > 0.0f ? m_definition->herd_radius
					: m_definition->reproduction.enabled
							? m_definition->reproduction.radius
							: 0.0f}) *
			BS;
	const bool refresh_perception =
			!m_perception_snapshot_valid || m_perception_timer >= m_perception_interval;
	if (refresh_perception) {
		m_env->getMobEnvironment().getMobPerceptionObjects(position, sense_radius,
				FM_MOB_MAX_PERCEPTION_CANDIDATES, &m_nearby_objects);
		m_perception_snapshot_valid = true;
		m_perception_timer = 0.0f;
	}
	if (m_definition->hazard_avoid_radius <= 0.0f ||
			m_definition->hazard_avoid_cost <= 0.0f) {
		m_nearby_hazards.clear();
		m_hazard_snapshot_valid = true;
	} else if (!m_hazard_snapshot_valid ||
			   m_hazard_snapshot_timer >= FM_MOB_HAZARD_SNAPSHOT_INTERVAL) {
		refreshHazardSnapshot(position);
		m_hazard_snapshot_timer = 0.0f;
	}
	m_nearby_objects.erase(
			std::remove_if(m_nearby_objects.begin(), m_nearby_objects.end(),
					[&](const ServerActiveObjectPtr &object) {
						if (!object || object.get() == this || object->isGone() ||
								object->getBasePosition().getDistanceFrom(position) >
										sense_radius)
							return true;
						return m_env->getActiveObject(object->getId()) != object.get();
					}),
			m_nearby_objects.end());
}

void FmMobSAO::prepareDecisionTreeNode()
{
	m_last_decision_failure.clear();
	if (!m_retaliation_target_guid.empty()) {
		auto *attacker = m_env->getActiveObject(m_retaliation_target_id);
		if (!attacker || attacker->isGone() || attacker->getHP() == 0 ||
				attacker->getGUID() != m_retaliation_target_guid) {
			if (m_hunt_target_id == m_retaliation_target_id &&
					m_hunt_target_guid == m_retaliation_target_guid)
				cancelHunt(false, "retaliation_target_missing");
			clearRetaliation();
		}
	}
	m_goal_scores.fill(0.0f);
	m_goal_evaluated.fill(false);
	m_goal_eligible.fill(false);
	m_goal_reasons.fill("not_reached");
	m_has_food_target = false;
	m_has_food_node_target = false;
	m_food_object_id = 0;
	m_food_object_guid.clear();
}

void FmMobSAO::tickWildlifeDecisionTreeNode()
{
	if (tickWaterEmergencyTreeLeaf())
		return;
	prepareDecisionTreeNode();
	const v3opos_t position = getBasePosition();
	const float caution = std::clamp(
			fm_mob_genome::expression(m_genome, FmMobGenomeTrait::Caution) / 1000.0f,
			-0.5f, 0.5f);
	const float cautious_flee_radius = m_definition->flee_radius * (1.0f + caution);
	const float active_flee_radius =
			m_flee_active && m_definition->flee_exit_radius > 0.0f
					? std::max(cautious_flee_radius, m_definition->flee_exit_radius)
					: cautious_flee_radius;
	refreshPerceptionTreeNode(position, active_flee_radius);
	const auto &nearby = m_nearby_objects;
	updateRatDen();
	updateRatDenFoodCount();

	const ThreatSelection threat_selection =
			selectThreatTreeNode(nearby, position, active_flee_radius);
	if (m_has_threat) {
		tickThreatResponseTreeNode(position, threat_selection);
		return;
	}
	m_has_threat = false;
	m_threat_object_id = 0;
	m_threat_object_guid.clear();
	if (fm_mob_behavior_tree::tick_priority_selector(
				[&] { return tickThermalSafetyTreeLeaf(position); },
				[&] {
					if (m_definition->return_home_at_hunt_end && !isWithinHuntTime())
						m_hunt_withdraw_remaining = 0.0f;
					return tickHuntWithdrawTreeLeaf();
				},
				[&] { return tickWaterNavigationTreeLeaf(position); },
				[&] { return continueFoodAction(0.0f); }))
		return;
	tickWildlifeActivityTreeNode(position, nearby);
}

bool FmMobSAO::tickSpeciesActivityTreeNode(const v3opos_t &position, bool needs_food,
		bool can_collect_food, bool activity_time_open)
{
	return fm_mob_behavior_tree::tick_priority_selector(
			[&] {
				return tickSpeciesRestTreeLeaf(
						position, needs_food, can_collect_food, activity_time_open);
			},
			[&] {
				if (m_definition->roost_hanging && needs_food &&
						m_current_goal == "roost") {
					v3f rotation = getRotation();
					rotation.X = 0.0f;
					setRotation(rotation);
				}
				return tickRoostTreeLeaf(position, needs_food);
			},
			[&] {
				if (m_definition->behavior != "bird" || !m_has_home ||
						m_definition->home_radius <= 0.0f ||
						position.getDistanceFrom(intToFloat(m_home_position, BS)) <=
								m_definition->home_radius * BS)
					return false;
				tickReturnHomeTreeLeaf("return_home", m_definition->home_radius);
				return true;
			},
			[&] { return tickTaskMovementTreeLeaf(position); },
			[&] {
				if (m_hunt_target_id != 0 && m_definition->hunt_recovery_seconds > 0.0f &&
						m_prop.hp_max > 0 &&
						static_cast<float>(getHP()) / m_prop.hp_max <=
								m_definition->hunt_recovery_below_hp) {
					m_hunt_recovery_remaining = std::max(m_hunt_recovery_remaining,
							m_definition->hunt_recovery_seconds);
					m_has_hunt_recovery_position = false;
					cancelHunt(true, "injury");
				}
				if (m_definition->return_home_at_hunt_end && !isWithinHuntTime()) {
					m_hunt_recovery_remaining = 0.0f;
					m_has_hunt_recovery_position = false;
				}
				return tickHuntRecoveryTreeLeaf(position);
			});
}

void FmMobSAO::tickWildlifeActivityTreeNode(
		const v3opos_t &position, const std::vector<ServerActiveObjectPtr> &nearby)
{
	const bool needs_food = evaluateFoodNeedTreeNode();
	if (continueCarriedFood())
		return;
	const ActivityNeeds activity_needs = evaluateActivityNeedsTreeNode(needs_food);
	if (tickSpeciesActivityTreeNode(position, needs_food, activity_needs.can_collect_food,
				activity_needs.activity_time_open))
		return;

	const bool hunt_time_open = isWithinHuntTime();
	if (!hunt_time_open) {
		cancelHunt(false, "hunt_window_closed");
		clearRetaliation();
	}
	if (tickFoodAndHuntTree(position, needs_food, activity_needs.can_collect_food,
				hunt_time_open, nearby))
		return;

	tickLatePriorityTreeNode(position, hunt_time_open, nearby);
}

void FmMobSAO::tickLatePriorityTreeNode(const v3opos_t &position, bool hunt_time_open,
		const std::vector<ServerActiveObjectPtr> &nearby)
{
	m_has_food_node_target = false;
	fm_mob_behavior_tree::tick_priority_selector(
			[&] { return tickMandatoryHomeTreeLeaf(position, hunt_time_open); },
			[&] { return updateMating(nearby); },
			[&] { return tickParentFollowTreeLeaf(position); },
			[&] { return updateBrainDecision(); },
			[&] { return tickBehaviorTreeFallback(); });
}

bool FmMobSAO::evaluateFoodNeedTreeNode() const
{
	return (m_definition->hunger_max > 0.0f &&
				   m_hunger <
						   m_definition->hunger_max * m_definition->food_seek_fraction) ||
		   (m_definition->food_hp > 0.0f && getHP() < m_prop.hp_max) || needsStatFood();
}

FmMobSAO::ActivityNeeds FmMobSAO::evaluateActivityNeedsTreeNode(bool needs_food) const
{
	ActivityNeeds needs;
	needs.can_collect_food =
			m_definition->behavior == "rat" && !needs_food && m_home_is_den &&
			m_definition->den_cache_capacity > 0 && m_carried_food.empty() &&
			m_definition->hunger_max > 0.0f &&
			m_hunger >= m_definition->hunger_max * m_definition->den_collect_fraction &&
			m_retaliation_target_guid.empty() && m_hunt_target_id == 0 &&
			!m_definition->hunt_when_satiated &&
			m_den_cache_food_count < m_definition->den_cache_capacity;
	needs.activity_time_open = isWithinActivityTime();
	return needs;
}

void FmMobSAO::tickThreatResponseTreeNode(
		const v3opos_t &position, const ThreatSelection &selection)
{
	if (m_threat_object_id != 0 && m_definition->alarm_radius > 0.0f &&
			m_alarm_cooldown <= 0.0f &&
			!publishAlarm(position, m_nearest_threat, m_threat_object_guid))
		return;
	cancelMating();
	if (m_task_movement_status == "moving" || m_task_movement_status == "arrived")
		m_task_movement_status = "interrupted";
	cancelHunt(false, "threat_flee");
	cancelFoodAction("flee_interrupted");
	m_goal_scores[0] = 100.0f;
	m_current_goal = selection.alarm ? "alarm_flee" : "flee";
	const ThreatRouteSelection route = selectThreatRouteTreeNode(position);
	tickThreatFleeTreeLeaf(route.water_refuge_found, route.water_refuge,
			route.den_escape_found, route.den_escape_target, route.cover_route_found,
			route.cover_direction, position, selection.relation, route.den_validated,
			route.den_is_safer);
}
