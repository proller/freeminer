#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

bool FmMobSAO::thermalShelterIsUrgent() const
{
	return m_definition->temperature_seek && m_temperature_seeking;
}

bool FmMobSAO::findHuntRecoveryCover(const v3opos_t &position)
{
	if (!m_prop.physical || m_definition->swims || m_is_flying)
		return false;
	if (m_home_is_den && m_has_home) {
		bool home_terrain_known = false;
		if (isValidRatDen(m_home_position, &home_terrain_known) && home_terrain_known) {
			const v3opos_t home = intToFloat(m_home_position, BS);
			if (position.getDistanceFrom(home) <= 0.75f * BS) {
				m_hunt_recovery_position = m_home_position;
				m_has_hunt_recovery_position = true;
				return true;
			}
			const v3pos_t start = oposToPos(position, BS);
			const unsigned int clearance = static_cast<unsigned int>(
					std::clamp(static_cast<int>(std::ceil(m_prop.collisionbox.MaxEdge.Y -
														  m_prop.collisionbox.MinEdge.Y)),
							1, 16));
			FmMobPathSnapshot snapshot = fm_mob_snapshot_ground_path(m_env->getMap(),
					m_env->getGameDef()->ndef(), start, m_home_position,
					mobMaxJumpNodes(m_definition->jump_height),
					static_cast<unsigned int>(std::floor(getMovementDropHeight())),
					clearance, m_avoid_node_ids, m_avoid_soft_node_ids,
					m_definition->avoid_soft_cost);
			if (!snapshot.nodes.empty()) {
				std::vector<FmMobPathObjectAvoidance> avoidance;
				if (hasObjectAvoidanceSelectors() && m_definition->avoid_radius > 0.0f &&
						(m_definition->avoid_hard || m_definition->avoid_cost > 0.0f)) {
					avoidance.reserve(std::min<std::size_t>(m_nearby_objects.size(), 32));
					for (const auto &object : m_nearby_objects) {
						if (object && matchesAvoidanceTarget(object.get())) {
							avoidance.push_back({oposToPos(object->getBasePosition(), BS),
									m_definition->avoid_radius, m_definition->avoid_cost,
									m_definition->avoid_hard});
							if (avoidance.size() == 32)
								break;
						}
					}
				}
				appendHazardAvoidanceCosts(&avoidance);
				fm_mob_apply_object_avoidance_costs(snapshot, avoidance);
				const auto path = fm_mob_find_ground_path(snapshot, nullptr, 2048);
				if (!path.empty()) {
					m_hunt_recovery_position = m_home_position;
					m_has_hunt_recovery_position = true;
					return true;
				}
			}
		}
	}
	aabb3f collisionbox = m_prop.collisionbox;
	collisionbox.MinEdge *= BS;
	collisionbox.MaxEdge *= BS;
	float best_distance = std::numeric_limits<float>::max();
	bool found = false;
	for (pos_t radius = 2; radius <= 6; radius += 2) {
		for (pos_t dx = -1; dx <= 1; ++dx) {
			for (pos_t dz = -1; dz <= 1; ++dz) {
				if (dx == 0 && dz == 0)
					continue;
				v3f direction(static_cast<float>(dx), 0.0f, static_cast<float>(dz));
				direction.normalize();
				const v3opos_t candidate =
						position +
						v3opos_t(direction.X * radius * BS, 0, direction.Z * radius * BS);
				const float distance =
						static_cast<float>(candidate.getDistanceFrom(position));
				if (distance >= best_distance || !hasGroundSupport(candidate) ||
						isAvoidedAt(candidate) || isDangerousAt(candidate) ||
						collision_check_intersection(m_env, m_env->getGameDef(),
								collisionbox, oposToV3f(candidate), this,
								m_prop.collideWithObjects))
					continue;
				const v3opos_t roof_probe =
						candidate +
						v3opos_t(0, m_prop.collisionbox.MaxEdge.Y * BS + 0.1f * BS, 0);
				bool covered = false;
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
				if (!covered)
					continue;
				const float horizontal =
						std::sqrt(direction.X * direction.X + direction.Z * direction.Z);
				if (horizontal <= 0.0f || !canWalkToward(direction))
					continue;
				m_hunt_recovery_position = oposToPos(candidate, BS);
				m_has_hunt_recovery_position = true;
				best_distance = distance;
				found = true;
			}
		}
	}
	return found;
}

bool FmMobSAO::isHeatRestCoverValid(const v3opos_t &position)
{
	if (!m_prop.physical || m_definition->swims || m_is_flying)
		return false;
	aabb3f collisionbox = m_prop.collisionbox;
	collisionbox.MinEdge *= BS;
	collisionbox.MaxEdge *= BS;
	if (!hasGroundSupport(position) || isAvoidedAt(position) || isDangerousAt(position) ||
			collision_check_intersection(m_env, m_env->getGameDef(), collisionbox,
					oposToV3f(position), this, m_prop.collideWithObjects))
		return false;
	const v3opos_t roof_probe =
			position + v3opos_t(0, m_prop.collisionbox.MaxEdge.Y * BS + 0.1f * BS, 0);
	for (pos_t height = 0; height <= 4; ++height) {
		const MapNode roof = m_env->getMap().getNodeTry(
				oposToPos(roof_probe + v3opos_t(0, height * BS, 0), BS));
		if (roof.getContent() == CONTENT_IGNORE)
			return false;
		if (m_env->getGameDef()->ndef()->get(roof).walkable)
			return true;
	}
	return false;
}

bool FmMobSAO::findHeatRestCover(const v3opos_t &position)
{
	if (!m_prop.physical || m_definition->swims || m_is_flying)
		return false;
	float best_distance = std::numeric_limits<float>::max();
	bool found = false;
	for (pos_t radius = 2; radius <= 8; radius += 2) {
		for (pos_t dx = -1; dx <= 1; ++dx) {
			for (pos_t dz = -1; dz <= 1; ++dz) {
				if (dx == 0 && dz == 0)
					continue;
				v3f direction(static_cast<float>(dx), 0.0f, static_cast<float>(dz));
				direction.normalize();
				const v3opos_t candidate =
						position +
						v3opos_t(direction.X * radius * BS, 0, direction.Z * radius * BS);
				const float distance =
						static_cast<float>(candidate.getDistanceFrom(position));
				if (distance >= best_distance || !isHeatRestCoverValid(candidate) ||
						!canWalkToward(direction))
					continue;
				m_heat_rest_position = oposToPos(candidate, BS);
				m_has_heat_rest_position = true;
				m_heat_rest_validate_remaining =
						1.0f + static_cast<float>(nextRandom() % 1000) / 1000.0f;
				best_distance = distance;
				found = true;
			}
		}
	}
	return found;
}

bool FmMobSAO::seekComfortTemperature(const v3opos_t &position)
{
	if (m_lava_habitat_escape)
		return seekLavaHabitatExit(position);
	const auto cancel_route_estimate = [this] {
		if (m_comfort_route_cancel)
			m_comfort_route_cancel->store(true, std::memory_order_relaxed);
		m_comfort_route_pending = false;
		m_comfort_route_candidates.clear();
		m_comfort_route_revisions.clear();
	};
	if (!thermalShelterIsUrgent() || !m_has_heat_sample) {
		cancel_route_estimate();
		return false;
	}
	const auto deviation = [&](float temperature) {
		if (temperature < m_definition->comfort_min_temperature)
			return m_definition->comfort_min_temperature - temperature;
		if (temperature > m_definition->comfort_max_temperature)
			return temperature - m_definition->comfort_max_temperature;
		return 0.0f;
	};
	const float current_temperature =
			m_last_heat +
			m_water_immersion *
					(m_definition->water_heat_offset + m_water_liquid_heat_offset +
							(m_has_water_depth
											? m_water_depth *
													  m_definition
															  ->water_depth_heat_per_node
											: 0.0f));
	const float current_deviation = deviation(current_temperature);
	if (current_deviation <= 0.0f) {
		cancel_route_estimate();
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		if (m_definition->swims)
			velocity.Y = 0.0f;
		setVelocity(velocity);
		m_has_comfort_goal = false;
		m_path.clear();
		m_current_goal = "temperature_dwell";
		return true;
	}
	if (m_comfort_route_pending) {
		if (m_comfort_route_future.valid() &&
				m_comfort_route_future.wait_for(std::chrono::seconds(0)) !=
						std::future_status::ready) {
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			if (m_definition->swims)
				velocity.Y = 0.0f;
			setVelocity(velocity);
			m_current_goal = "temperature_route_check";
			return true;
		}
		FmMobPathCostResult route_result;
		if (m_comfort_route_future.valid()) {
			try {
				route_result = m_comfort_route_future.get();
			} catch (const std::exception &) {
				route_result.complete = false;
			}
		}
		m_comfort_route_pending = false;
		const bool terrain_current = fm_mob_path_terrain_is_current(
				m_env->getMap(), m_comfort_route_revisions);
		m_comfort_route_revisions.clear();
		m_comfort_route_cancel.reset();
		v3opos_t route_start = position;
		if (!m_definition->swims)
			route_start.Y += (m_prop.collisionbox.MinEdge.Y + 0.5f) * BS;
		const v3pos_t current_route_start = oposToPos(route_start, BS);
		const bool start_current = std::abs(static_cast<s64>(current_route_start.X) -
											m_comfort_route_start.X) <= 2 &&
								   std::abs(static_cast<s64>(current_route_start.Y) -
											m_comfort_route_start.Y) <= 2 &&
								   std::abs(static_cast<s64>(current_route_start.Z) -
											m_comfort_route_start.Z) <= 2;
		if (!terrain_current || !start_current) {
			m_comfort_route_candidates.clear();
			m_comfort_search_remaining = 0.0f;
			m_current_goal = "temperature_route_retry";
			return true;
		}
		const ComfortCandidate *selected = nullptr;
		float selected_score = std::numeric_limits<float>::max();
		bool used_actual_route_cost = false;
		if (route_result.complete) {
			for (const FmMobPathTargetCost &route : route_result.costs) {
				auto candidate = std::find_if(m_comfort_route_candidates.begin(),
						m_comfort_route_candidates.end(),
						[&](const ComfortCandidate &entry) {
							return oposToPos(entry.position, BS) == route.target;
						});
				if (candidate == m_comfort_route_candidates.end() ||
						isAvoidedAt(candidate->position) ||
						isDangerousAt(candidate->position) ||
						isObjectAvoidedAt(candidate->position))
					continue;
				ContactStateSample target_water_sample;
				if (m_definition->swims) {
					target_water_sample = sampleContactState(
							candidate->position, true, false, false, true, true);
					if (!target_water_sample.water_available ||
							!target_water_sample.water_navigable)
						continue;
				} else if (!hasGroundSupport(candidate->position)) {
					continue;
				}
				float target_heat = 0.0f;
				if (!sampleHeatAt(route.target, &target_heat))
					continue;
				const float target_immersion =
						m_definition->swims ? target_water_sample.immersion : 0.0f;
				const float target_liquid_heat_offset =
						m_definition->swims ? target_water_sample.liquid_heat_offset
											: 0.0f;
				float target_depth = 0.0f;
				const bool target_depth_available =
						m_definition->swims &&
						m_definition->water_depth_heat_per_node != 0.0f &&
						sampleWaterDepth(candidate->position, &target_depth);
				const float target_temperature =
						target_heat +
						(m_definition->swims
										? target_immersion *
												  (m_definition->water_heat_offset +
														  target_liquid_heat_offset +
														  (target_depth_available
																		  ? target_depth *
																					m_definition
																							->water_depth_heat_per_node
																		  : 0.0f))
										: 0.0f);
				const float target_deviation = deviation(target_temperature);
				if (target_deviation >= current_deviation)
					continue;
				const float route_cost = static_cast<float>(route.cost) *
										 (m_definition->swims ? 0.125f : 0.5f);
				const float score = target_deviation * 100.0f + route_cost;
				if (score < selected_score) {
					candidate->temperature = target_temperature;
					candidate->deviation = target_deviation;
					selected = &*candidate;
					selected_score = score;
					used_actual_route_cost = true;
				}
			}
		} else {
			for (const ComfortCandidate &candidate : m_comfort_route_candidates) {
				const float score =
						candidate.deviation * 100.0f + candidate.heuristic_route_cost;
				if (score < selected_score) {
					selected = &candidate;
					selected_score = score;
				}
			}
		}
		if (!selected) {
			if (route_result.complete && route_result.costs.empty()) {
				for (const ComfortCandidate &candidate : m_comfort_route_candidates) {
					if (m_failed_comfort_goals.size() >= 8)
						m_failed_comfort_goals.erase(m_failed_comfort_goals.begin());
					m_failed_comfort_goals.emplace_back(candidate.position, 30.0f);
				}
			}
			m_comfort_route_candidates.clear();
			m_comfort_search_remaining = 1.0f;
			m_last_decision_failure = "no_comfort_route";
			m_current_goal = "temperature_route_failed";
			return true;
		}
		const ComfortCandidate selected_candidate = *selected;
		const std::size_t evaluated_candidate_count = m_comfort_route_candidates.size();
		m_comfort_route_candidates.clear();
		m_comfort_goal = selected_candidate.position;
		m_has_comfort_goal = true;
		m_comfort_goal_remaining = 30.0f;
		m_path.clear();
		m_path_retry_timer = 0.0f;
		m_current_goal = "temperature_seek";
		if (isLogSelected(FmMobTraceFamily::Environment) && tracestream) {
			const v3pos_t target_node = oposToPos(m_comfort_goal, BS);
			tracestream << "[fm_mob] event=temperature_goal_selected reason="
						<< (used_actual_route_cost ? "lowest_actual_route_cost"
												   : "bounded_route_search_incomplete")
						<< " species=" << m_init_name << " guid=" << getGUID()
						<< " id=" << m_id << " seq=" << m_diag_decision_sequence
						<< " heat=" << current_temperature
						<< " comfort_min=" << m_definition->comfort_min_temperature
						<< " comfort_max=" << m_definition->comfort_max_temperature
						<< " target=" << target_node.X << ',' << target_node.Y << ','
						<< target_node.Z
						<< " target_heat=" << selected_candidate.temperature
						<< " target_deviation=" << selected_candidate.deviation
						<< " travel_nodes=" << selected_candidate.distance
						<< " route_score=" << selected_score
						<< " direct_route=" << (selected_candidate.direct_route ? 1 : 0)
						<< " route_candidates=" << evaluated_candidate_count << std::endl;
		}
		moveToward(m_comfort_goal, false, 1.0f);
		return true;
	}
	if (m_has_comfort_goal && m_path_failed) {
		auto previous = std::find_if(m_failed_comfort_goals.begin(),
				m_failed_comfort_goals.end(), [&](const auto &failure) {
					return failure.first.getDistanceFrom(m_comfort_goal) < 0.5f * BS;
				});
		if (previous != m_failed_comfort_goals.end())
			m_failed_comfort_goals.erase(previous);
		if (m_failed_comfort_goals.size() >= 8)
			m_failed_comfort_goals.erase(m_failed_comfort_goals.begin());
		m_failed_comfort_goals.emplace_back(m_comfort_goal, 30.0f);
		m_has_comfort_goal = false;
		m_path.clear();
		m_comfort_search_remaining = 0.0f;
	}
	if (m_has_comfort_goal && m_comfort_goal_remaining > 0.0f) {
		if (position.getDistanceFrom(m_comfort_goal) <= 0.75f * BS) {
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			if (m_definition->swims)
				velocity.Y = 0.0f;
			setVelocity(velocity);
			m_current_goal = "temperature_dwell";
		} else {
			m_current_goal = "temperature_seek";
			moveToward(m_comfort_goal, false, 1.0f);
		}
		return true;
	}
	if (current_deviation <= 0.0f)
		return true;
	if (m_comfort_search_remaining > 0.0f)
		return false;
	m_comfort_search_remaining = 3.0f;
	const v3pos_t origin = oposToPos(position, BS);
	const aabb3f &box = m_prop.collisionbox;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	constexpr std::size_t max_route_candidates = 16;
	enum class ComfortReject : std::size_t
	{
		Budget,
		HomeRadius,
		FailedLocation,
		MovementProfile,
		Hazard,
		Clearance,
		Collision,
		HeatUnavailable,
		NoImprovement,
		RankLimit,
		Count
	};
	std::array<unsigned int, static_cast<std::size_t>(ComfortReject::Count)> rejected{};
	unsigned int blocked_direct_corridors = 0;
	auto reject_candidate = [&](ComfortReject reason) {
		++rejected[static_cast<std::size_t>(reason)];
	};
	auto trace_candidate_rejections = [&] {
		if (!isLogSelected(FmMobTraceFamily::Environment) || !tracestream)
			return;
		const auto count = [&](ComfortReject reason) {
			return rejected[static_cast<std::size_t>(reason)];
		};
		tracestream << " rejected_budget=" << count(ComfortReject::Budget)
					<< " rejected_home=" << count(ComfortReject::HomeRadius)
					<< " rejected_failed=" << count(ComfortReject::FailedLocation)
					<< " rejected_movement=" << count(ComfortReject::MovementProfile)
					<< " rejected_hazard=" << count(ComfortReject::Hazard)
					<< " rejected_clearance=" << count(ComfortReject::Clearance)
					<< " rejected_collision=" << count(ComfortReject::Collision)
					<< " rejected_unknown_heat=" << count(ComfortReject::HeatUnavailable)
					<< " rejected_no_improvement=" << count(ComfortReject::NoImprovement)
					<< " dropped_rank_limit=" << count(ComfortReject::RankLimit)
					<< " blocked_direct_corridors=" << blocked_direct_corridors;
	};
	std::vector<ComfortCandidate> route_candidates;
	std::vector<std::pair<v3bpos_t, float>> heat_samples;
	unsigned int sampled_candidates = 0;
	auto consider_candidate = [&](pos_t dx, pos_t dy, pos_t dz) {
		if (sampled_candidates >= 256) {
			reject_candidate(ComfortReject::Budget);
			return;
		}
		const v3pos_t node_pos = origin + v3pos_t(dx, dy, dz);
		v3opos_t candidate = intToFloat(node_pos, BS);
		candidate.Y = position.Y + dy * BS;
		if (m_definition->home_radius > 0.0f && m_has_home &&
				candidate.getDistanceFrom(intToFloat(m_home_position, BS)) >
						m_definition->home_radius * BS) {
			reject_candidate(ComfortReject::HomeRadius);
			return;
		}
		if (std::any_of(m_failed_comfort_goals.begin(), m_failed_comfort_goals.end(),
					[&](const auto &failure) {
						return failure.first.getDistanceFrom(candidate) <= 1.5f * BS;
					})) {
			reject_candidate(ComfortReject::FailedLocation);
			return;
		}
		ContactStateSample candidate_water_sample;
		if (m_definition->swims) {
			candidate_water_sample =
					sampleContactState(candidate, true, false, false, true, true);
			if (!candidate_water_sample.water_available ||
					!candidate_water_sample.water_navigable) {
				reject_candidate(ComfortReject::MovementProfile);
				return;
			}
		} else if (!hasGroundSupport(candidate)) {
			reject_candidate(ComfortReject::MovementProfile);
			return;
		}
		if (isAvoidedAt(candidate) || isDangerousAt(candidate)) {
			reject_candidate(ComfortReject::Hazard);
			return;
		}
		const v3pos_t min = oposToPos(
				candidate + v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS), BS);
		const v3pos_t max = oposToPos(
				candidate + v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS), BS);
		bool clear = true;
		for (pos_t x = min.X; clear && x <= max.X; ++x)
			for (pos_t y = min.Y; clear && y <= max.Y; ++y)
				for (pos_t z = min.Z; clear && z <= max.Z; ++z) {
					const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
					if (node.getContent() == CONTENT_IGNORE) {
						clear = false;
					} else {
						const ContentFeatures &features = ndef->get(node);
						clear = !features.walkable && features.damage_per_second <= 0 &&
								(features.liquid_type == LIQUID_NONE ||
										(m_definition->swims &&
												itemgroup_get(features.groups, "water") >
														0)) &&
								itemgroup_get(features.groups, "lava") <= 0;
					}
				}
		if (!clear) {
			reject_candidate(ComfortReject::Clearance);
			return;
		}
		if (collision_check_intersection(m_env, m_env->getGameDef(),
					aabb3f(box.MinEdge * BS, box.MaxEdge * BS), oposToV3f(candidate),
					this, m_prop.collideWithObjects)) {
			reject_candidate(ComfortReject::Collision);
			return;
		}
		const v3bpos_t block = nodeBlockPos(node_pos);
		auto sample = std::find_if(heat_samples.begin(), heat_samples.end(),
				[&](const auto &entry) { return entry.first == block; });
		if (sample == heat_samples.end()) {
			float heat = 0.0f;
			if (!sampleHeatAt(node_pos, &heat)) {
				reject_candidate(ComfortReject::HeatUnavailable);
				return;
			}
			heat_samples.emplace_back(block, heat);
			sample = std::prev(heat_samples.end());
		}
		++sampled_candidates;
		const float candidate_immersion =
				m_definition->swims ? candidate_water_sample.immersion : 0.0f;
		const float candidate_liquid_heat_offset =
				m_definition->swims ? candidate_water_sample.liquid_heat_offset : 0.0f;
		float candidate_depth = 0.0f;
		const bool candidate_depth_available =
				m_definition->swims && m_definition->water_depth_heat_per_node != 0.0f &&
				sampleWaterDepth(candidate, &candidate_depth);
		const float temperature =
				sample->second +
				(m_definition->swims
								? candidate_immersion *
										  (m_definition->water_heat_offset +
												  candidate_liquid_heat_offset +
												  (candidate_depth_available
																  ? candidate_depth *
																			m_definition
																					->water_depth_heat_per_node
																  : 0.0f))
								: 0.0f);
		const float comfort_deviation = deviation(temperature);
		if (comfort_deviation >= current_deviation) {
			reject_candidate(ComfortReject::NoImprovement);
			return;
		}
		const float distance =
				static_cast<float>(position.getDistanceFrom(candidate)) / BS;
		const float score = comfort_deviation * 100.0f + distance;
		route_candidates.push_back({candidate, temperature, comfort_deviation, distance,
				score, 0.0f, false});
		route_candidates.back().heuristic_score = score;
		if (route_candidates.size() > max_route_candidates) {
			auto worst =
					std::max_element(route_candidates.begin(), route_candidates.end(),
							[](const ComfortCandidate &a, const ComfortCandidate &b) {
								return a.heuristic_score < b.heuristic_score;
							});
			route_candidates.erase(worst);
			reject_candidate(ComfortReject::RankLimit);
		}
	};
	// Probe the adjacent mapblocks and one farther cardinal ring before the local
	// fallback so a shallow gradient is still visible beyond the immediate area.
	for (pos_t radius : {MAP_BLOCKSIZE, 24})
		for (const v3pos_t &direction : {v3pos_t(1, 0, 0), v3pos_t(-1, 0, 0),
					 v3pos_t(0, 0, 1), v3pos_t(0, 0, -1)})
			for (pos_t dy = -3; dy <= 3; ++dy)
				consider_candidate(direction.X * radius, dy, direction.Z * radius);
	if (m_definition->swims)
		for (pos_t radius : {MAP_BLOCKSIZE, 24})
			for (pos_t direction : {-1, 1})
				consider_candidate(0, direction * radius, 0);
	for (pos_t radius = 0; radius <= 8 && sampled_candidates < 256; ++radius)
		for (pos_t dx = -radius; dx <= radius && sampled_candidates < 256; ++dx)
			for (pos_t dz = -radius; dz <= radius && sampled_candidates < 256; ++dz) {
				if (std::max(std::abs(dx), std::abs(dz)) != radius)
					continue;
				for (pos_t dy = -3; dy <= 3 && sampled_candidates < 256; ++dy)
					consider_candidate(dx, dy, dz);
			}
	if (route_candidates.empty()) {
		m_last_decision_failure = "no_comfort_location";
		if (isLogSelected(FmMobTraceFamily::Environment) && tracestream)
			tracestream
					<< "[fm_mob] event=temperature_goal_rejected reason=no_better_safe_sample"
					<< " species=" << m_init_name << " guid=" << getGUID()
					<< " id=" << m_id << " seq=" << m_diag_decision_sequence
					<< " heat=" << current_temperature
					<< " comfort_min=" << m_definition->comfort_min_temperature
					<< " comfort_max=" << m_definition->comfort_max_temperature
					<< " deviation=" << current_deviation
					<< " safe_candidates=" << sampled_candidates;
		trace_candidate_rejections();
		if (isLogSelected(FmMobTraceFamily::Environment) && tracestream)
			tracestream << std::endl;
		return false;
	}
	aabb3f route_box = box;
	route_box.MinEdge *= BS;
	route_box.MaxEdge *= BS;
	float best_score = std::numeric_limits<float>::max();
	ComfortCandidate best_candidate{};
	bool best_direct_route = false;
	for (ComfortCandidate &candidate : route_candidates) {
		const v3opos_t delta = candidate.position - position;
		const float length = static_cast<float>(delta.getLength());
		const int samples =
				std::clamp(static_cast<int>(std::ceil(length / (0.5f * BS))), 1, 96);
		bool direct_route = true;
		float soft_route_cost = 0.0f;
		for (int sample_index = 1; sample_index <= samples; ++sample_index) {
			const v3opos_t sample =
					position + delta * (static_cast<float>(sample_index) / samples);
			if (isAvoidedAt(sample) || isDangerousAt(sample) ||
					isObjectAvoidedAt(sample) ||
					(m_definition->swims ? !canSwimAt(sample, box)
										 : !hasGroundSupport(sample)) ||
					collision_check_intersection(m_env, m_env->getGameDef(), route_box,
							oposToV3f(sample), this, m_prop.collideWithObjects)) {
				direct_route = false;
				break;
			}
			soft_route_cost += softAvoidanceCostAt(sample) +
							   softObjectAvoidanceCostAt(sample) +
							   softHazardAvoidanceCostAt(sample);
		}
		if (!direct_route)
			++blocked_direct_corridors;
		// A blocked straight segment may still have a valid A* detour. Penalize
		// its estimated travel cost so a similarly comfortable open route wins.
		const float route_cost = candidate.distance + (direct_route ? 0.0f : 6.0f) +
								 std::min(12.0f, soft_route_cost / samples);
		candidate.heuristic_route_cost = route_cost;
		candidate.direct_route = direct_route;
		const float score = candidate.deviation * 100.0f + route_cost;
		if (score < best_score) {
			best_score = score;
			best_candidate = candidate;
			best_direct_route = direct_route;
		}
	}
	if (m_env->getMobEnvironment().getMobWorkerPool().hasWorkers() &&
			m_env->getMobEnvironment().takeMobPathBudget()) {
		v3opos_t feet = position;
		feet.Y += (box.MinEdge.Y + 0.5f) * BS;
		const v3pos_t start =
				m_definition->swims ? oposToPos(position, BS) : oposToPos(feet, BS);
		std::vector<v3pos_t> targets;
		targets.reserve(route_candidates.size());
		for (const ComfortCandidate &candidate : route_candidates) {
			const v3pos_t target = oposToPos(candidate.position, BS);
			if (std::find(targets.begin(), targets.end(), target) == targets.end())
				targets.push_back(target);
		}
		FmMobPathSnapshot snapshot;
		if (m_definition->swims) {
			const v3pos_t body_min = oposToPos(
					v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS), BS);
			const v3pos_t body_max = oposToPos(
					v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS), BS);
			snapshot = fm_mob_snapshot_water_targets(m_env->getMap(), ndef, start,
					targets, body_min, body_max, m_avoid_node_ids, m_avoid_soft_node_ids,
					m_definition->avoid_soft_cost, m_definition->swims_in_lava);
		} else {
			const unsigned int max_jump = mobMaxJumpNodes(m_definition->jump_height);
			const unsigned int max_drop =
					static_cast<unsigned int>(std::floor(getMovementDropHeight()));
			const unsigned int clearance = static_cast<unsigned int>(std::clamp(
					static_cast<int>(std::ceil(box.MaxEdge.Y - box.MinEdge.Y)), 1, 16));
			snapshot = fm_mob_snapshot_ground_targets(m_env->getMap(), ndef, start,
					targets, max_jump, max_drop, clearance, m_avoid_node_ids,
					m_avoid_soft_node_ids, m_definition->avoid_soft_cost);
		}
		if (!snapshot.nodes.empty()) {
			std::vector<FmMobPathObjectAvoidance> object_avoidance;
			if (hasObjectAvoidanceSelectors() && m_definition->avoid_radius > 0.0f &&
					(m_definition->avoid_hard || m_definition->avoid_cost > 0.0f)) {
				object_avoidance.reserve(
						std::min<std::size_t>(m_nearby_objects.size(), 32));
				for (const auto &object : m_nearby_objects) {
					if (object && matchesAvoidanceTarget(object.get())) {
						object_avoidance.push_back({oposToPos(object->getBasePosition(),
															BS),
								m_definition->avoid_radius, m_definition->avoid_cost,
								m_definition->avoid_hard});
						if (object_avoidance.size() == 32)
							break;
					}
				}
			}
			appendHazardAvoidanceCosts(&object_avoidance);
			fm_mob_apply_object_avoidance_costs(snapshot, object_avoidance);
			m_comfort_route_revisions = snapshot.terrain_revisions;
			m_comfort_route_candidates = route_candidates;
			m_comfort_route_start = start;
			m_comfort_route_cancel = std::make_shared<std::atomic_bool>(false);
			m_comfort_route_future =
					m_env->getMobEnvironment().getMobWorkerPool().findPathCosts(
							std::move(snapshot), std::move(targets),
							m_comfort_route_cancel, getWorkerOwner());
			m_comfort_route_pending = true;
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			setVelocity(velocity);
			m_current_goal = "temperature_route_check";
			if (isLogSelected(FmMobTraceFamily::Environment) && tracestream) {
				tracestream << "[fm_mob] event=temperature_candidates_ranked"
							<< " species=" << m_init_name << " guid=" << getGUID()
							<< " id=" << m_id << " seq=" << m_diag_decision_sequence
							<< " sampled=" << sampled_candidates
							<< " retained=" << route_candidates.size();
				trace_candidate_rejections();
				tracestream << std::endl;
			}
			return true;
		}
	}
	m_comfort_goal = best_candidate.position;
	m_has_comfort_goal = true;
	m_comfort_goal_remaining = 30.0f;
	m_path.clear();
	m_path_retry_timer = 0.0f;
	m_current_goal = "temperature_seek";
	if (isLogSelected(FmMobTraceFamily::Environment) && tracestream) {
		const v3pos_t target_node = oposToPos(best_candidate.position, BS);
		tracestream
				<< "[fm_mob] event=temperature_goal_selected reason=best_safe_improvement"
				<< " species=" << m_init_name << " guid=" << getGUID() << " id=" << m_id
				<< " seq=" << m_diag_decision_sequence << " heat=" << current_temperature
				<< " comfort_min=" << m_definition->comfort_min_temperature
				<< " comfort_max=" << m_definition->comfort_max_temperature
				<< " deviation=" << current_deviation << " target=" << target_node.X
				<< ',' << target_node.Y << ',' << target_node.Z
				<< " target_heat=" << best_candidate.temperature
				<< " target_deviation=" << best_candidate.deviation
				<< " travel_nodes=" << best_candidate.distance
				<< " direct_route=" << (best_direct_route ? 1 : 0)
				<< " route_score=" << best_score
				<< " safe_candidates=" << sampled_candidates;
		trace_candidate_rejections();
		tracestream << std::endl;
	}
	moveToward(m_comfort_goal, false, 1.0f);
	return true;
}

bool FmMobSAO::seekLavaHabitatExit(const v3opos_t &position)
{
	const float habitat_radius = m_definition->lava_habitat_radius;
	const float required_distance = habitat_radius + 2.0f;
	if (position.getDistanceFrom(m_lava_habitat_escape_origin) / BS >=
			required_distance) {
		m_lava_habitat_escape = false;
		m_temperature_seeking = false;
		m_has_comfort_goal = false;
		m_path.clear();
		m_current_goal = "lava_habitat_exit";
		if (isLogSelected(FmMobTraceFamily::Environment) && tracestream) {
			const v3pos_t origin = oposToPos(m_lava_habitat_escape_origin, BS);
			tracestream << "[fm_mob] event=lava_habitat_exit state=complete species="
						<< m_init_name << " guid=" << getGUID() << " id=" << m_id
						<< " origin=" << origin.X << ',' << origin.Y << ',' << origin.Z
						<< " pos=" << oposToPos(position, BS).X << ','
						<< oposToPos(position, BS).Y << ',' << oposToPos(position, BS).Z
						<< std::endl;
		}
		return true;
	}
	if (m_has_comfort_goal && (m_path_failed || m_comfort_goal_remaining <= 0.0f)) {
		m_has_comfort_goal = false;
		m_path.clear();
		m_comfort_search_remaining = 0.0f;
	}
	if (m_has_comfort_goal && m_comfort_goal_remaining > 0.0f) {
		if (position.getDistanceFrom(m_comfort_goal) <= 0.75f * BS) {
			m_has_comfort_goal = false;
			m_comfort_search_remaining = 0.0f;
			return true;
		}
		m_current_goal = "lava_habitat_exit";
		moveToward(m_comfort_goal, false, 1.0f);
		return true;
	}
	if (m_comfort_search_remaining > 0.0f)
		return true;
	m_comfort_search_remaining = 2.0f;
	const aabb3f &box = m_prop.collisionbox;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	float best_distance = std::numeric_limits<float>::max();
	bool found = false;
	constexpr std::array<v2f, 8> directions = {{{1.0f, 0.0f}, {0.7071f, 0.7071f},
			{-0.0f, 1.0f}, {-0.7071f, 0.7071f}, {-1.0f, 0.0f}, {-0.7071f, -0.7071f},
			{0.0f, -1.0f}, {0.7071f, -0.7071f}}};
	for (float distance = required_distance; distance <= required_distance + 8.0f;
			distance += 2.0f) {
		for (const v2f &direction : directions) {
			const v3opos_t candidate =
					position + v3opos_t(direction.X * distance * BS, 0.0f,
									   direction.Y * distance * BS);
			if (candidate.getDistanceFrom(m_lava_habitat_escape_origin) / BS <
							required_distance ||
					!hasGroundSupport(candidate) || isAvoidedAt(candidate) ||
					isDangerousAt(candidate) || isObjectAvoidedAt(candidate) ||
					collision_check_intersection(m_env, m_env->getGameDef(),
							aabb3f(box.MinEdge * BS, box.MaxEdge * BS),
							oposToV3f(candidate), this, m_prop.collideWithObjects))
				continue;
			const v3pos_t min = oposToPos(
					candidate + v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS),
					BS);
			const v3pos_t max = oposToPos(
					candidate + v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS),
					BS);
			bool clear = true;
			for (pos_t x = min.X; clear && x <= max.X; ++x)
				for (pos_t y = min.Y; clear && y <= max.Y; ++y)
					for (pos_t z = min.Z; clear && z <= max.Z; ++z) {
						const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
						if (node.getContent() == CONTENT_IGNORE) {
							clear = false;
						} else {
							const ContentFeatures &features = ndef->get(node);
							clear = !features.walkable &&
									features.damage_per_second <= 0 &&
									features.liquid_type == LIQUID_NONE &&
									itemgroup_get(features.groups, "lava") <= 0;
						}
					}
			if (!clear)
				continue;
			const float travel_distance =
					static_cast<float>(candidate.getDistanceFrom(position));
			if (travel_distance >= best_distance)
				continue;
			best_distance = travel_distance;
			m_comfort_goal = candidate;
			found = true;
		}
		if (found)
			break;
	}
	if (!found) {
		m_current_goal = "lava_habitat_exit_retry";
		if (isLogSelected(FmMobTraceFamily::Environment) && tracestream)
			tracestream << "[fm_mob] event=lava_habitat_exit state=retry species="
						<< m_init_name << " guid=" << getGUID() << " id=" << m_id
						<< " radius=" << habitat_radius << " reason=no_safe_candidate"
						<< std::endl;
		return true;
	}
	m_has_comfort_goal = true;
	m_comfort_goal_remaining = 30.0f;
	m_path.clear();
	m_path_retry_timer = 0.0f;
	m_current_goal = "lava_habitat_exit";
	if (isLogSelected(FmMobTraceFamily::Environment) && tracestream) {
		const v3pos_t target = oposToPos(m_comfort_goal, BS);
		tracestream << "[fm_mob] event=lava_habitat_exit state=target species="
					<< m_init_name << " guid=" << getGUID() << " id=" << m_id
					<< " target=" << target.X << ',' << target.Y << ',' << target.Z
					<< " distance=" << best_distance / BS << std::endl;
	}
	moveToward(m_comfort_goal, false, 1.0f);
	return true;
}
