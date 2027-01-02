// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"
#include "server/fm_mob_behavior_tree.h"

using namespace fm_mob_sao_detail;

bool FmMobSAO::tickWaterEmergencyTreeLeaf()
{
	if (!m_seeking_air && !m_seeking_water)
		return false;
	cancelFoodAction(m_seeking_water ? "water_rescue" : "breath_escape");
	cancelMating();
	if (m_task_movement_status == "moving") {
		m_task_movement_status = "interrupted";
		cancelTaskMovement();
		m_task_movement_status = "interrupted";
		m_breath_escape_search_remaining = 0.0f;
	}
	return true;
}

bool FmMobSAO::tickWaterNavigationTreeLeaf(const v3opos_t &position)
{
	return seekPreferredWaterDepth(position) || seekWater(position);
}

bool FmMobSAO::tickSpeciesRestTreeLeaf(const v3opos_t &pos, bool needs_food,
		bool can_collect_food, bool activity_time_open)
{
	const bool uses_heat_rest_cover =
			m_definition->home_rest_hot_above > 0.0f && m_definition->behavior != "rat";
	if (uses_heat_rest_cover && !m_heat_resting)
		m_has_heat_rest_position = false;
	if (uses_heat_rest_cover && m_heat_resting && m_has_heat_rest_position &&
			m_heat_rest_validate_remaining <= 0.0f) {
		m_heat_rest_validate_remaining =
				1.0f + static_cast<float>(nextRandom() % 1000) / 1000.0f;
		const v3opos_t shade = intToFloat(m_heat_rest_position, BS);
		v3f approach = oposToV3f(shade - pos);
		approach.Y = 0.0f;
		if (!isHeatRestCoverValid(shade) ||
				(pos.getDistanceFrom(shade) > 0.75f * BS && !canWalkToward(approach)))
			m_has_heat_rest_position = false;
	}
	if (uses_heat_rest_cover && m_heat_resting && !needs_food && !can_collect_food &&
			m_retaliation_target_guid.empty() && m_hunt_recovery_remaining <= 0.0f &&
			m_task_movement_status != "moving" && m_task_movement_status != "arrived") {
		if (!m_has_heat_rest_position && m_heat_rest_search_remaining <= 0.0f) {
			m_heat_rest_search_remaining =
					5.0f + static_cast<float>(nextRandom() % 3000) / 1000.0f;
			findHeatRestCover(pos);
		}
		if (m_has_heat_rest_position) {
			if (m_hunt_target_id != 0)
				cancelHunt(false, "heat_rest");
			const v3opos_t shade = intToFloat(m_heat_rest_position, BS);
			if (pos.getDistanceFrom(shade) > 0.75f * BS) {
				m_current_goal = "rest_in_shade_move";
				moveToward(shade, false);
				if (!m_path_deferred && m_path_failed)
					m_has_heat_rest_position = false;
			} else {
				m_current_goal = "rest_in_shade";
				m_path.clear();
				v3f velocity = getVelocity();
				velocity.X = velocity.Z = 0.0f;
				setVelocity(velocity);
			}
			return true;
		}
	}
	if (m_definition->behavior == "rat" && m_home_is_den &&
			(!activity_time_open || m_heat_resting) && !needs_food &&
			m_retaliation_target_guid.empty() && m_hunt_recovery_remaining <= 0.0f &&
			m_task_movement_status != "moving" && m_task_movement_status != "arrived") {
		const v3opos_t den = intToFloat(m_home_position, BS);
		if (pos.getDistanceFrom(den) > 0.75f * BS) {
			m_current_goal = "rest_at_den";
			moveToward(den, false);
		} else {
			m_current_goal = "rest_at_den";
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			setVelocity(velocity);
		}
		return true;
	}
	return false;
}

bool FmMobSAO::tickFollowTreeLeaf(const v3opos_t &pos, bool commit_movement)
{
	const auto &nearby = m_nearby_objects;
	if (m_definition->follow_radius > 0.0f &&
			(!m_definition->follow_species.empty() ||
					!m_definition->follow_factions.empty() ||
					!m_definition->follow_groups.empty() ||
					!m_definition->follow_lua_entities.empty() ||
					!m_definition->follow_lua_groups.empty() ||
					m_definition->follow_players)) {
		ServerActiveObject *follow_target = nullptr;
		float follow_distance = m_definition->follow_radius * BS;
		ServerActiveObject *retained_follow_target = nullptr;
		float retained_follow_distance = 0.0f;
		unsigned int examined = 0;
		unsigned int matched = 0;
		std::string target_relation;
		std::string retained_follow_relation;
		for (const auto &candidate : nearby) {
			ServerActiveObject *object = candidate.get();
			if (!object || object == this || object->isGone() || object->getHP() == 0 ||
					m_env->getActiveObject(object->getId()) != object)
				continue;
			if (++examined > 64)
				break;
			const v3opos_t object_pos = object->getBasePosition();
			bool selected = false;
			const char *relation = "none";
			if (auto *mob = dynamic_cast<FmMobSAO *>(object)) {
				if (std::binary_search(m_definition->follow_species.begin(),
							m_definition->follow_species.end(), mob->getName())) {
					selected = true;
					relation = "species";
				} else if (mobHasAnyGroup(
								   mob->getFaction(), m_definition->follow_factions)) {
					selected = true;
					relation = "faction";
				} else if (mobHasAnyGroup(
								   mob->getGroups(), m_definition->follow_groups)) {
					selected = true;
					relation = "group";
				}
			} else if (auto *entity = dynamic_cast<LuaEntitySAO *>(object);
					   entity && entity->getType() == ACTIVEOBJECT_TYPE_LUAENTITY &&
					   entity->getName() != "__builtin:item") {
				if (std::binary_search(m_definition->follow_lua_entities.begin(),
							m_definition->follow_lua_entities.end(), entity->getName())) {
					selected = true;
					relation = "lua_entity";
				} else if (!m_definition->follow_lua_groups.empty() &&
						   luaEntityHasAnyGroup(
								   entity, m_definition->follow_lua_groups)) {
					selected = true;
					relation = "lua_group";
				}
			} else if (object->getType() == ACTIVEOBJECT_TYPE_PLAYER &&
					   m_definition->follow_players) {
				selected = !m_instance_callbacks.has_can_follow_player_callback ||
						   m_env->getScriptIface()->fm_mob_CanFollowPlayer(m_id, object);
				if (selected)
					relation = m_instance_callbacks.has_can_follow_player_callback
									   ? "player_callback"
									   : "player";
			}
			if (isGone() || getBasePosition() != pos ||
					m_env->getActiveObject(m_id) != this)
				return commit_movement;
			if (!selected || object->isGone() || object->getHP() == 0 ||
					m_env->getActiveObject(object->getId()) != object ||
					object->getBasePosition() != object_pos)
				continue;
			const float distance = static_cast<float>(object_pos.getDistanceFrom(pos));
			if (std::isfinite(distance) && distance < m_definition->follow_radius * BS)
				++matched;
			if (object->getId() == m_follow_target_id &&
					object->getGUID() == m_follow_target_guid &&
					std::isfinite(distance) &&
					distance < m_definition->follow_radius * BS) {
				retained_follow_target = object;
				retained_follow_distance = distance;
				retained_follow_relation = relation;
			}
			if (std::isfinite(distance) && distance < follow_distance) {
				follow_target = object;
				follow_distance = distance;
				target_relation = relation;
			}
		}
		bool kept_follow_target = false;
		if (retained_follow_target &&
				(!follow_target ||
						(follow_target != retained_follow_target &&
								(m_follow_target_dwell_remaining > 0.0f ||
										follow_distance +
														m_definition->follow_switch_margin *
																BS >=
												retained_follow_distance)))) {
			follow_target = retained_follow_target;
			follow_distance = retained_follow_distance;
			target_relation = retained_follow_relation;
			kept_follow_target = true;
		}
		if (follow_target) {
			const u16 target_id = follow_target->getId();
			const std::string target_guid = follow_target->getGUID();
			m_follow_target_distance = follow_distance;
			if (target_id != m_follow_target_id || target_guid != m_follow_target_guid) {
				m_follow_target_id = target_id;
				m_follow_target_guid = target_guid;
				m_follow_target_dwell_remaining =
						m_definition->follow_target_dwell_seconds;
			}
		} else {
			m_follow_target_id = 0;
			m_follow_target_guid.clear();
			m_follow_target_distance = 0.0f;
			m_follow_target_dwell_remaining = 0.0f;
		}
		if (isLogSelected(FmMobTraceFamily::Decision) && tracestream &&
				m_relationship_trace_elapsed >= 4.0f) {
			m_relationship_trace_elapsed = 0.0f;
			tracestream << "[fm_mob] event=follow_selection species=" << m_init_name
						<< " guid=" << getGUID() << " id=" << m_id
						<< " examined=" << examined << " matched=" << matched;
			if (follow_target) {
				const v3pos_t target_pos =
						oposToPos(follow_target->getBasePosition(), BS);
				tracestream << " result=selected relation=" << target_relation
							<< " target_type=" << follow_target->getType()
							<< " distance_nodes=" << follow_distance / BS
							<< " retained=" << (kept_follow_target ? 1 : 0)
							<< " switch_margin_nodes="
							<< m_definition->follow_switch_margin
							<< " pos_nodes=" << target_pos.X << ',' << target_pos.Y << ','
							<< target_pos.Z;
			} else {
				tracestream << " result=none reason=no_eligible_target_within_radius";
			}
			tracestream << std::endl;
		}
		if (follow_target)
			return tickSelectedFollowTreeLeaf(
					pos, follow_target, m_follow_target_guid, commit_movement);
	}
	return false;
}

bool FmMobSAO::tickSelectedFollowTreeLeaf(const v3opos_t &pos, ServerActiveObject *target,
		std::string_view target_guid, bool commit_movement)
{
	if (!target || target->isGone() || target->getHP() == 0 || target_guid.empty() ||
			target->getGUID() != target_guid || !m_env ||
			m_env->getActiveObject(target->getId()) != target || isGone() ||
			getBasePosition() != pos || m_env->getActiveObject(m_id) != this)
		return false;
	const v3opos_t target_position = target->getBasePosition();
	const float distance = static_cast<float>(target_position.getDistanceFrom(pos));
	if (!std::isfinite(distance) || distance >= m_definition->follow_radius * BS ||
			distance <= m_definition->follow_distance * BS)
		return false;
	if (commit_movement) {
		m_follow_target_distance = distance;
		m_current_goal = "follow";
		moveToward(target_position, false);
	}
	return true;
}

bool FmMobSAO::tickHerdTreeLeaf(const v3opos_t &pos)
{
	const auto &nearby = m_nearby_objects;
	const float herd_strength = getHerdStrength();
	if (herd_strength > 0.0f && m_wander && m_walk_speed > 0.0f && !usesWaterMovement()) {
		const FmMobSAO *nearest = nullptr;
		float nearest_distance = m_definition->herd_radius * BS;
		double herd_center_x = 0.0;
		double herd_center_z = 0.0;
		unsigned int neighbors = 0;
		unsigned int examined = 0;
		for (const auto &candidate : nearby) {
			auto *other = dynamic_cast<FmMobSAO *>(candidate.get());
			if (!other || other == this || other->isGone() ||
					!isHerdCompatibleWith(*other) ||
					m_env->getActiveObject(other->getId()) != other)
				continue;
			if (++examined > 64)
				break;
			const v3opos_t other_position = other->getBasePosition();
			const float distance = static_cast<float>(
					std::hypot(other_position.X - pos.X, other_position.Z - pos.Z));
			const float vertical_distance = std::abs(other_position.Y - pos.Y);
			const float herd_radius = m_definition->herd_radius * BS;
			const float herd_vertical_radius = m_definition->herd_vertical_radius * BS;
			if (!std::isfinite(distance) || !std::isfinite(vertical_distance) ||
					distance >= herd_radius || vertical_distance >= herd_vertical_radius)
				continue;
			herd_center_x += other_position.X;
			herd_center_z += other_position.Z;
			++neighbors;
			if (distance < nearest_distance) {
				nearest = other;
				nearest_distance = distance;
			}
		}
		if (neighbors > 0) {
			herd_center_x /= neighbors;
			herd_center_z /= neighbors;
		}
		const float herd_spacing = getHerdSpacing();
		const float threshold =
				herd_spacing + (m_definition->herd_radius - herd_spacing) *
									   (1.0f - herd_strength) * 0.5f;
		const float stop_distance = m_current_goal == "herd"
											? std::max(herd_spacing, threshold - 0.5f)
											: threshold;
		const float separation_distance =
				herd_spacing * (m_current_goal == "herd_space" ? 1.0f : 0.75f);
		if (nearest && nearest_distance < separation_distance * BS) {
			m_current_goal = "herd_space";
			moveToward(nearest->getBasePosition(), false, 0.25f + 0.35f * herd_strength,
					true);
			return true;
		}
		const float center_distance =
				neighbors > 0 ? static_cast<float>(std::hypot(
										herd_center_x - pos.X, herd_center_z - pos.Z))
							  : 0.0f;
		if (neighbors > 0 && center_distance > stop_distance * BS) {
			m_current_goal = "herd";
			moveToward(v3opos_t(herd_center_x, pos.Y, herd_center_z), false,
					0.35f + 0.65f * herd_strength);
			return true;
		}
	}
	return false;
}

bool FmMobSAO::tickParentFollowTreeLeaf(const v3opos_t &pos)
{
	const auto &nearby = m_nearby_objects;
	// Offspring keep stable parent GUIDs in static data. Resolve only against
	// this bounded, active perception snapshot so unloaded parents are never
	// pursued through stale coordinates.
	if (m_definition->parent_follow_distance > 0.0f && !isAdultForMating()) {
		const FmMobSAO *parent = nullptr;
		float parent_distance = std::numeric_limits<float>::max();
		for (const auto &candidate : nearby) {
			auto *mob = dynamic_cast<FmMobSAO *>(candidate.get());
			if (!mob || mob == this || mob->isGone() || mob->getHP() == 0 ||
					mob->m_init_name != m_init_name ||
					(m_parent_guids[0] != mob->getGUID() &&
							m_parent_guids[1] != mob->getGUID()))
				continue;
			const float distance =
					static_cast<float>(mob->getBasePosition().getDistanceFrom(pos));
			if (distance < parent_distance) {
				parent = mob;
				parent_distance = distance;
			}
		}
		if (parent && parent_distance > m_definition->parent_follow_distance * BS) {
			m_current_goal = "parent_follow";
			moveToward(parent->getBasePosition(), false);
			return true;
		}
	}
	return false;
}

bool FmMobSAO::tickNodeForageTreeLeaf(
		const v3pos_t &node_food_pos, bool has_node_food, float node_distance)
{
	m_has_food_target = false;
	m_food_object_id = 0;
	if (!has_node_food)
		return false;
	cancelHunt(false, "food_target");
	m_goal_scores[1] = 70.0f;
	m_food_node_target = node_food_pos;
	m_has_food_node_target = true;
	if (node_distance <= 1.5f * BS) {
		const MapNode old_node = m_env->getMap().getNodeTry(node_food_pos);
		const std::string key = fm_mob_food_node_key(node_food_pos);
		if (!m_env->getMobEnvironment().reserveMobFood(key, getGUID(),
					std::max(0.0f, m_definition->food_handle_seconds) + 0.5f)) {
			m_last_decision_failure = "food_reserved";
			m_current_goal = "eat_wait";
			return true;
		}
		m_food_action_key = key;
		m_food_action_guid.clear();
		m_food_action_id = 0;
		m_food_action_pos = intToFloat(node_food_pos, BS);
		m_food_action_is_node = true;
		m_food_action_node = old_node;
		m_food_action_remaining = m_definition->food_handle_seconds;
		m_current_goal = "graze";
		if (m_food_action_remaining <= 0.0f)
			continueFoodAction(0.0f);
		return true;
	}
	m_current_goal = "food";
	moveToward(intToFloat(node_food_pos, BS), false);
	if (!m_path_deferred && m_path_failed)
		rememberFailedFood("", intToFloat(node_food_pos, BS));
	return true;
}

bool FmMobSAO::tickDenCacheRetrieveTreeLeaf(const v3opos_t &position, bool needs_food,
		float item_distance, float node_distance)
{
	if (!needs_food || m_definition->behavior != "rat" || !m_home_is_den ||
			m_den_cache_food_count <= 0)
		return false;
	const v3opos_t den = intToFloat(m_home_position, BS);
	const float den_distance = static_cast<float>(position.getDistanceFrom(den));
	if (den_distance >= item_distance || den_distance >= node_distance)
		return false;
	m_current_goal = "retrieve_cache";
	if (den_distance <= 1.5f * BS) {
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		setVelocity(velocity);
	} else {
		moveToward(den, false);
	}
	return true;
}

void FmMobSAO::collectHuntAllyCandidates(const v3opos_t &position)
{
	auto &ally_candidates = m_ally_candidate_scratch;
	ally_candidates.clear();
	auto &defendable_allies = m_defendable_ally_scratch;
	defendable_allies.clear();
	if (m_definition->defend_allies || m_definition->assist_allies) {
		for (const auto &nearby_ally_object : m_nearby_objects) {
			auto *ally = dynamic_cast<FmMobSAO *>(nearby_ally_object.get());
			if (!ally || ally == this || ally->isGone() || ally->getHP() == 0)
				continue;
			const std::string ally_faction = ally->getFaction();
			const bool is_ally =
					(!m_faction.empty() && ally_faction == m_faction) ||
					mobHasAnyGroup(ally_faction, m_definition->ally_factions);
			if (!is_ally ||
					(!m_definition->defend_allies && !ally->hasActiveHuntTarget()))
				continue;
			const float distance =
					static_cast<float>(ally->getBasePosition().getDistanceFrom(position));
			const float ally_radius = std::max(
					m_definition->defend_allies ? m_definition->defend_radius : 0.0f,
					m_definition->assist_allies ? m_definition->assist_radius : 0.0f);
			if (distance <= ally_radius * BS)
				ally_candidates.push_back({ally, distance, ally->hasActiveHuntTarget()});
		}
	}
	std::sort(ally_candidates.begin(), ally_candidates.end(),
			[](const AllyCandidate &a, const AllyCandidate &b) {
				if (a.hunting != b.hunting)
					return a.hunting;
				return a.distance == b.distance ? a.mob->getId() < b.mob->getId()
												: a.distance < b.distance;
			});
	if (ally_candidates.size() > 16)
		ally_candidates.resize(16);
	for (const AllyCandidate &ally : ally_candidates)
		defendable_allies.push_back(ally.mob);
}

std::vector<FmMobSAO::PreyCandidate> &FmMobSAO::collectHuntCandidates(
		const v3opos_t &position, bool retaliating)
{
	auto &candidates = m_prey_candidate_scratch;
	candidates.clear();
	std::vector<FmMobAlarmEvent> ally_alarm_events;
	if (m_definition->defend_allies && m_definition->defend_radius > 0.0f &&
			!m_ally_alarm_factions.empty()) {
		m_env->getMobEnvironment().getMobAlarms(position,
				m_definition->defend_radius * BS, m_definition->alarm_threshold, {},
				m_ally_alarm_factions, {}, 0.0f, 0.0f, &ally_alarm_events);
	}
	collectHuntAllyCandidates(position);
	std::size_t defense_candidates_examined = 0;
	std::size_t assist_candidates_examined = 0;
	for (const auto &object : m_nearby_objects) {
		auto *candidate = object.get();
		if (!candidate || candidate == this || candidate->isGone() ||
				candidate->getHP() == 0 ||
				(retaliating &&
						(candidate->getId() != m_retaliation_target_id ||
								candidate->getGUID() != m_retaliation_target_guid)))
			continue;
		const auto type = candidate->getType();
		bool permitted = false;
		unsigned int relationship_priority = 0;
		if (type == ACTIVEOBJECT_TYPE_PLAYER) {
			permitted = m_definition->hunt_players;
			relationship_priority = permitted ? 3 : 0;
		} else if (type == ACTIVEOBJECT_TYPE_FM_MOB) {
			auto *mob = dynamic_cast<FmMobSAO *>(candidate);
			if (!mob || (!mob->getFaction().empty() &&
								(mob->getFaction() == m_faction ||
										mobHasAnyGroup(mob->getFaction(),
												m_definition->ally_factions))))
				continue;
			const bool exact_species =
					std::binary_search(m_definition->hunt_species.begin(),
							m_definition->hunt_species.end(), mob->getName());
			const bool faction_match =
					mobHasAnyGroup(mob->getFaction(), m_definition->hunt_factions);
			const bool group_match =
					mobHasAnyGroup(mob->getGroups(), m_definition->hunt_groups);
			permitted = exact_species || faction_match || group_match;
			relationship_priority = exact_species	? 3
									: faction_match ? 2
									: group_match	? 1
													: 0;
		} else if (type == ACTIVEOBJECT_TYPE_LUAENTITY) {
			auto *entity = dynamic_cast<LuaEntitySAO *>(candidate);
			if (!entity || entity->getName() == "__builtin:item")
				continue;
			const bool exact_entity =
					std::binary_search(m_definition->hunt_lua_entities.begin(),
							m_definition->hunt_lua_entities.end(), entity->getName());
			const bool group_match =
					!m_definition->hunt_lua_groups.empty() &&
					luaEntityHasAnyGroup(entity, m_definition->hunt_lua_groups);
			permitted = exact_entity || group_match;
			relationship_priority = exact_entity ? 3 : group_match ? 1 : 0;
		} else {
			continue;
		}
		const float distance = static_cast<float>(
				candidate->getBasePosition().getDistanceFrom(position));
		bool defending_ally = false;
		bool assisting_ally = false;
		bool defended_by_alarm = false;
		if (m_definition->defend_allies && !m_defendable_ally_scratch.empty() &&
				distance <= m_definition->defend_radius * BS &&
				defense_candidates_examined < 64) {
			++defense_candidates_examined;
			for (auto *ally : m_defendable_ally_scratch) {
				if (ally->isGone() || ally->getHP() == 0 ||
						m_env->getActiveObject(ally->getId()) != ally ||
						ally->getBasePosition().getDistanceFrom(position) >
								m_definition->defend_radius * BS ||
						ally->getBasePosition().getDistanceFrom(
								candidate->getBasePosition()) >
								m_definition->defend_radius * BS)
					continue;
				if (ally->rememberedAttackerSeverity(candidate) > 0.0f) {
					defending_ally = true;
					break;
				}
			}
		}
		if (!defending_ally && !ally_alarm_events.empty() &&
				distance <= m_definition->defend_radius * BS &&
				defense_candidates_examined < 64) {
			++defense_candidates_examined;
			const v3opos_t candidate_position = candidate->getBasePosition();
			for (const auto &alarm : ally_alarm_events) {
				if (alarm.source_guid == getGUID() || alarm.footstep ||
						alarm.remaining <= 0.0f || alarm.threat_guid.empty())
					continue;
				if (candidate->getGUID() == alarm.threat_guid &&
						candidate_position.getDistanceFrom(alarm.threat_position) <=
								2.0f * BS) {
					defending_ally = true;
					defended_by_alarm = true;
					break;
				}
			}
		}
		if (permitted && m_definition->assist_allies &&
				distance <= m_definition->assist_radius * BS) {
			if (assist_candidates_examined < 64) {
				++assist_candidates_examined;
				const std::string candidate_guid = candidate->getGUID();
				for (const AllyCandidate &ally : m_ally_candidate_scratch) {
					if (!ally.hunting || ally.mob->isGone() || ally.mob->getHP() == 0 ||
							m_env->getActiveObject(ally.mob->getId()) != ally.mob ||
							ally.mob->getBasePosition().getDistanceFrom(
									candidate->getBasePosition()) >
									m_definition->assist_radius * BS)
						continue;
					if (ally.mob->isHuntingTarget(candidate->getId(), candidate_guid)) {
						assisting_ally = true;
						break;
					}
				}
			}
		}
		if ((permitted && distance <= m_definition->hunt_radius * BS) ||
				(assisting_ally && distance <= m_definition->assist_radius * BS) ||
				(defending_ally &&
						(candidate->getType() == ACTIVEOBJECT_TYPE_FM_MOB ||
								(candidate->getType() == ACTIVEOBJECT_TYPE_PLAYER &&
										m_definition->hunt_players &&
										g_settings->getBool("enable_pvp")) ||
								(candidate->getType() == ACTIVEOBJECT_TYPE_LUAENTITY &&
										permitted)) &&
						distance <= m_definition->defend_radius * BS))
			candidates.push_back({candidate, distance,
					m_definition->attacker_memory_seconds > 0.0f
							? rememberedAttackerSeverity(candidate)
							: 0.0f,
					defending_ally, assisting_ally, defended_by_alarm,
					relationship_priority});
	}
	std::sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
		if (a.defending_ally != b.defending_ally)
			return a.defending_ally;
		if (a.assisting_ally != b.assisting_ally)
			return a.assisting_ally;
		if (a.attacker_severity != b.attacker_severity)
			return a.attacker_severity > b.attacker_severity;
		if (a.relationship_priority != b.relationship_priority)
			return a.relationship_priority > b.relationship_priority;
		return a.distance == b.distance ? a.object->getId() < b.object->getId()
										: a.distance < b.distance;
	});
	return candidates;
}

void FmMobSAO::considerHuntPrioritySwitch(
		const std::vector<PreyCandidate> &candidates, bool retaliating)
{
	if (retaliating || !m_hunt_target_id || candidates.empty())
		return;
	const auto current = std::find_if(
			candidates.begin(), candidates.end(), [&](const PreyCandidate &entry) {
				return entry.object->getId() == m_hunt_target_id &&
					   entry.object->getGUID() == m_hunt_target_guid;
			});
	if (current == candidates.end() || current == candidates.begin())
		return;
	const PreyCandidate &best = candidates.front();
	const bool best_has_higher_priority =
			best.defending_ally != current->defending_ally	 ? best.defending_ally
			: best.assisting_ally != current->assisting_ally ? best.assisting_ally
			: best.attacker_severity != current->attacker_severity
					? best.attacker_severity > current->attacker_severity
					: best.relationship_priority > current->relationship_priority;
	if (best_has_higher_priority)
		cancelHunt(false, "higher_priority_relationship");
}

FmMobSAO::HuntTargetSelection FmMobSAO::validateHuntCandidates(
		const std::vector<PreyCandidate> &candidates, const v3opos_t &position,
		bool retaliating)
{
	HuntTargetSelection selection;
	const float hunt_territory_world_radius = m_definition->hunt_territory_radius * BS;
	const v3opos_t hunt_territory_center =
			m_has_home ? intToFloat(m_home_position, BS) : v3opos_t();
	ServerActiveObject *prey = nullptr;
	float nearest = 0.0f;
	// Keep a valid current pursuit; if it becomes invalid, release it and
	// consider other candidates in the same decision.
	bool current_target_outside_territory = false;
	bool hunter_cover_checked = false;
	bool hunter_has_cover = false;
	bool hunter_player_rule_checked = false;
	bool hunter_matches_player_rule = false;
	bool hunter_protection_checked = false;
	bool hunter_is_protected = true;
	for (unsigned int pass = 0; pass < 2 && !prey; ++pass) {
		const bool has_target = m_hunt_target_id != 0;
		std::size_t examined = 0;
		for (const auto &entry : candidates) {
			auto *candidate = entry.object;
			const u16 id = candidate->getId();
			if (candidate->isGone() || m_env->getActiveObject(id) != candidate)
				continue;
			const std::string guid = candidate->getGUID();
			if ((has_target && (id != m_hunt_target_id || guid != m_hunt_target_guid)) ||
					std::any_of(m_failed_hunts.begin(), m_failed_hunts.end(),
							[&](const auto &failure) { return failure.first == guid; }))
				continue;
			if (++examined > 64)
				break;
			const v3opos_t candidate_pos = candidate->getBasePosition();
			const bool outside_territory =
					hunt_territory_world_radius > 0.0f && m_has_home &&
					(position.getDistanceFrom(hunt_territory_center) >
									hunt_territory_world_radius ||
							candidate_pos.getDistanceFrom(hunt_territory_center) >
									hunt_territory_world_radius);
			if (outside_territory) {
				if (id == m_hunt_target_id && guid == m_hunt_target_guid)
					current_target_outside_territory = true;
				continue;
			}
			const bool land_player_target =
					candidate->getType() == ACTIVEOBJECT_TYPE_PLAYER &&
					m_definition->hunt_shore_pursuit;
			if (m_definition->swims && !canSwimAt(candidate_pos, m_prop.collisionbox) &&
					!land_player_target)
				continue;
			const float distance =
					static_cast<float>(candidate_pos.getDistanceFrom(position));
			const float target_radius = entry.defending_ally ? m_definition->defend_radius
															 : m_definition->hunt_radius;
			if (distance > target_radius * BS)
				continue;
			if (m_definition->hunt_cover_distance > 0.0f) {
				if (!hunter_cover_checked) {
					hunter_has_cover = hasHuntCoverAt(position);
					hunter_cover_checked = true;
				}
				if (!hunter_has_cover || !hasHuntCoverAt(candidate_pos))
					continue;
			}
			const bool existing_target =
					id == m_hunt_target_id && guid == m_hunt_target_guid;
			if (!existing_target &&
					(candidate->getType() == ACTIVEOBJECT_TYPE_PLAYER ||
							m_definition->hunt_requires_line_of_sight) &&
					!interactionLineClear(candidate_pos, false))
				continue;
			if (distance <= m_definition->hunt_reach * BS &&
					!interactionLineClear(candidate_pos, false))
				continue;
			const auto candidate_type = candidate->getType();
			bool hunter_policy_matches = true;
			if (candidate_type == ACTIVEOBJECT_TYPE_PLAYER &&
					m_definition->hunt_players &&
					m_definition->hunt_player_rule.enabled) {
				if (!hunter_player_rule_checked) {
					hunter_matches_player_rule = matchesHuntPlayerRule(position, false);
					hunter_player_rule_checked = true;
				}
				hunter_policy_matches = hunter_matches_player_rule;
			}
			const bool eligible =
					candidate_type == ACTIVEOBJECT_TYPE_FM_MOB ||
					(candidate_type == ACTIVEOBJECT_TYPE_LUAENTITY &&
							(!m_instance_callbacks.has_can_hunt_lua_callback ||
									m_env->getScriptIface()->fm_mob_CanHuntLua(
											m_id, candidate, true))) ||
					(candidate_type == ACTIVEOBJECT_TYPE_PLAYER &&
							m_definition->hunt_players &&
							g_settings->getBool("enable_pvp") && hunter_policy_matches &&
							matchesHuntPlayerPolicy(candidate_pos) &&
							(!m_instance_callbacks.has_hunt_player_callback ||
									m_env->getScriptIface()->fm_mob_CanHuntPlayer(
											m_id, candidate)));
			if (!hunter_protection_checked) {
				hunter_is_protected = m_env->getScriptIface()->fm_mob_IsProtected(
						oposToPos(position, BS));
				hunter_protection_checked = true;
			}
			const bool protected_prey = m_env->getScriptIface()->fm_mob_IsProtected(
					oposToPos(candidate_pos, BS));
			if (isGone() || getBasePosition() != position ||
					m_env->getActiveObject(m_id) != this) {
				selection.aborted = true;
				return selection;
			}
			const bool retaliation_valid =
					!retaliating ||
					(m_retaliation_target_id == id && m_retaliation_target_guid == guid);
			const bool player_policy_valid =
					candidate_type != ACTIVEOBJECT_TYPE_PLAYER ||
					(m_definition->hunt_players && g_settings->getBool("enable_pvp"));
			if (!eligible || !retaliation_valid || hunter_is_protected ||
					!player_policy_valid || protected_prey ||
					m_env->getActiveObject(id) != candidate || candidate->isGone() ||
					candidate->getHP() == 0 || candidate->getGUID() != guid ||
					candidate->getBasePosition() != candidate_pos)
				continue;
			prey = candidate;
			nearest = distance;
			break;
		}
		if (!has_target || prey)
			break;
		cancelHunt(true, current_target_outside_territory
								 ? "hunter_or_target_outside_territory"
								 : "target_invalid");
	}
	selection.prey = prey;
	selection.distance = nearest;
	return selection;
}

bool FmMobSAO::tickHuntPursuitTreeLeaf(
		ServerActiveObject *prey, const v3opos_t &prey_position, float nearest)
{
	m_current_goal = "hunt";
	const bool land_pursuit = m_definition->hunt_shore_pursuit &&
							  prey->getType() == ACTIVEOBJECT_TYPE_PLAYER &&
							  !canSwimAt(prey_position, m_prop.collisionbox);
	if (land_pursuit) {
		auto reject_hunt_bank = [this](const char *reason) {
			if (m_failed_breath_escape_goals.size() >= 8)
				m_failed_breath_escape_goals.erase(m_failed_breath_escape_goals.begin());
			m_failed_breath_escape_goals.push_back(
					{m_hunt_shore_bank, m_hunt_shore_water_approach, true, 15.0f});
			m_hunt_shore_ground_leg = false;
			m_hunt_shore_has_bank = false;
			m_hunt_shore_has_water_approach = false;
			m_path.clear();
			m_path_failed = false;
			m_path_deferred = false;
			m_last_decision_failure = reason;
		};
		if (!m_hunt_shore_has_bank) {
			m_hunt_shore_ground_leg = false;
			m_hunt_shore_has_water_approach = false;
			if (!seekBreathableGroundExit(getBasePosition(), &m_hunt_shore_bank,
						&m_hunt_shore_water_approach)) {
				v3f velocity = getVelocity();
				velocity.X = velocity.Z = 0.0f;
				setVelocity(velocity);
				m_last_decision_failure = "no_safe_hunt_bank";
				return true;
			}
			m_hunt_shore_has_bank = true;
			m_hunt_shore_has_water_approach = true;
		}
		if (m_hunt_shore_has_water_approach) {
			const v3opos_t water_approach = intToFloat(m_hunt_shore_water_approach, BS);
			if (!canSwimAt(water_approach, m_prop.collisionbox)) {
				reject_hunt_bank("hunt_bank_changed");
				return true;
			}
			if (getBasePosition().getDistanceFrom(water_approach) > 0.75f * BS) {
				moveToward(water_approach, false);
				if (m_path_failed && !m_path_deferred)
					reject_hunt_bank("hunt_water_route_failed");
				return true;
			}
			m_hunt_shore_has_water_approach = false;
			m_hunt_shore_ground_leg = true;
			m_path.clear();
			m_path_retry_timer = 0.0f;
		}
		const v3opos_t bank = intToFloat(m_hunt_shore_bank, BS);
		if (getBasePosition().getDistanceFrom(bank) > 0.6f * BS) {
			moveToward(bank, false, 1.0f);
			if (m_path_failed && !m_path_deferred)
				reject_hunt_bank("hunt_bank_route_failed");
			return true;
		}
	} else if (m_hunt_shore_ground_leg || m_hunt_shore_has_bank) {
		m_hunt_shore_ground_leg = false;
		m_hunt_shore_has_bank = false;
		m_hunt_shore_has_water_approach = false;
		m_path.clear();
	}
	if (nearest > m_definition->hunt_reach * BS) {
		const float pursuit_speed =
				m_walk_speed > 0.0f ? m_run_speed / m_walk_speed : 1.0f;
		moveToward(prey_position, false, pursuit_speed);
		if (!m_path_deferred && m_path_failed &&
				(m_last_decision_failure == "path_obstructed" || m_hunt_route_failed)) {
			cancelHunt(true, "route_failed");
		} else if (!m_path_deferred && m_path_failed) {
			// Allow the normal three-second route retry before rejecting prey.
			m_hunt_route_failed = true;
		} else if (!m_path_failed) {
			m_hunt_route_failed = false;
		}
		return true;
	}
	return false;
}

bool FmMobSAO::tickPreyMemoryTreeLeaf(
		const v3opos_t &position, bool needs_food, bool retaliating)
{
	if (!m_has_last_prey_memory || m_last_prey_memory_remaining <= 0.0f || retaliating ||
			(!needs_food && !m_definition->hunt_when_satiated))
		return false;

	const v3opos_t remembered = intToFloat(m_last_prey_memory_position, BS);
	const float memory_radius =
			std::max(m_definition->hunt_radius, m_definition->defend_radius) * BS;
	const float territory_radius = m_definition->hunt_territory_radius * BS;
	const v3opos_t territory_center =
			m_has_home ? intToFloat(m_home_position, BS) : v3opos_t();
	const bool outside_territory =
			territory_radius > 0.0f && m_has_home &&
			(position.getDistanceFrom(territory_center) > territory_radius ||
					remembered.getDistanceFrom(territory_center) > territory_radius);
	if (memory_radius <= 0.0f || remembered.getDistanceFrom(position) > memory_radius ||
			outside_territory ||
			m_env->getScriptIface()->fm_mob_IsProtected(oposToPos(position, BS)) ||
			m_env->getScriptIface()->fm_mob_IsProtected(oposToPos(remembered, BS))) {
		m_has_last_prey_memory = false;
		return false;
	}

	m_current_goal = "investigate_prey";
	if (position.getDistanceFrom(remembered) <= BS) {
		m_has_last_prey_memory = false;
		if (isLogSelected(FmMobTraceFamily::Combat) && tracestream)
			tracestream << "[fm_mob] event=prey_memory state=searched species="
						<< m_init_name << " id=" << m_id
						<< " pos=" << m_last_prey_memory_position.X << ','
						<< m_last_prey_memory_position.Y << ','
						<< m_last_prey_memory_position.Z << std::endl;
		return true;
	}

	moveToward(remembered, false);
	if (m_path_failed && !m_path_deferred) {
		m_has_last_prey_memory = false;
		m_last_decision_failure = "prey_memory_route_failed";
	}
	return true;
}

FmMobSAO::ThreatSelection FmMobSAO::selectThreatTreeNode(
		const std::vector<ServerActiveObjectPtr> &nearby, const v3opos_t &position,
		float active_flee_radius)
{
	ThreatSelection selection;
	m_has_threat = false;
	m_neural_threat_present = 0;
	m_neural_threat_proximity = 0;
	const bool neural_enabled =
			m_definition->brain_mode != "rules" &&
			(m_definition->brain_schema == "fmb2" ? static_cast<bool>(m_brain_model_v2)
												  : static_cast<bool>(m_brain_model));
	const float neural_threat_radius = std::max({m_definition->sensing_radius,
			m_definition->flee_radius, m_definition->avoid_flee_radius,
			m_definition->attacker_memory_flee ? m_definition->attacker_memory_radius
											   : 0.0f});
	float nearest_neural_threat = std::numeric_limits<float>::max();
	if ((m_definition->flee_players || m_definition->flee_all_native_mobs ||
				!m_definition->flee_species.empty() ||
				!m_definition->flee_lua_entities.empty() ||
				!m_definition->flee_factions.empty() ||
				!m_definition->flee_groups.empty() ||
				!m_definition->flee_lua_groups.empty() ||
				(m_definition->avoid_flee_radius > 0.0f &&
						hasObjectAvoidanceSelectors()) ||
				(m_definition->attacker_memory_flee &&
						m_definition->attacker_memory_seconds > 0.0f)) &&
					std::max({active_flee_radius,
							m_definition->attacker_memory_flee &&
											m_definition->attacker_memory_seconds > 0.0f
									? m_definition->attacker_memory_radius
									: 0.0f,
							m_definition->avoid_flee_radius}) > 0.0f ||
			(neural_enabled && neural_threat_radius > 0.0f)) {
		for (const auto &object : nearby) {
			if (!object || object.get() == this || object->isGone())
				continue;
			const float attacker_severity =
					m_definition->attacker_memory_flee &&
									m_definition->attacker_memory_seconds > 0.0f
							? rememberedAttackerSeverity(object.get())
							: 0.0f;
			const bool remembered_attacker = attacker_severity > 0.0f;
			const bool avoidance_threat = m_definition->avoid_flee_radius > 0.0f &&
										  hasObjectAvoidanceSelectors() &&
										  matchesAvoidanceTarget(object.get());
			bool threat = m_definition->flee_players &&
						  object->getType() == ACTIVEOBJECT_TYPE_PLAYER;
			if (auto *mob = dynamic_cast<FmMobSAO *>(object.get()); mob && mob != this)
				threat = m_definition->flee_all_native_mobs ||
						 std::binary_search(m_definition->flee_species.begin(),
								 m_definition->flee_species.end(), mob->m_init_name);
			if (auto *lua_entity = dynamic_cast<LuaEntitySAO *>(object.get());
					lua_entity && lua_entity->getType() == ACTIVEOBJECT_TYPE_LUAENTITY &&
					lua_entity->getName() != "__builtin:item")
				threat = std::binary_search(m_definition->flee_lua_entities.begin(),
						m_definition->flee_lua_entities.end(), lua_entity->getName());
			if (!threat) {
				auto *native = dynamic_cast<FmMobSAO *>(object.get());
				auto *lua_prey = dynamic_cast<LuaEntitySAO *>(object.get());
				if (native && native != this) {
					threat = mobHasAnyGroup(
									 native->getFaction(), m_definition->flee_factions) ||
							 mobHasAnyGroup(
									 native->getGroups(), m_definition->flee_groups);
				} else if (lua_prey &&
						   lua_prey->getType() == ACTIVEOBJECT_TYPE_LUAENTITY &&
						   lua_prey->getName() != "__builtin:item") {
					threat =
							luaEntityHasAnyGroup(lua_prey, m_definition->flee_lua_groups);
				}
			}
			threat = threat || remembered_attacker || avoidance_threat;
			if (!threat || object->getHP() == 0)
				continue;
			const float distance = static_cast<float>(
					object->getBasePosition().getDistanceFrom(position));
			if (neural_enabled && neural_threat_radius > 0.0f &&
					distance <= neural_threat_radius * BS)
				nearest_neural_threat = std::min(nearest_neural_threat, distance);
			const float memory_radius = m_definition->attacker_memory_radius *
										std::clamp(attacker_severity / 2.0f, 0.25f, 1.0f);
			const float threat_radius = std::max(
					remembered_attacker ? std::max(active_flee_radius, memory_radius)
										: active_flee_radius,
					avoidance_threat ? m_definition->avoid_flee_radius : 0.0f);
			const v3opos_t threat_position = object->getBasePosition();
			if (distance >= selection.distance || distance > threat_radius * BS ||
					(!m_definition->flee_ignore_visibility &&
							object->getType() != ACTIVEOBJECT_TYPE_PLAYER &&
							!interactionLineClear(threat_position, false)))
				continue;
			selection.distance = distance;
			selection.severity = attacker_severity;
			selection.remembered_attacker = remembered_attacker;
			selection.relation = avoidance_threat && remembered_attacker
										 ? "avoidance+attacker_memory"
								 : avoidance_threat	   ? "avoidance"
								 : remembered_attacker ? "attacker_memory"
													   : "flee_selector";
			m_nearest_threat = threat_position;
			m_threat_object_id = object->getId();
			m_threat_object_guid = object->getGUID();
			m_has_threat = true;
		}
	}
	if (nearest_neural_threat < std::numeric_limits<float>::max()) {
		m_neural_threat_present = static_cast<std::int16_t>(fm_mob_brain::SCALE);
		m_neural_threat_proximity = static_cast<std::int16_t>(std::lround(
				std::clamp(1.0f - nearest_neural_threat / (neural_threat_radius * BS),
						0.0f, 1.0f) *
				fm_mob_brain::SCALE));
	}
	if (!m_has_threat && m_threat_memory_remaining <= 0.0f &&
			(m_definition->hearing_radius > 0.0f ||
					m_definition->footstep_hearing_radius > 0.0f)) {
		std::vector<FmMobAlarmEvent> alarms;
		m_env->getMobEnvironment().getMobAlarms(position,
				m_definition->hearing_radius * BS, m_definition->alarm_threshold,
				m_definition->hearing_species, m_definition->hearing_factions,
				m_definition->hearing_groups, m_definition->footstep_hearing_radius * BS,
				m_definition->footstep_threshold, &alarms);
		for (const auto &alarm : alarms) {
			const float distance =
					static_cast<float>(alarm.threat_position.getDistanceFrom(position));
			if (distance >= selection.distance)
				continue;
			selection.distance = distance;
			m_nearest_threat = alarm.threat_position;
			m_threat_object_id = 0;
			m_threat_object_guid.clear();
			m_has_threat = true;
			selection.alarm = true;
			selection.relation = "alarm";
			m_threat_memory_remaining = alarm.remaining;
		}
	}
	if (m_has_threat) {
		if (!selection.alarm)
			m_threat_memory_remaining = std::max(m_definition->flee_memory,
					selection.remembered_attacker
							? std::min(3.0f, m_definition->attacker_memory_seconds) *
									  std::clamp(selection.severity / 2.0f, 0.25f, 1.0f)
							: 0.0f);
	} else if (m_threat_memory_remaining > 0.0f) {
		m_has_threat = true;
		m_threat_object_id = 0;
		m_threat_object_guid.clear();
		selection.relation = "threat_memory";
	}
	m_flee_active = m_has_threat;
	m_goal_evaluated[0] = true;
	m_goal_eligible[0] = m_has_threat;
	m_goal_scores[0] = m_has_threat ? 100.0f : 0.0f;
	m_goal_reasons[0] = m_has_threat ? selection.relation : "no_threat";
	return selection;
}

FmMobSAO::ThreatRouteSelection FmMobSAO::selectThreatRouteTreeNode(
		const v3opos_t &position)
{
	ThreatRouteSelection route;
	if (m_definition->flee_to_cover &&
			(m_definition->swims || m_definition->amphibious) &&
			m_threat_object_id != 0) {
		auto *predator =
				dynamic_cast<FmMobSAO *>(m_env->getActiveObject(m_threat_object_id));
		if (predator && predator->getGUID() == m_threat_object_guid &&
				m_env->getActiveObject(m_threat_object_id) == predator)
			route.water_refuge_found =
					findWaterFleeRefuge(m_nearest_threat, predator, &route.water_refuge);
	}
	if (m_definition->flee_to_cover && m_prop.physical && !usesWaterMovement() &&
			!m_is_flying) {
		const float initial_threat_distance =
				static_cast<float>(position.getDistanceFrom(m_nearest_threat) / BS);
		const aabb3f &box = m_prop.collisionbox;
		aabb3f collisionbox = box;
		collisionbox.MinEdge *= BS;
		collisionbox.MaxEdge *= BS;
		float best_score = -std::numeric_limits<float>::max();
		for (pos_t radius = 2; radius <= 6; radius += 2) {
			for (pos_t dx = -1; dx <= 1; ++dx)
				for (pos_t dz = -1; dz <= 1; ++dz) {
					if (dx == 0 && dz == 0)
						continue;
					v3f direction(static_cast<float>(dx), 0.0f, static_cast<float>(dz));
					direction.normalize();
					const float travel = static_cast<float>(radius);
					const v3opos_t candidate =
							position + v3opos_t(direction.X * travel * BS, 0,
											   direction.Z * travel * BS);
					if (m_definition->home_radius > 0.0f && m_has_home &&
							candidate.getDistanceFrom(intToFloat(m_home_position, BS)) >
									m_definition->home_radius * BS)
						continue;
					const float candidate_threat_distance = static_cast<float>(
							candidate.getDistanceFrom(m_nearest_threat) / BS);
					if (candidate_threat_distance < initial_threat_distance + 0.25f ||
							!hasGroundSupport(candidate) || isAvoidedAt(candidate) ||
							isDangerousAt(candidate) ||
							collision_check_intersection(m_env, m_env->getGameDef(),
									collisionbox, oposToV3f(candidate), this,
									m_prop.collideWithObjects))
						continue;
					bool route_safe = canWalkToward(direction);
					for (float step = 0.5f; route_safe && step < travel; step += 0.5f) {
						const v3opos_t sample =
								position + v3opos_t(direction.X * step * BS, 0,
												   direction.Z * step * BS);
						route_safe =
								hasGroundSupport(sample) && !isAvoidedAt(sample) &&
								!isDangerousAt(sample) &&
								!collision_check_intersection(m_env, m_env->getGameDef(),
										collisionbox, oposToV3f(sample), this,
										m_prop.collideWithObjects);
					}
					if (!route_safe)
						continue;
					bool covered = false;
					const v3opos_t roof_probe =
							candidate + v3opos_t(0, box.MaxEdge.Y * BS + 0.1f * BS, 0);
					for (pos_t height = 1; height <= 4; ++height) {
						const MapNode roof = m_env->getMap().getNodeTry(
								oposToPos(roof_probe + v3opos_t(0, height * BS, 0), BS));
						if (roof.getContent() == CONTENT_IGNORE)
							break;
						if (m_env->getGameDef()->ndef()->get(roof).walkable) {
							covered = true;
							break;
						}
					}
					const float score =
							(candidate_threat_distance - initial_threat_distance) * 1.5f -
							travel * 0.15f + (covered ? 3.0f : 0.0f);
					if (score > best_score) {
						best_score = score;
						route.cover_direction = direction;
						route.cover_route_found = true;
					}
				}
		}
	}
	if (m_definition->flee_to_den && m_home_is_den && m_has_home &&
			!usesWaterMovement()) {
		bool terrain_known = false;
		if (isValidRatDen(m_home_position, &terrain_known) && terrain_known) {
			route.den_validated = true;
			route.den_escape_target = intToFloat(m_home_position, BS);
			const float current_threat_distance =
					static_cast<float>(position.getDistanceFrom(m_nearest_threat));
			const float den_threat_distance = static_cast<float>(
					route.den_escape_target.getDistanceFrom(m_nearest_threat));
			route.den_is_safer =
					den_threat_distance >= current_threat_distance + 0.5f * BS;
			route.den_escape_found = route.den_is_safer;
		}
	}
	return route;
}
