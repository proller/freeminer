#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

float FmMobSAO::getWaterImmersion() const
{
	bool available = false;
	const float immersion = sampleWaterImmersion(getBasePosition(), &available);
	return available ? immersion : m_water_immersion;
}

bool FmMobSAO::hasWaterImmersionSample() const
{
	bool available = false;
	sampleWaterImmersion(getBasePosition(), &available);
	return available;
}

float FmMobSAO::sampleWaterImmersion(
		const v3opos_t &position, bool *available, float *liquid_heat_offset) const
{
	*available = false;
	if (liquid_heat_offset)
		*liquid_heat_offset = 0.0f;
	const aabb3f &box = m_prop.collisionbox;
	const v3pos_t min = oposToPos(
			position + v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS), BS);
	const v3pos_t max = oposToPos(
			position + v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS), BS);
	if (max.X < min.X || max.Y < min.Y || max.Z < min.Z || max.X - min.X > 15 ||
			max.Y - min.Y > 15 || max.Z - min.Z > 15)
		return 0.0f;
	std::size_t samples = 0;
	std::size_t submerged = 0;
	std::int64_t liquid_heat_sum = 0;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	for (pos_t x = min.X; x <= max.X; ++x)
		for (pos_t y = min.Y; y <= max.Y; ++y)
			for (pos_t z = min.Z; z <= max.Z; ++z) {
				const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE)
					return 0.0f;
				++samples;
				const ContentFeatures &features = ndef->get(node);
				const bool lava = itemgroup_get(features.groups, "lava") > 0;
				const bool matching_liquid =
						m_definition->swims_in_lava
								? lava
								: itemgroup_get(features.groups, "water") > 0 && !lava;
				if (features.liquid_type != LIQUID_NONE && matching_liquid) {
					++submerged;
					liquid_heat_sum += std::clamp(
							features.getGroup("fm_mob_liquid_heat"), -1000, 1000);
				}
			}
	*available = samples > 0;
	if (liquid_heat_offset && submerged > 0)
		*liquid_heat_offset = static_cast<float>(liquid_heat_sum) / submerged;
	return samples ? static_cast<float>(submerged) / samples : 0.0f;
}

bool FmMobSAO::seekPreferredWaterDepth(const v3opos_t &position)
{
	if ((!m_definition->swims && !m_definition->amphibious) || !usesWaterMovement() ||
			(m_definition->water_depth_seek_min <= 0.0f &&
					m_definition->water_depth_seek_max <= 0.0f))
		return false;

	float current_depth = 0.0f;
	if (!sampleWaterDepth(position, &current_depth)) {
		m_has_water_depth_goal = false;
		m_last_decision_failure = "water_depth_unknown";
		return false;
	}
	if (current_depth >= m_definition->water_depth_seek_min &&
			current_depth <= m_definition->water_depth_seek_max) {
		m_failed_water_depth_goals.clear();
		if (m_current_goal == "seek_water_depth") {
			m_path.clear();
			if (m_path_cancel)
				m_path_cancel->store(true, std::memory_order_relaxed);
			m_has_water_depth_goal = false;
		}
		return false;
	}
	if (m_has_water_depth_goal && m_path_failed) {
		const v3pos_t failed = oposToPos(m_water_depth_goal, BS);
		if (std::find(m_failed_water_depth_goals.begin(),
					m_failed_water_depth_goals.end(),
					failed) == m_failed_water_depth_goals.end()) {
			if (m_failed_water_depth_goals.size() >= 8)
				m_failed_water_depth_goals.erase(m_failed_water_depth_goals.begin());
			m_failed_water_depth_goals.push_back(failed);
		}
		m_path.clear();
		m_path_failed = false;
	}

	if (m_current_goal != "seek_water_depth") {
		cancelFoodAction("water_depth_seek");
		cancelMating();
		cancelHunt(false, "water_depth_safety");
		if (m_task_movement_status == "moving" || m_task_movement_status == "arrived") {
			m_task_movement_status = "interrupted";
			cancelTaskMovement();
			m_task_movement_status = "interrupted";
		}
	}
	m_current_goal = "seek_water_depth";
	float target_depth = 0.0f;
	const bool target_depth_valid = m_has_water_depth_goal &&
									canSwimAt(m_water_depth_goal, m_prop.collisionbox) &&
									sampleWaterDepth(m_water_depth_goal, &target_depth) &&
									target_depth >= m_definition->water_depth_seek_min &&
									target_depth <= m_definition->water_depth_seek_max;
	if (m_water_depth_seek_retry_remaining > 0.0f && target_depth_valid &&
			!m_path_failed) {
		moveToward(m_water_depth_goal, false, 1.0f);
		return true;
	}
	if (m_water_depth_seek_retry_remaining > 0.0f && !m_path_failed) {
		v3f velocity = getVelocity();
		velocity.X = velocity.Y = velocity.Z = 0.0f;
		setVelocity(velocity);
		return true;
	}
	m_water_depth_seek_retry_remaining = 1.5f;
	m_has_water_depth_goal = false;

	const float desired_depth = current_depth < m_definition->water_depth_seek_min
										? m_definition->water_depth_seek_min
										: m_definition->water_depth_seek_max;
	const opos_t desired_y = position.Y + (current_depth - desired_depth) * BS;
	const v3pos_t origin = oposToPos(position, BS);
	const aabb3f box = m_prop.collisionbox;
	const aabb3f scaled_box(box.MinEdge * BS, box.MaxEdge * BS);
	float best_distance = std::numeric_limits<float>::max();
	std::vector<v3opos_t> candidates;
	for (pos_t radius = 0; radius <= 4; ++radius) {
		for (pos_t dx = -radius; dx <= radius; ++dx) {
			for (pos_t dz = -radius; dz <= radius; ++dz) {
				if (std::max(std::abs(dx), std::abs(dz)) != radius)
					continue;
				for (pos_t dy = -2; dy <= 2; ++dy) {
					const v3pos_t node_pos = origin + v3pos_t(dx, 0, dz);
					v3opos_t candidate = intToFloat(node_pos, BS);
					candidate.Y = desired_y + dy * BS;
					candidates.push_back(candidate);
				}
			}
		}
	}
	constexpr std::size_t MAX_WATER_DEPTH_CANDIDATES = 48;
	const std::size_t sample_count =
			std::min(candidates.size(), MAX_WATER_DEPTH_CANDIDATES);
	for (std::size_t sample = 0; sample < sample_count; ++sample) {
		const std::size_t index =
				((2 * sample + 1) * candidates.size()) / (2 * sample_count);
		const v3opos_t &candidate = candidates[index];
		const v3pos_t candidate_node = oposToPos(candidate, BS);
		if (std::find(m_failed_water_depth_goals.begin(),
					m_failed_water_depth_goals.end(),
					candidate_node) != m_failed_water_depth_goals.end())
			continue;
		if (!canSwimAt(candidate, box) || isHardUnsafeAt(candidate) ||
				isObjectAvoidedAt(candidate))
			continue;
		float depth = 0.0f;
		if (!sampleWaterDepth(candidate, &depth) ||
				depth < m_definition->water_depth_seek_min ||
				depth > m_definition->water_depth_seek_max)
			continue;
		if (collision_check_intersection(m_env, m_env->getGameDef(), scaled_box,
					oposToV3f(candidate), this, m_prop.collideWithObjects))
			continue;
		if (m_definition->home_radius > 0.0f && m_has_home &&
				candidate.getDistanceFrom(intToFloat(m_home_position, BS)) >
						m_definition->home_radius * BS)
			continue;
		const float distance = static_cast<float>(candidate.getDistanceFrom(position));
		if (distance < best_distance) {
			best_distance = distance;
			m_water_depth_goal = candidate;
			m_has_water_depth_goal = true;
		}
	}

	if (!m_has_water_depth_goal) {
		m_last_decision_failure = "water_depth_no_endpoint";
		v3f velocity = getVelocity();
		velocity.X = velocity.Y = velocity.Z = 0.0f;
		setVelocity(velocity);
		return true;
	}
	moveToward(m_water_depth_goal, false, 1.0f);
	return true;
}

bool FmMobSAO::sampleWaterDepth(const v3opos_t &position, float *depth)
{
	*depth = 0.0f;
	v3opos_t center = position;
	center.Y +=
			(m_prop.collisionbox.MinEdge.Y + m_prop.collisionbox.MaxEdge.Y) * 0.5f * BS;
	const v3pos_t center_node = oposToPos(center, BS);
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	auto is_water = [ndef](const MapNode &node) {
		const ContentFeatures &features = ndef->get(node);
		return features.liquid_type != LIQUID_NONE &&
			   itemgroup_get(features.groups, "water") > 0 &&
			   itemgroup_get(features.groups, "lava") <= 0;
	};
	MapNode upper = m_env->getMap().getNodeTry(center_node);
	if (upper.getContent() == CONTENT_IGNORE)
		return false;
	if (!is_water(upper))
		return true;
	pos_t surface_node_y = center_node.Y;
	for (pos_t offset = 1; offset <= FM_MOB_WATER_DEPTH_SAMPLE_NODES; ++offset) {
		const pos_t y = center_node.Y + offset;
		upper = m_env->getMap().getNodeTry(v3pos_t(center_node.X, y, center_node.Z));
		if (upper.getContent() == CONTENT_IGNORE)
			return false;
		if (!is_water(upper))
			break;
		surface_node_y = y;
		if (offset == FM_MOB_WATER_DEPTH_SAMPLE_NODES) {
			*depth = static_cast<float>(FM_MOB_WATER_DEPTH_SAMPLE_NODES);
			return true;
		}
	}
	const MapNode surface_node = m_env->getMap().getNodeTry(
			v3pos_t(center_node.X, surface_node_y, center_node.Z));
	const ContentFeatures &surface_features = ndef->get(surface_node);
	float level = 1.0f;
	if (surface_features.liquid_type != LIQUID_SOURCE) {
		const u8 max_level = surface_node.getMaxLevel(ndef);
		if (max_level == 0)
			return false;
		level = static_cast<float>(std::min(surface_node.getLevel(ndef), max_level)) /
				max_level;
	}
	const float surface_y = static_cast<float>(surface_node_y) - 0.5f + level;
	*depth = std::clamp(surface_y - static_cast<float>(center.Y / BS), 0.0f,
			static_cast<float>(FM_MOB_WATER_DEPTH_SAMPLE_NODES));
	return true;
}

FmMobSAO::ContactStateSample FmMobSAO::sampleContactState(const v3opos_t &position,
		bool sample_water, bool sample_lava, bool sample_contact,
		bool stop_on_invalid_water, bool sample_navigation)
{
	ContactStateSample result;
	const aabb3f &box = m_prop.collisionbox;
	const v3pos_t min = oposToPos(
			position + v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS), BS);
	const v3pos_t max = oposToPos(
			position + v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS), BS);
	if (max.X < min.X || max.Y < min.Y || max.Z < min.Z || max.X - min.X > 15 ||
			max.Y - min.Y > 15 || max.Z - min.Z > 15)
		return result;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	result.water_navigable = sample_navigation;
	std::size_t samples = 0;
	std::size_t submerged = 0;
	std::int64_t liquid_heat_sum = 0;
	float node_contact_damage = 0.0f;
	for (pos_t x = min.X; x <= max.X; ++x)
		for (pos_t y = min.Y; y <= max.Y; ++y)
			for (pos_t z = min.Z; z <= max.Z; ++z) {
				const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE) {
					result.water_navigable = false;
					return result;
				}
				++samples;
				const ContentFeatures &features = ndef->get(node);
				const bool lava = (sample_water || sample_lava || sample_navigation) &&
								  itemgroup_get(features.groups, "lava") > 0;
				if (sample_lava && lava)
					result.lava_contact = true;
				if (sample_contact)
					node_contact_damage = std::max(node_contact_damage,
							static_cast<float>(features.damage_per_second));
				if (sample_water || sample_navigation) {
					const bool matching_liquid =
							m_definition->swims_in_lava
									? lava
									: itemgroup_get(features.groups, "water") > 0 &&
											  !lava;
					if (sample_navigation) {
						const bool immune_lava_damage =
								m_definition->swims_in_lava &&
								m_definition->contact_damage_immune && lava;
						if (features.walkable ||
								(features.damage_per_second > 0 && !immune_lava_damage) ||
								features.liquid_type == LIQUID_NONE || !matching_liquid) {
							result.water_navigable = false;
							if (stop_on_invalid_water)
								return result;
						}
					}
					if (sample_water && features.liquid_type != LIQUID_NONE &&
							matching_liquid) {
						++submerged;
						liquid_heat_sum += std::clamp(
								features.getGroup("fm_mob_liquid_heat"), -1000, 1000);
					}
				}
			}
	result.water_available = !sample_water || samples > 0;
	result.contact_available = !sample_contact || samples > 0;
	if (sample_water && samples > 0) {
		result.immersion = static_cast<float>(submerged) / samples;
		if (submerged > 0)
			result.liquid_heat_offset = static_cast<float>(liquid_heat_sum) / submerged;
	}
	if (sample_contact && samples > 0)
		result.node_contact_damage = node_contact_damage;
	return result;
}

bool FmMobSAO::sampleNearbyLava(pos_t radius, bool *available)
{
	*available = false;
	if (radius <= 0 || radius > 8)
		return false;
	const v3pos_t center = oposToPos(getBasePosition(), BS);
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	const s64 radius_squared = static_cast<s64>(radius) * radius;
	for (pos_t x = -radius; x <= radius; ++x)
		for (pos_t y = -radius; y <= radius; ++y)
			for (pos_t z = -radius; z <= radius; ++z) {
				if (static_cast<s64>(x) * x + static_cast<s64>(y) * y +
								static_cast<s64>(z) * z >
						radius_squared)
					continue;
				const MapNode node =
						m_env->getMap().getNodeTry(center + v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE)
					return false;
				if (itemgroup_get(ndef->get(node).groups, "lava") > 0) {
					*available = true;
					return true;
				}
			}
	*available = true;
	return false;
}

bool FmMobSAO::sampleHeatAt(const v3pos_t &position, float *heat)
{
	return m_env->getMobEnvironment().sampleMobHeat(position, heat);
}

bool FmMobSAO::seekBreathableWaterSurface(const v3opos_t &position)
{
	if (!m_definition->swims)
		return false;
	const v3pos_t origin = oposToPos(position, BS);
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	float best_distance = std::numeric_limits<float>::max();
	v3opos_t target;
	bool found = false;
	for (pos_t dx = -4; dx <= 4; ++dx)
		for (pos_t dy = -4; dy <= 4; ++dy)
			for (pos_t dz = -4; dz <= 4; ++dz) {
				const v3pos_t node_pos = origin + v3pos_t(dx, dy, dz);
				const MapNode node = m_env->getMap().getNodeTry(node_pos);
				if (node.getContent() == CONTENT_IGNORE)
					continue;
				const ContentFeatures &features = ndef->get(node);
				if (features.liquid_type == LIQUID_NONE || features.walkable ||
						itemgroup_get(features.groups, "water") <= 0 ||
						itemgroup_get(features.groups, "lava") > 0 ||
						!canSwimAt(intToFloat(node_pos, BS), m_prop.collisionbox))
					continue;
				bool breathable = false;
				for (pos_t head_y = 1; head_y <= 5 && !breathable; ++head_y) {
					const MapNode head =
							m_env->getMap().getNodeTry(node_pos + v3pos_t(0, head_y, 0));
					if (head.getContent() == CONTENT_IGNORE)
						break;
					const ContentFeatures &head_features = ndef->get(head);
					breathable =
							(m_definition->breathes_in_air &&
									head_features.liquid_type == LIQUID_NONE &&
									head_features.drowning == 0) ||
							(m_definition->breathes_in_water &&
									head_features.liquid_type != LIQUID_NONE &&
									itemgroup_get(head_features.groups, "water") > 0 &&
									itemgroup_get(head_features.groups, "lava") <= 0);
				}
				if (!breathable)
					continue;
				const v3opos_t candidate = intToFloat(node_pos, BS);
				const float distance =
						static_cast<float>(position.getDistanceFrom(candidate));
				if (distance < best_distance) {
					best_distance = distance;
					target = candidate;
					found = true;
				}
			}
	if (!found)
		return false;
	const v3pos_t goal = oposToPos(target, BS);
	if (!m_has_breath_escape_goal || m_breath_escape_goal_is_ground ||
			m_breath_escape_goal != goal) {
		m_path.clear();
		m_path_retry_timer = 0.0f;
	}
	m_breath_escape_goal = goal;
	m_has_breath_escape_goal = true;
	m_breath_escape_goal_is_ground = false;
	m_breath_escape_has_water_approach = false;
	moveToward(target, false, 1.0f);
	m_current_goal = "seek_air";
	return true;
}

bool FmMobSAO::seekBreathableGroundExit(
		const v3opos_t &position, v3pos_t *ground_goal, v3pos_t *water_approach_out)
{
	if (!m_definition->breathes_in_air && !m_definition->hunt_shore_pursuit)
		return false;
	const bool swimmer = m_definition->swims;
	auto feet = position;
	feet.Y += (m_prop.collisionbox.MinEdge.Y + 0.5f) * BS;
	const v3pos_t start = oposToPos(feet, BS);
	const aabb3f &box = m_prop.collisionbox;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	float best_distance = std::numeric_limits<float>::max();
	v3opos_t target;
	v3pos_t target_water_approach;
	bool found = false;
	for (pos_t radius = 0; radius <= 6; ++radius) {
		for (pos_t dx = -radius; dx <= radius; ++dx)
			for (pos_t dz = -radius; dz <= radius; ++dz) {
				if (std::max(std::abs(dx), std::abs(dz)) != radius)
					continue;
				for (pos_t dy = 3; dy >= -4; --dy) {
					const v3pos_t node_pos = start + v3pos_t(dx, dy, dz);
					v3opos_t candidate = intToFloat(node_pos, BS);
					// Resolve the collision-box standing height at this node's
					// floor rather than dragging along a fractional swimming height.
					if (!mobFindStandingHeight(m_env->getMap(), candidate, box,
								node_pos.Y - 1, &candidate))
						continue;
					if (!hasGroundSupport(candidate) || isHardUnsafeAt(candidate))
						continue;
					const v3pos_t min =
							oposToPos(candidate + v3opos_t::from(box.MinEdge) * BS +
											  v3opos_t(0.01f * BS),
									BS);
					const v3pos_t max =
							oposToPos(candidate + v3opos_t::from(box.MaxEdge) * BS -
											  v3opos_t(0.01f * BS),
									BS);
					bool clear = true;
					for (pos_t x = min.X; clear && x <= max.X; ++x)
						for (pos_t y = min.Y; clear && y <= max.Y; ++y)
							for (pos_t z = min.Z; clear && z <= max.Z; ++z) {
								const MapNode body =
										m_env->getMap().getNodeTry(v3pos_t(x, y, z));
								if (body.getContent() == CONTENT_IGNORE ||
										ndef->get(body).liquid_type != LIQUID_NONE ||
										itemgroup_get(ndef->get(body).groups, "lava") > 0)
									clear = false;
							}
					// A support can share a voxel with the mob's shallow collision box.
					// Use actual node collision shapes rather than rejecting every
					// walkable voxel as a blocked destination.
					if (clear) {
						aabb3f collision_box = box;
						collision_box.MinEdge *= BS;
						collision_box.MaxEdge *= BS;
						clear = !collision_check_intersection(m_env, m_env->getGameDef(),
								collision_box, oposToV3f(candidate), this,
								m_prop.collideWithObjects);
					}
					if (!clear)
						continue;
					std::vector<v3pos_t> protection_positions;
					for (pos_t x = min.X; x <= max.X; ++x)
						for (pos_t y = min.Y; y <= max.Y; ++y)
							for (pos_t z = min.Z; z <= max.Z; ++z)
								protection_positions.emplace_back(x, y, z);
					for (pos_t x : {min.X, max.X})
						for (pos_t z : {min.Z, max.Z}) {
							const v3pos_t perimeter(x, node_pos.Y - 1, z);
							if (std::find(protection_positions.begin(),
										protection_positions.end(),
										perimeter) == protection_positions.end())
								protection_positions.push_back(perimeter);
						}
					std::vector<bool> protection_results;
					m_env->getScriptIface()->fm_mob_AreProtected(
							protection_positions, &protection_results);
					const bool protected_bank = std::any_of(protection_results.begin(),
							protection_results.end(),
							[](bool is_protected) { return is_protected; });
					if (protected_bank)
						continue;
					const v3pos_t ground_goal = oposToPos(candidate, BS);
					const auto ground_failed = [&] {
						return std::any_of(m_failed_breath_escape_goals.begin(),
								m_failed_breath_escape_goals.end(),
								[&](const FailedBreathExit &failure) {
									return failure.ground == ground_goal &&
										   !failure.has_water_approach;
								});
					};
					if (!swimmer && ground_failed())
						continue;
					const v3opos_t head = candidate + v3opos_t(0, box.MaxEdge.Y * BS, 0);
					const MapNode head_node =
							m_env->getMap().getNodeTry(oposToPos(head, BS));
					if (head_node.getContent() == CONTENT_IGNORE)
						continue;
					const ContentFeatures &head_features = ndef->get(head_node);
					if (head_features.liquid_type != LIQUID_NONE ||
							head_features.drowning > 0)
						continue;
					const float distance =
							static_cast<float>(position.getDistanceFrom(candidate));
					v3pos_t water_approach;
					float route_distance = distance;
					if (swimmer) {
						const std::array<v3pos_t, 8> water_offsets = {v3pos_t(1, 0, 0),
								v3pos_t(-1, 0, 0), v3pos_t(0, 0, 1), v3pos_t(0, 0, -1),
								v3pos_t(1, 0, 1), v3pos_t(1, 0, -1), v3pos_t(-1, 0, 1),
								v3pos_t(-1, 0, -1)};
						float best_approach_distance = std::numeric_limits<float>::max();
						for (const v3pos_t &offset : water_offsets)
							for (pos_t water_y = -1; water_y <= 1; ++water_y) {
								const v3pos_t approach =
										node_pos + offset + v3pos_t(0, water_y, 0);
								if (std::any_of(m_failed_breath_escape_goals.begin(),
											m_failed_breath_escape_goals.end(),
											[&](const FailedBreathExit &failure) {
												return failure.ground == ground_goal &&
													   (!failure.has_water_approach ||
															   failure.water_approach ==
																	   approach);
											}))
									continue;
								const v3opos_t water_target = intToFloat(approach, BS);
								// Ground safety deliberately rejects deep water. Use water-specific checks
								// for the approach to this safe, unprotected bank.
								if (!canNavigateWaterAt(water_target, box, true) ||
										isObjectAvoidedAt(water_target) ||
										!canSwimAt(water_target, box))
									continue;
								const float approach_to_bank = static_cast<float>(
										water_target.getDistanceFrom(candidate));
								if (approach_to_bank > 1.75f * BS)
									continue;
								const float shore_rise =
										std::max(0.75f,
												std::max(m_prop.stepheight,
														m_definition->jump_height)) *
										BS;
								const float shore_drop =
										std::min(getMovementDropHeight(), 4.0f) * BS;
								const float shore_delta = candidate.Y - water_target.Y;
								if (shore_delta > shore_rise || shore_delta < -shore_drop)
									continue;
								const float total_distance =
										static_cast<float>(
												position.getDistanceFrom(water_target)) +
										approach_to_bank;
								if (total_distance < best_approach_distance) {
									best_approach_distance = total_distance;
									water_approach = approach;
								}
							}
						if (best_approach_distance == std::numeric_limits<float>::max())
							continue;
						route_distance = best_approach_distance;
					}
					if (route_distance < best_distance) {
						best_distance = route_distance;
						target = candidate;
						target_water_approach = water_approach;
						found = true;
					}
				}
			}
		if (found)
			break;
	}
	if (!found)
		return false;
	const v3pos_t goal = oposToPos(target, BS);
	if (ground_goal && water_approach_out) {
		*ground_goal = goal;
		*water_approach_out = target_water_approach;
		return true;
	}
	if (!m_has_breath_escape_goal || !m_breath_escape_goal_is_ground ||
			m_breath_escape_goal != goal) {
		m_path.clear();
		m_path_retry_timer = 0.0f;
	}
	m_breath_escape_goal = goal;
	m_has_breath_escape_goal = true;
	m_breath_escape_ground_position = target;
	m_breath_escape_goal_is_ground = true;
	m_breath_escape_has_water_approach = swimmer;

	if (swimmer) {
		m_breath_escape_water_approach = target_water_approach;
		moveToward(intToFloat(target_water_approach, BS), false, 1.0f);
	} else {
		moveToward(target, false, 1.2f);
	}
	m_current_goal = "seek_air";
	return true;
}

bool FmMobSAO::seekSafeWater()
{
	if (!m_definition->breathes_in_water)
		return false;
	const auto remember_failed_goal = [this] {
		if (m_failed_water_rescue_goals.size() >= 8)
			m_failed_water_rescue_goals.clear();
		if (m_has_water_path_goal)
			m_failed_water_rescue_goals.push_back(m_water_path_goal);
		m_has_water_path_goal = false;
		m_has_water_rescue_goal = false;
		m_path.clear();
		m_path_failed = false;
		m_path_retry_timer = 0.0f;
	};
	if ((m_has_water_rescue_goal || m_has_water_path_goal) && m_path_failed)
		remember_failed_goal();
	if (m_has_water_rescue_goal) {
		const v3opos_t bank = intToFloat(m_water_rescue_goal, BS);
		if (getBasePosition().getDistanceFrom(bank) > 0.75f * BS) {
			moveToward(bank, false, 1.2f);
			m_current_goal = "seek_water";
			return true;
		}
		m_has_water_rescue_goal = false;
		m_path.clear();
		m_path_retry_timer = 0.0f;
	}
	if (m_has_water_path_goal) {
		const v3opos_t water = intToFloat(m_water_path_goal, BS);
		if (!canSwimAt(water, m_prop.collisionbox)) {
			remember_failed_goal();
		} else {
			moveToward(water, false, 1.2f);
			m_current_goal = "seek_water";
			return true;
		}
	}
	if (m_water_rescue_search_remaining > 0.0f)
		return false;
	m_water_rescue_search_remaining = 1.0f;
	if (m_failed_water_rescue_goals.size() >= 8)
		m_failed_water_rescue_goals.clear();
	const v3pos_t origin = oposToPos(getBasePosition(), BS);
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	const pos_t max_shore_rise = static_cast<pos_t>(
			std::clamp(static_cast<int>(std::ceil(
							   std::max(m_prop.stepheight, m_definition->jump_height))),
					1, 4));
	const pos_t max_shore_drop = static_cast<pos_t>(
			std::clamp(static_cast<int>(std::ceil(getMovementDropHeight())), 0, 4));
	unsigned int bank_candidates_examined = 0;
	constexpr unsigned int MAX_BANK_CANDIDATES = 512;
	constexpr pos_t MAX_BANK_SEARCH_RADIUS = 10;
	const v3pos_t bank_offsets[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1},
			{1, 0, 1}, {1, 0, -1}, {-1, 0, 1}, {-1, 0, -1}};
	const std::size_t bank_height_count =
			static_cast<std::size_t>(max_shore_drop + max_shore_rise + 1);
	for (pos_t radius = 0; radius <= MAX_BANK_SEARCH_RADIUS; ++radius) {
		float best_distance = std::numeric_limits<float>::max();
		v3pos_t best_water;
		v3pos_t best_bank;
		bool found = false;
		std::vector<v3pos_t> water_candidates;
		for (pos_t dx = -radius; dx <= radius; ++dx)
			for (pos_t dz = -radius; dz <= radius; ++dz) {
				if (std::max(std::abs(dx), std::abs(dz)) != radius)
					continue;
				for (pos_t dy = -3; dy <= 3; ++dy) {
					const v3pos_t water_pos = origin + v3pos_t(dx, dy, dz);
					if (std::find(m_failed_water_rescue_goals.begin(),
								m_failed_water_rescue_goals.end(),
								water_pos) != m_failed_water_rescue_goals.end())
						continue;
					const MapNode water_node = m_env->getMap().getNodeTry(water_pos);
					if (water_node.getContent() == CONTENT_IGNORE ||
							ndef->get(water_node).liquid_type == LIQUID_NONE ||
							itemgroup_get(ndef->get(water_node).groups, "water") <= 0)
						continue;
					water_candidates.push_back(water_pos);
				}
			}
		const std::size_t combinations =
				water_candidates.size() * std::size(bank_offsets) * bank_height_count;
		const unsigned int rings_left =
				static_cast<unsigned int>(MAX_BANK_SEARCH_RADIUS - radius + 1);
		const unsigned int remaining_budget =
				MAX_BANK_CANDIDATES - bank_candidates_examined;
		if (remaining_budget == 0)
			break;
		const std::size_t ring_budget =
				std::max<std::size_t>(1, remaining_budget / rings_left);
		const std::size_t ring_samples = std::min(combinations, ring_budget);
		for (std::size_t sample = 0; sample < ring_samples; ++sample) {
			// Evenly sample this radius so one early shore direction cannot
			// consume the global budget before farther rings are considered.
			const std::size_t combination =
					((2 * sample + 1) * combinations) / (2 * ring_samples);
			const std::size_t bank_level = combination % bank_height_count;
			const std::size_t water_offset = combination / bank_height_count;
			const std::size_t offset_index = water_offset % std::size(bank_offsets);
			const std::size_t water_index = water_offset / std::size(bank_offsets);
			const v3pos_t water_pos = water_candidates[water_index];
			const v3opos_t water_target = intToFloat(water_pos, BS);
			++bank_candidates_examined;
			if (!canSwimAt(water_target, m_prop.collisionbox))
				continue;
			const pos_t bank_dy = static_cast<pos_t>(bank_level) - max_shore_drop;
			const v3pos_t bank_pos =
					water_pos + bank_offsets[offset_index] + v3pos_t(0, bank_dy, 0);
			v3opos_t bank = intToFloat(bank_pos, BS);
			if (!mobFindStandingHeight(m_env->getMap(), bank, m_prop.collisionbox,
						bank_pos.Y - 1, &bank) ||
					!hasGroundSupport(bank) || isHardUnsafeAt(bank) ||
					isObjectAvoidedAt(bank))
				continue;
			const float vertical_delta = bank.Y - water_target.Y;
			if (vertical_delta > max_shore_rise * BS ||
					vertical_delta < -max_shore_drop * BS)
				continue;
			const aabb3f &box = m_prop.collisionbox;
			const v3pos_t min = oposToPos(
					bank + v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS), BS);
			const v3pos_t max = oposToPos(
					bank + v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS), BS);
			bool clear = true;
			for (pos_t x = min.X; clear && x <= max.X; ++x)
				for (pos_t y = min.Y; clear && y <= max.Y; ++y)
					for (pos_t z = min.Z; clear && z <= max.Z; ++z) {
						const MapNode body = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
						if (body.getContent() == CONTENT_IGNORE) {
							clear = false;
						} else {
							const ContentFeatures &features = ndef->get(body);
							clear = !features.walkable &&
									features.liquid_type == LIQUID_NONE &&
									features.damage_per_second <= 0 &&
									itemgroup_get(features.groups, "lava") <= 0;
						}
					}
			if (!clear)
				continue;
			aabb3f collisionbox = box;
			collisionbox.MinEdge *= BS;
			collisionbox.MaxEdge *= BS;
			if (collision_check_intersection(m_env, m_env->getGameDef(), collisionbox,
						oposToV3f(bank), this, m_prop.collideWithObjects))
				continue;
			const float distance =
					static_cast<float>(getBasePosition().getDistanceFrom(bank));
			if (distance < best_distance) {
				best_distance = distance;
				best_water = water_pos;
				best_bank = oposToPos(bank, BS);
				found = true;
			}
		}
		if (found) {
			m_water_path_goal = best_water;
			m_water_rescue_goal = best_bank;
			m_has_water_path_goal = true;
			m_has_water_rescue_goal = true;
			m_path.clear();
			m_path_retry_timer = 0.0f;
			moveToward(intToFloat(best_bank, BS), false, 1.2f);
			m_current_goal = "seek_water";
			return true;
		}
	}
	m_last_decision_failure = "no_safe_water";
	return false;
}

void FmMobSAO::updateBreathing(float dtime)
{
	if (m_definition->breath_max <= 0.0f &&
			!(m_definition->breathes_in_water && !m_definition->breathes_in_air))
		return;
	const bool was_seeking_air = m_seeking_air;
	const bool had_escape_goal = m_has_breath_escape_goal;
	const bool previous_escape_is_ground = m_breath_escape_goal_is_ground;
	const bool previous_has_water_approach = m_breath_escape_has_water_approach;
	const v3pos_t previous_escape_goal = m_breath_escape_goal;
	const v3pos_t previous_water_approach = m_breath_escape_water_approach;
	const bool water_only =
			m_definition->breathes_in_water && !m_definition->breathes_in_air;
	float immersion = m_water_immersion;
	bool immersion_available = false;
	if (water_only) {
		if (m_step_water_sampled) {
			immersion_available = m_step_water_available;
			immersion = m_step_water_immersion;
		} else {
			immersion = sampleWaterImmersion(getBasePosition(), &immersion_available);
		}
		if (immersion_available) {
			m_water_immersion = immersion;
			m_has_water_immersion = true;
		} else {
			m_has_water_immersion = false;
			return;
		}
	}
	if (water_only && immersion < 0.5f) {
		m_seeking_water = true;
		seekSafeWater();
	} else if (water_only) {
		m_seeking_water = false;
		m_has_water_rescue_goal = false;
		m_has_water_path_goal = false;
		m_failed_water_rescue_goals.clear();
		if (m_current_goal == "seek_water") {
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			setVelocity(velocity);
			m_path.clear();
			m_current_goal = "idle";
		}
	}
	const v3opos_t head =
			getBasePosition() + v3opos_t(0.0f, m_prop.collisionbox.MaxEdge.Y * BS, 0.0f);
	const v3pos_t head_pos = oposToPos(head, BS);
	const MapNode node = m_env->getMap().getNodeTry(head_pos);
	if (node.getContent() == CONTENT_IGNORE)
		return;
	const ContentFeatures &features = m_env->getGameDef()->ndef()->get(node);
	const bool water =
			features.liquid_type != LIQUID_NONE &&
			(m_definition->swims_in_lava
							? itemgroup_get(features.groups, "lava") > 0
							: itemgroup_get(features.groups, "water") > 0 &&
									  itemgroup_get(features.groups, "lava") <= 0);
	if (water_only) {
		if (immersion >= 0.5f) {
			m_out_of_water_elapsed = 0.0f;
			m_out_of_water_damage = 0.0f;
		} else {
			const float previous = m_out_of_water_elapsed;
			m_out_of_water_elapsed = std::min(604800.0f, m_out_of_water_elapsed + dtime);
			const float exposure =
					std::max(0.0f,
							m_out_of_water_elapsed - m_definition->out_of_water_grace) -
					std::max(0.0f, previous - m_definition->out_of_water_grace);
			if (exposure > 0.0f && m_definition->out_of_water_damage > 0.0f) {
				m_out_of_water_damage +=
						m_definition->out_of_water_damage * (1.0f - immersion) * exposure;
				const int damage = static_cast<int>(m_out_of_water_damage);
				if (damage > 0) {
					const float accumulated_exposure = m_out_of_water_damage;
					m_out_of_water_damage -= damage;
					const v3pos_t pos = oposToPos(getBasePosition(), BS);
					rememberHazard(pos, "out_of_water", damage);
					setHP(static_cast<s32>(getHP()) - damage,
							PlayerHPChangeReason(PlayerHPChangeReason::NODE_DAMAGE));
					if (isLogSelected(FmMobTraceFamily::Environment) && tracestream)
						tracestream
								<< "[fm_mob] event=environment_damage reason=out_of_water"
								<< " species=" << m_init_name << " guid=" << getGUID()
								<< " id=" << m_id << " seq=" << m_diag_decision_sequence
								<< " damage=" << damage
								<< " medium=land immersion=" << immersion
								<< " exposure_seconds=" << m_out_of_water_elapsed
								<< " accumulated_exposure=" << accumulated_exposure
								<< " pos=" << pos.X << ',' << pos.Y << ',' << pos.Z
								<< std::endl;
				}
			}
		}
	}
	if (m_definition->breath_max <= 0.0f)
		return;
	const bool breathable =
			(m_definition->breathes_in_water && water) ||
			(m_definition->breathes_in_air && features.liquid_type == LIQUID_NONE &&
					features.drowning == 0);
	const auto remember_failed_ground_exit = [this](const v3pos_t &water_approach,
													 bool has_water_approach) {
		const v3pos_t failed_goal = m_breath_escape_goal;
		auto previous = std::find_if(m_failed_breath_escape_goals.begin(),
				m_failed_breath_escape_goals.end(), [&](const FailedBreathExit &failure) {
					return failure.ground == failed_goal &&
						   failure.has_water_approach == has_water_approach &&
						   (!has_water_approach ||
								   failure.water_approach == water_approach);
				});
		if (previous != m_failed_breath_escape_goals.end())
			m_failed_breath_escape_goals.erase(previous);
		if (m_failed_breath_escape_goals.size() >= 8)
			m_failed_breath_escape_goals.erase(m_failed_breath_escape_goals.begin());
		m_failed_breath_escape_goals.push_back(
				{failed_goal, water_approach, has_water_approach, 15.0f});
	};
	m_breathable_head = breathable;
	if (breathable) {
		m_breath_remaining = std::min(m_definition->breath_max,
				m_breath_remaining + m_definition->breath_recovery * dtime);
		m_seeking_air =
				m_seeking_air && m_breath_remaining <= m_definition->breath_max * 0.8f;
		if (m_current_goal == "seek_air") {
			setVelocity(v3f(0.0f, 0.0f, 0.0f));
			m_path.clear();
			m_current_goal = m_seeking_air ? "breath_recover" : "idle";
		}
		if (!m_seeking_air) {
			m_breath_escape_search_remaining = 0.0f;
			m_has_breath_escape_goal = false;
			m_breath_escape_has_water_approach = false;
		}
		m_drowning_damage = 0.0f;
		return;
	}
	m_breath_remaining =
			std::max(0.0f, m_breath_remaining - m_definition->breath_drain * dtime);
	m_seeking_air = m_breath_remaining <= m_definition->breath_max * 0.35f;
	if (m_seeking_air && !was_seeking_air &&
			isLogSelected(FmMobTraceFamily::Environment) && tracestream) {
		const v3pos_t pos = oposToPos(getBasePosition(), BS);
		tracestream << "[fm_mob] event=breath_depleted reason=escape_threshold"
					<< " species=" << m_init_name << " guid=" << getGUID()
					<< " id=" << m_id << " seq=" << m_diag_decision_sequence
					<< " breath=" << m_breath_remaining
					<< " breath_max=" << m_definition->breath_max
					<< " immersion=" << immersion << " pos=" << pos.X << ',' << pos.Y
					<< ',' << pos.Z << std::endl;
	}
	if (m_seeking_air && !m_seeking_water && m_breath_escape_search_remaining <= 0.0f) {
		m_breath_escape_search_remaining = 0.5f;
		const v3opos_t escape_target = m_breath_escape_goal_is_ground
											   ? m_breath_escape_ground_position
											   : intToFloat(m_breath_escape_goal, BS);
		bool has_escape = false;
		if (m_has_breath_escape_goal) {
			if (m_path_failed) {
				if (m_breath_escape_goal_is_ground)
					remember_failed_ground_exit(m_breath_escape_water_approach,
							m_breath_escape_has_water_approach);
				m_has_breath_escape_goal = false;
				m_breath_escape_has_water_approach = false;
				m_path.clear();
			} else if (m_breath_escape_has_water_approach) {
				const v3opos_t water_target =
						intToFloat(m_breath_escape_water_approach, BS);
				if (!canSwimAt(water_target, m_prop.collisionbox)) {
					remember_failed_ground_exit(m_breath_escape_water_approach, true);
					m_has_breath_escape_goal = false;
					m_breath_escape_has_water_approach = false;
					m_path.clear();
				} else if (getBasePosition().getDistanceFrom(water_target) > 0.75f * BS) {
					moveToward(water_target, false, 1.0f);
					has_escape = true;
				} else {
					m_breath_escape_has_water_approach = false;
					m_path.clear();
					m_path_retry_timer = 0.0f;
					moveToward(escape_target, false, 1.0f);
					has_escape = true;
				}
			} else {
				const v3opos_t target = escape_target;
				const float reach = m_definition->swims && m_breath_escape_goal_is_ground
											? 0.35f * BS
											: 1.25f * BS;
				if (getBasePosition().getDistanceFrom(target) <= reach) {
					if (m_definition->swims && m_breath_escape_goal_is_ground &&
							!breathable)
						remember_failed_ground_exit({}, false);
					m_has_breath_escape_goal = false;
					m_path.clear();
				} else {
					moveToward(
							target, false, m_breath_escape_goal_is_ground ? 1.2f : 1.0f);
					has_escape = true;
				}
			}
		}
		// Try a legal bank before testing a nearby water surface. A failed water
		// probe must not consume the escape window when a shore is reachable.
		if (!has_escape && m_definition->breathes_in_air)
			has_escape = seekBreathableGroundExit(getBasePosition());
		if (!has_escape && m_definition->swims)
			has_escape = seekBreathableWaterSurface(getBasePosition());
		if (has_escape)
			m_current_goal = "seek_air";
		const bool escape_target_changed =
				!had_escape_goal || m_breath_escape_goal != previous_escape_goal ||
				m_breath_escape_goal_is_ground != previous_escape_is_ground ||
				m_breath_escape_has_water_approach != previous_has_water_approach ||
				(m_breath_escape_has_water_approach &&
						m_breath_escape_water_approach != previous_water_approach);
		if (has_escape &&
				(escape_target_changed || (!was_seeking_air && m_seeking_air)) &&
				isLogSelected(FmMobTraceFamily::Environment) && tracestream) {
			const v3pos_t target = m_breath_escape_goal;
			const v3pos_t pos = oposToPos(getBasePosition(), BS);
			tracestream << "[fm_mob] event=breath_escape_selected reason=breath_critical"
						<< " species=" << m_init_name << " guid=" << getGUID()
						<< " id=" << m_id << " seq=" << m_diag_decision_sequence
						<< " mode="
						<< (m_breath_escape_goal_is_ground ? "ground" : "water")
						<< " breath=" << m_breath_remaining << " immersion=" << immersion
						<< " start=" << pos.X << ',' << pos.Y << ',' << pos.Z
						<< " target=" << target.X << ',' << target.Y << ',' << target.Z
						<< std::endl;
		}
	}
	if (m_seeking_air && !m_seeking_water && !m_definition->breathes_in_water &&
			m_definition->swims && m_current_goal != "seek_air") {
		v3f velocity = getVelocity();
		velocity.Y = std::max(velocity.Y, std::max(m_walk_speed, 1.0f) * BS);
		setVelocity(velocity);
		m_current_goal = "seek_air";
	}
	if (m_breath_remaining > 0.0f)
		return;
	const float damage_rate = std::max(
			m_definition->drowning_damage, static_cast<float>(features.drowning) * 0.5f);
	if (damage_rate <= 0.0f)
		return;
	m_drowning_damage += damage_rate * dtime;
	const int damage = static_cast<int>(m_drowning_damage);
	if (damage > 0) {
		m_drowning_damage -= damage;
		rememberHazard(oposToPos(getBasePosition(), BS), "drowning", damage);
		setHP(static_cast<s32>(getHP()) - damage,
				PlayerHPChangeReason(PlayerHPChangeReason::NODE_DAMAGE));
		if (isLogSelected(FmMobTraceFamily::Environment) && tracestream) {
			const v3pos_t pos = oposToPos(getBasePosition(), BS);
			tracestream << "[fm_mob] event=environment_damage reason=drowning"
						<< " species=" << m_init_name << " guid=" << getGUID()
						<< " id=" << m_id << " seq=" << m_diag_decision_sequence
						<< " damage=" << damage << " medium=" << (water ? "water" : "air")
						<< " breath=" << m_breath_remaining << " rate=" << damage_rate
						<< " immersion=" << immersion << " pos=" << pos.X << ',' << pos.Y
						<< ',' << pos.Z << std::endl;
		}
	}
}
