#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

bool FmMobSAO::canWalkToward(const v3f &direction)
{
	const bool walking_to_shore = isWalkingToShore();
	const bool swimming = usesWaterMovement() && !walking_to_shore;
	if (m_definition->amphibious && !m_seeking_water && !walking_to_shore) {
		const v3opos_t candidate =
				getBasePosition() + v3opos_t::from(direction) * (BS * 0.6f);
		if (isHardUnsafeAt(candidate) || isObjectAvoidedAt(candidate))
			return false;
		if (canSwimAt(candidate, m_prop.collisionbox))
			return true;
		if (!hasGroundSupport(candidate))
			return false;
		aabb3f collisionbox = m_prop.collisionbox;
		collisionbox.MinEdge *= BS;
		collisionbox.MaxEdge *= BS;
		return !collision_check_intersection(m_env, m_env->getGameDef(), collisionbox,
				oposToV3f(candidate), this, m_prop.collideWithObjects);
	}
	if (swimming) {
		const v3opos_t candidate =
				getBasePosition() + v3opos_t::from(direction) * (BS * 0.6f);
		return !isObjectAvoidedAt(candidate) &&
			   canNavigateWaterAt(candidate, m_prop.collisionbox, false);
	}
	if (m_seeking_water || walking_to_shore) {
		v3opos_t candidate = getBasePosition() + v3opos_t(direction.X * BS * 0.6f, 0,
														 direction.Z * BS * 0.6f);
		if (walking_to_shore)
			mobFindStandingHeight(m_env->getMap(), candidate, m_prop.collisionbox,
					oposToPos(candidate, BS).Y - 1, &candidate);
		// A shoreline transition can straddle a liquid body and the validated
		// bank. Resolve that partial contact against the selected standing height
		// before trying a fully waterborne or a fully grounded step.
		if (walking_to_shore && m_definition->swims && m_breath_escape_goal_is_ground &&
				candidate.getDistanceFrom(m_breath_escape_ground_position) <=
						1.75f * BS &&
				hasGroundSupport(m_breath_escape_ground_position) &&
				getBasePosition().Y >= m_breath_escape_ground_position.Y &&
				getBasePosition().Y - m_breath_escape_ground_position.Y <=
						getMovementDropHeight() * BS &&
				!isObjectAvoidedAt(m_breath_escape_ground_position)) {
			candidate = m_breath_escape_ground_position;
		}

		if (isAvoidedAt(candidate) || isObjectAvoidedAt(candidate))
			return false;
		const aabb3f &box = m_prop.collisionbox;
		const v3pos_t min = oposToPos(
				candidate + v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS), BS);
		const v3pos_t max = oposToPos(
				candidate + v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS), BS);
		bool has_support = hasGroundSupport(candidate);
		bool touches_water = false;
		const NodeDefManager *ndef = m_env->getGameDef()->ndef();
		for (pos_t x = min.X; x <= max.X; ++x)
			for (pos_t y = min.Y; y <= max.Y; ++y)
				for (pos_t z = min.Z; z <= max.Z; ++z) {
					const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
					if (node.getContent() == CONTENT_IGNORE)
						return false;
					const ContentFeatures &features = ndef->get(node);
					if (features.damage_per_second > 0 || features.walkable ||
							itemgroup_get(features.groups, "lava") > 0 ||
							(features.liquid_type != LIQUID_NONE &&
									!mobIsShallowGroundWater(m_env->getMap(),
											v3pos_t(x, y, z), node, features)))
						return false;
					touches_water |= features.liquid_type != LIQUID_NONE &&
									 itemgroup_get(features.groups, "water") > 0 &&
									 itemgroup_get(features.groups, "lava") <= 0;
				}
		if (!has_support && !touches_water)
			return false;
		aabb3f collisionbox = box;
		collisionbox.MinEdge *= BS;
		collisionbox.MaxEdge *= BS;
		return !collision_check_intersection(m_env, m_env->getGameDef(), collisionbox,
				oposToV3f(candidate), this, m_prop.collideWithObjects);
	}
	if (!m_prop.physical || m_is_flying)
		return true;
	const v3opos_t candidate = getBasePosition() + v3opos_t(direction.X * BS * 0.6f, 0,
														   direction.Z * BS * 0.6f);
	if (m_hunt_target_id != 0 && m_definition->hunt_cover_distance > 0.0f &&
			!hasHuntCoverAt(candidate))
		return false;
	if (isHardUnsafeAt(candidate) || isObjectAvoidedAt(candidate))
		return false;
	if (!hasGroundSupport(candidate)) {
		if (m_definition->drop_height != -1.0f)
			return false;
		// Unlimited drops still require loaded space at the edge.
		const v3opos_t below =
				candidate +
				v3opos_t(0, m_prop.collisionbox.MinEdge.Y * BS - 0.1f * BS, 0);
		if (m_env->getMap().getNodeTry(oposToPos(below, BS)).getContent() ==
				CONTENT_IGNORE)
			return false;
	}
	aabb3f collisionbox = m_prop.collisionbox;
	collisionbox.MinEdge *= BS;
	collisionbox.MaxEdge *= BS;
	return !collision_check_intersection(m_env, m_env->getGameDef(), collisionbox,
			oposToV3f(candidate), this, m_prop.collideWithObjects);
}

bool FmMobSAO::tryStartJump(const v3f &direction, std::optional<bool> *start_supported)
{
	if (!m_prop.physical || usesWaterMovement() || m_is_flying || m_is_jumping ||
			m_jump_cooldown > 0.0f || m_definition->jump_height < 0.25f || isAttached())
		return false;
	const bool supported = start_supported && start_supported->has_value()
								   ? start_supported->value()
								   : hasGroundSupport(getBasePosition());
	if (start_supported && !start_supported->has_value())
		*start_supported = supported;
	if (!supported)
		return false;
	v3f horizontal(direction.X, 0.0f, direction.Z);
	if (horizontal.getLengthSQ() < 0.001f)
		return false;
	horizontal.normalize();
	const float gravity = -getAcceleration().Y;
	if (!std::isfinite(gravity) || gravity < 0.5f * BS)
		return false;
	const v3opos_t origin = getBasePosition();
	const float width = std::max({std::abs(m_prop.collisionbox.MinEdge.X),
			std::abs(m_prop.collisionbox.MaxEdge.X),
			std::abs(m_prop.collisionbox.MinEdge.Z),
			std::abs(m_prop.collisionbox.MaxEdge.Z)});
	const float distance = std::clamp(0.75f + width, 0.75f, 2.0f);
	aabb3f collisionbox = m_prop.collisionbox;
	collisionbox.MinEdge *= BS;
	collisionbox.MaxEdge *= BS;
	// The shared intersection helper shrinks each side by 0.1 nodes. Offset
	// that tolerance here so small juvenile bodies still have a nonempty
	// swept volume and a ceiling cannot be skipped.
	// Retain a small horizontal tolerance for a body resting against a wall:
	// touching faces must not prevent the vertical part of an escape jump.
	collisionbox.MinEdge -= v3f(0.099f * BS, 0.09f * BS, 0.099f * BS);
	collisionbox.MaxEdge += v3f(0.099f * BS, 0.11f * BS, 0.099f * BS);
	auto clear = [&](const v3opos_t &pos) {
		return (m_hunt_target_id == 0 || m_definition->hunt_cover_distance <= 0.0f ||
					   hasHuntCoverAt(pos)) &&
			   !isAvoidedAt(pos) && !isObjectAvoidedAt(pos) && !isDangerousAt(pos) &&
			   !collision_check_intersection(m_env, m_env->getGameDef(), collisionbox,
					   oposToV3f(pos), this, m_prop.collideWithObjects);
	};
	for (float rise = 0.25f; rise <= m_definition->jump_height; rise += 0.25f) {
		v3opos_t landing = origin + v3opos_t(horizontal.X * distance * BS, rise * BS,
											horizontal.Z * distance * BS);
		if (!hasGroundSupport(landing) || isAvoidedAt(landing) ||
				isObjectAvoidedAt(landing) || !clear(landing))
			continue;
		const float apex = std::min(m_definition->jump_height, rise + 0.25f);
		if (apex < rise + 0.05f)
			continue;
		bool safe = true;
		for (float y = 0.2f; y < apex; y += 0.2f) {
			if (!clear(origin + v3opos_t(0, y * BS, 0))) {
				safe = false;
				break;
			}
		}
		for (float part = 0.0f; safe && part <= 1.0f; part += 0.2f) {
			const v3opos_t sample = origin + v3opos_t(horizontal.X * distance * part * BS,
													 (apex - 0.02f) * BS,
													 horizontal.Z * distance * part * BS);
			if (!clear(sample))
				safe = false;
		}
		if (!safe)
			continue;
		const float vertical_speed = std::sqrt(2.0f * gravity * apex * BS);
		m_jump_speed =
				std::max(m_walk_speed * BS, distance * BS * gravity / vertical_speed);
		m_jump_direction = horizontal;
		m_jump_landing = landing;
		m_jump_remaining = std::min(5.0f, 2.0f * vertical_speed / gravity + 1.0f);
		m_is_jumping = true;
		m_is_dropping = false;
		v3f velocity = getVelocity();
		velocity.Y = vertical_speed;
		setVelocity(velocity);
		m_last_decision_failure.clear();
		return true;
	}
	return false;
}

bool FmMobSAO::tryStartDrop(const v3f &direction, std::optional<bool> *start_supported)
{
	const float max_drop =
			m_ground_full_drop_retry
					? (m_definition->drop_height < 0.0f
									  ? static_cast<float>(FM_MOB_MAX_GROUND_DROP)
									  : std::min(m_definition->drop_height,
												static_cast<float>(
														FM_MOB_MAX_GROUND_DROP)))
					: getMovementDropHeight();
	if (!m_prop.physical || usesWaterMovement() || m_is_flying || m_is_jumping ||
			m_jump_cooldown > 0.0f || max_drop <= 0.0f || isAttached())
		return false;
	const bool supported = start_supported && start_supported->has_value()
								   ? start_supported->value()
								   : hasGroundSupport(getBasePosition());
	if (start_supported && !start_supported->has_value())
		*start_supported = supported;
	if (!supported || getAcceleration().Y >= -0.5f * BS)
		return false;
	v3f horizontal(direction.X, 0.0f, direction.Z);
	if (horizontal.getLengthSQ() < 0.001f)
		return false;
	horizontal.normalize();
	const v3opos_t origin = getBasePosition();
	const float width = std::max({std::abs(m_prop.collisionbox.MinEdge.X),
			std::abs(m_prop.collisionbox.MaxEdge.X),
			std::abs(m_prop.collisionbox.MinEdge.Z),
			std::abs(m_prop.collisionbox.MaxEdge.Z)});
	// The safety lookahead can trigger before the leading edge reaches the
	// ledge. Try the full clearance first, then shorter landings so a narrow
	// lower platform is not skipped by a large mob.
	const float min_distance = std::clamp(0.5f + width, 0.6f, 2.0f);
	const float max_distance = std::clamp(1.0f + 1.5f * width, min_distance, 2.0f);
	aabb3f collisionbox = m_prop.collisionbox;
	collisionbox.MinEdge *= BS;
	collisionbox.MaxEdge *= BS;
	collisionbox.MinEdge -= v3f(0.1f * BS, 0.09f * BS, 0.1f * BS);
	collisionbox.MaxEdge += v3f(0.1f * BS, 0.11f * BS, 0.1f * BS);
	auto clear = [&](const v3opos_t &pos) {
		const v3opos_t inset(0.01f * BS, 0.01f * BS, 0.01f * BS);
		const v3pos_t min = oposToPos(
				pos + v3opos_t::from(m_prop.collisionbox.MinEdge) * BS + inset, BS);
		const v3pos_t max = oposToPos(
				pos + v3opos_t::from(m_prop.collisionbox.MaxEdge) * BS - inset, BS);
		if (max.X < min.X || max.Y < min.Y || max.Z < min.Z || max.X - min.X > 15 ||
				max.Y - min.Y > 15 || max.Z - min.Z > 15)
			return false;
		for (pos_t x = min.X; x <= max.X; ++x)
			for (pos_t y = min.Y; y <= max.Y; ++y)
				for (pos_t z = min.Z; z <= max.Z; ++z) {
					const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
					if (node.getContent() == CONTENT_IGNORE)
						return false;
					if (std::binary_search(m_avoid_node_ids.begin(),
								m_avoid_node_ids.end(), node.getContent()))
						return false;
					const ContentFeatures &features =
							m_env->getGameDef()->ndef()->get(node);
					if (features.damage_per_second > 0 ||
							itemgroup_get(features.groups, "lava") > 0 ||
							features.liquid_type != LIQUID_NONE)
						return false;
				}
		return (m_hunt_target_id == 0 || m_definition->hunt_cover_distance <= 0.0f ||
					   hasHuntCoverAt(pos)) &&
			   !isAvoidedAt(pos) && !isDangerousAt(pos) && !isObjectAvoidedAt(pos) &&
			   !collision_check_intersection(m_env, m_env->getGameDef(), collisionbox,
					   oposToV3f(pos), this, m_prop.collideWithObjects);
	};
	const int min_distance_steps = static_cast<int>(std::ceil(min_distance * 5.0f));
	const int max_distance_steps = static_cast<int>(std::floor(max_distance * 5.0f));
	for (int distance_steps = max_distance_steps; distance_steps >= min_distance_steps;
			--distance_steps) {
		const float distance = distance_steps * 0.2f;
		for (float drop = std::min(0.25f, max_drop);;
				drop = std::min(drop + 0.25f, max_drop)) {
			const v3opos_t landing =
					origin + v3opos_t(horizontal.X * distance * BS, -drop * BS,
									 horizontal.Z * distance * BS);
			if (!hasGroundSupport(landing) || isAvoidedAt(landing) ||
					isObjectAvoidedAt(landing) || !clear(landing)) {
				if (drop >= max_drop)
					break;
				continue;
			}
			bool safe = true;
			for (float part = 0.0f; safe && part <= 1.0f; part += 0.2f) {
				const v3opos_t sample =
						origin + v3opos_t(horizontal.X * distance * part * BS, 0,
										 horizontal.Z * distance * part * BS);
				if (!clear(sample))
					safe = false;
			}
			for (float depth = 0.2f; safe && depth < drop; depth += 0.2f) {
				const v3opos_t sample = landing + v3opos_t(0, depth * BS, 0);
				if (!clear(sample))
					safe = false;
			}
			if (!safe) {
				if (drop >= max_drop)
					break;
				continue;
			}
			m_jump_direction = horizontal;
			m_jump_landing = landing;
			m_jump_speed = std::max(m_walk_speed, 0.25f) * BS;
			const float gravity = std::max(0.5f * BS, -getAcceleration().Y);
			const float fall_seconds = std::sqrt(2.0f * drop * BS / gravity) + 1.0f;
			m_jump_remaining = std::clamp(fall_seconds, 5.0f, 60.0f);
			m_is_jumping = true;
			m_is_dropping = true;
			m_last_decision_failure.clear();
			return true;
		}
	}
	return false;
}

bool FmMobSAO::selectWalkDirection(v3f *direction)
{
	const bool walking_to_shore = isWalkingToShore();
	if (usesWaterMovement() && !m_seeking_water && !walking_to_shore) {
		const v3f original = *direction;
		const std::array<v3f, 5> trials = {original,
				v3f(-original.Z, original.Y, original.X),
				v3f(original.Z, original.Y, -original.X), v3f(0, 1, 0), v3f(0, -1, 0)};
		float best_score = std::numeric_limits<float>::max();
		bool found = false;
		for (const v3f &trial : trials) {
			if (canWalkToward(trial)) {
				if (!hasSoftMovementAvoidance()) {
					*direction = trial;
					return true;
				}
				const float alignment =
						std::clamp(trial.dotProduct(original), -1.0f, 1.0f);
				const v3opos_t candidate =
						getBasePosition() + v3opos_t::from(trial) * (BS * 0.6f);
				const float score = (1.0f - alignment) + softAvoidanceCostAt(candidate) +
									softObjectAvoidanceCostAt(candidate) +
									softHazardAvoidanceCostAt(candidate);
				if (score < best_score) {
					best_score = score;
					*direction = trial;
					found = true;
				}
			}
		}
		return found;
	}
	if (!m_prop.physical || m_is_flying)
		return true;
	std::optional<bool> start_supported;
	const v3f original = *direction;
	constexpr float diagonal = 0.70710678f;
	const std::array<float, 5> angles = {0.0f, diagonal, -diagonal, 1.0f, -1.0f};
	if (!hasSoftMovementAvoidance()) {
		for (float angle : angles) {
			const float cosine = angle == 0.0f			   ? 1.0f
								 : std::abs(angle) == 1.0f ? 0.0f
														   : diagonal;
			const v3f trial(original.X * cosine - original.Z * angle, 0.0f,
					original.X * angle + original.Z * cosine);
			if (canWalkToward(trial) || tryStartJump(trial, &start_supported) ||
					tryStartDrop(trial, &start_supported)) {
				*direction = trial;
				return true;
			}
		}
		return false;
	}
	float best_score = std::numeric_limits<float>::max();
	bool found = false;
	for (float angle : angles) {
		const float cosine = angle == 0.0f			   ? 1.0f
							 : std::abs(angle) == 1.0f ? 0.0f
													   : diagonal;
		const v3f trial(original.X * cosine - original.Z * angle, 0.0f,
				original.X * angle + original.Z * cosine);
		if (canWalkToward(trial)) {
			const float alignment = std::clamp(trial.dotProduct(original), -1.0f, 1.0f);
			const v3opos_t candidate =
					getBasePosition() +
					v3opos_t(trial.X * BS * 0.6f, 0, trial.Z * BS * 0.6f);
			const float score = (1.0f - alignment) + softAvoidanceCostAt(candidate) +
								softObjectAvoidanceCostAt(candidate) +
								softHazardAvoidanceCostAt(candidate);
			if (score < best_score) {
				best_score = score;
				*direction = trial;
				found = true;
			}
		}
	}
	if (found)
		return true;
	for (float angle : angles) {
		const float cosine = angle == 0.0f			   ? 1.0f
							 : std::abs(angle) == 1.0f ? 0.0f
													   : diagonal;
		const v3f trial(original.X * cosine - original.Z * angle, 0.0f,
				original.X * angle + original.Z * cosine);
		if (tryStartJump(trial, &start_supported) ||
				tryStartDrop(trial, &start_supported)) {
			*direction = trial;
			return true;
		}
	}
	return false;
}

bool FmMobSAO::followGroundPath(const v3opos_t &target, v3f *direction)
{
	const v3opos_t pos = getBasePosition();
	v3opos_t feet = pos;
	feet.Y += (m_prop.collisionbox.MinEdge.Y + 0.5f) * BS;
	const v3pos_t start = oposToPos(feet, BS);
	v3pos_t goal = oposToPos(target, BS);
	if ((goal.Y > start.Y && m_definition->jump_height < 1.0f) ||
			(goal.Y < start.Y && m_definition->drop_height >= 0.0f &&
					m_definition->drop_height < 1.0f))
		goal.Y = start.Y;
	const auto differs = [](const v3pos_t &a, const v3pos_t &b, pos_t tolerance) {
		return std::abs(static_cast<s64>(a.X) - b.X) > tolerance ||
			   std::abs(static_cast<s64>(a.Y) - b.Y) > tolerance ||
			   std::abs(static_cast<s64>(a.Z) - b.Z) > tolerance;
	};
	if (!m_has_ground_route_target || differs(goal, m_ground_route_target, 1)) {
		if (m_path_cancel)
			m_path_cancel->store(true, std::memory_order_relaxed);
		m_path.clear();
		m_path_retry_timer = 0.0f;
		m_has_ground_route_target = true;
		m_ground_route_target = goal;
		m_ground_segment_goal = start;
		m_ground_projection_failed = false;
		m_ground_full_drop_retry = false;
		m_ground_safe_drop_revisions.clear();
		m_failed_ground_segments.clear();
	}
	if (m_ground_full_drop_retry && !m_ground_safe_drop_revisions.empty() &&
			!fm_mob_path_terrain_is_current(
					m_env->getMap(), m_ground_safe_drop_revisions)) {
		m_ground_full_drop_retry = false;
		m_ground_safe_drop_revisions.clear();
		m_path.clear();
		m_path_retry_timer = 0.5f;
		m_path_deferred = true;
		m_last_decision_failure = "safe_drop_retry_terrain_changed";
		return false;
	}
	if (m_ground_full_drop_retry &&
			m_ground_full_drop_retry_segment != m_ground_segment_goal) {
		m_ground_full_drop_retry = false;
		m_ground_safe_drop_revisions.clear();
	}
	if (m_ground_projection_failed) {
		if (m_path_retry_timer > 0.0f) {
			m_path_deferred = true;
			return false;
		}
		m_ground_projection_failed = false;
	}
	const auto max_axis_distance = [](const v3pos_t &a, const v3pos_t &b) {
		return std::max({std::abs(static_cast<s64>(a.X) - b.X),
				std::abs(static_cast<s64>(a.Y) - b.Y),
				std::abs(static_cast<s64>(a.Z) - b.Z)});
	};
	const auto distance_squared = [](const v3pos_t &a, const v3pos_t &b) {
		const double dx = static_cast<double>(a.X) - b.X;
		const double dy = static_cast<double>(a.Y) - b.Y;
		const double dz = static_cast<double>(a.Z) - b.Z;
		return dx * dx + dy * dy + dz * dz;
	};
	const auto remember_failed_segment = [this](const v3pos_t &segment,
												 const v3pos_t &failed_start) {
		const auto duplicate = std::find_if(m_failed_ground_segments.begin(),
				m_failed_ground_segments.end(), [&](const auto &failed) {
					return failed.first == segment && failed.second == failed_start;
				});
		if (duplicate != m_failed_ground_segments.end())
			m_failed_ground_segments.erase(duplicate);
		m_failed_ground_segments.emplace_back(segment, failed_start);
		if (m_failed_ground_segments.size() > 16)
			m_failed_ground_segments.erase(m_failed_ground_segments.begin());
	};
	constexpr s64 max_ground_segment_axis = FM_MOB_GROUND_SEGMENT_AXIS;
	const bool failed_current_segment = std::any_of(m_failed_ground_segments.begin(),
			m_failed_ground_segments.end(), [&](const auto &failed) {
				return failed.first == m_ground_segment_goal &&
					   max_axis_distance(start, failed.second) <= 2;
			});
	if (max_axis_distance(start, goal) <= max_ground_segment_axis) {
		m_ground_segment_goal = goal;
	} else if (max_axis_distance(start, m_ground_segment_goal) <= 1 ||
			   max_axis_distance(start, m_ground_segment_goal) > 20 ||
			   failed_current_segment ||
			   (m_path.empty() && !m_path_future.valid() &&
					   distance_squared(start, goal) + 1.0 <
							   distance_squared(m_ground_segment_goal, goal))) {
		v3pos_t projection;
		const s64 extent = max_axis_distance(start, goal);
		bool found_segment = false;
		for (const pos_t projection_axis : {pos_t(18), pos_t(12), pos_t(6)}) {
			if (!fm_mob_project_ground_segment(start, goal, projection, projection_axis))
				continue;
			double best_distance = std::numeric_limits<double>::max();
			for (s64 ox = -2; ox <= 2; ++ox) {
				for (s64 oy = -3; oy <= 3; ++oy) {
					for (s64 oz = -2; oz <= 2; ++oz) {
						const s64 x = static_cast<s64>(projection.X) + ox;
						const s64 y = static_cast<s64>(projection.Y) + oy;
						const s64 z = static_cast<s64>(projection.Z) + oz;
						if (x < std::numeric_limits<pos_t>::min() ||
								x > std::numeric_limits<pos_t>::max() ||
								y < std::numeric_limits<pos_t>::min() ||
								y > std::numeric_limits<pos_t>::max() ||
								z < std::numeric_limits<pos_t>::min() ||
								z > std::numeric_limits<pos_t>::max())
							continue;
						const v3pos_t candidate_node(static_cast<pos_t>(x),
								static_cast<pos_t>(y), static_cast<pos_t>(z));
						if (max_axis_distance(start, candidate_node) >
										max_ground_segment_axis ||
								max_axis_distance(candidate_node, goal) >= extent)
							continue;
						const bool recently_failed = std::any_of(
								m_failed_ground_segments.begin(),
								m_failed_ground_segments.end(), [&](const auto &failed) {
									return failed.first == candidate_node &&
										   max_axis_distance(start, failed.second) <= 2;
								});
						if (recently_failed)
							continue;
						v3opos_t candidate = intToFloat(candidate_node, BS);
						candidate.Y = pos.Y + static_cast<opos_t>(y - start.Y) * BS;
						if (!hasGroundSupport(candidate) || isHardUnsafeAt(candidate) ||
								isObjectAvoidedAt(candidate))
							continue;
						aabb3f candidate_box = m_prop.collisionbox;
						candidate_box.MinEdge *= BS;
						candidate_box.MaxEdge *= BS;
						if (collision_check_intersection(m_env, m_env->getGameDef(),
									candidate_box, oposToV3f(candidate), this,
									m_prop.collideWithObjects))
							continue;
						const double distance =
								std::hypot(std::hypot(static_cast<double>(ox),
												   static_cast<double>(oz)),
										static_cast<double>(oy) * 1.5);
						if (distance < best_distance) {
							best_distance = distance;
							m_ground_segment_goal = candidate_node;
							found_segment = true;
						}
					}
				}
			}
			if (found_segment)
				break;
		}
		if (!found_segment) {
			m_last_decision_failure = "no_ground_route_segment";
			m_path.clear();
			m_ground_projection_failed = true;
			m_path_retry_timer = 1.0f;
			return false;
		}
		m_ground_projection_failed = false;
	}
	const v3pos_t segment_goal = m_ground_segment_goal;
	if (!m_path.empty() && (m_path_lifetime <= 0.0f || m_path_target != segment_goal))
		m_path.clear();
	if (m_path_future.valid() && m_path_future_is_water) {
		tracePendingPathCancellation();
		if (m_path_cancel)
			m_path_cancel->store(true, std::memory_order_relaxed);
		if (m_path_future.wait_for(std::chrono::seconds(0)) !=
				std::future_status::ready) {
			m_path_deferred = true;
			return false;
		}
		try {
			(void)m_path_future.get();
		} catch (const std::exception &) {
		}
		m_path_cancel.reset();
		m_path_future_is_water = false;
		m_has_water_route_target = false;
		m_path.clear();
		m_path_retry_timer = 0.0f;
	}
	if (m_path_future.valid()) {
		const bool stale_request =
				differs(goal, m_path_request_target, 1) ||
				differs(segment_goal, m_path_request_segment_target, 1) ||
				differs(start, m_path_start, 2);
		if (stale_request) {
			tracePendingPathCancellation();
			m_path_cancel->store(true, std::memory_order_relaxed);
		}
		if (m_path_future.wait_for(std::chrono::seconds(0)) !=
				std::future_status::ready) {
			m_path_deferred = true;
			return false;
		}
		FmMobPathResult path_result;
		std::vector<v3pos_t> result;
		bool budget_exceeded = false;
		bool worker_deferred = false;
		std::string worker_error;
		const u32 request_id = m_path_active_request;
		try {
			path_result = m_path_future.get();
			result = std::move(path_result.path);
			budget_exceeded = path_result.budget_exceeded;
		} catch (const progschj::would_block &) {
			result.clear();
			worker_deferred = true;
			worker_error = "queue_full";
		} catch (const std::exception &error) {
			result.clear();
			worker_error = error.what();
			if (worker_error.empty())
				worker_error = "unknown_exception";
		} catch (...) {
			result.clear();
			worker_error = "unknown_exception";
		}
		const bool cancelled_request =
				m_path_cancel && m_path_cancel->load(std::memory_order_relaxed);
		const bool stale_terrain = !fm_mob_path_terrain_is_current(
				m_env->getMap(), m_path_terrain_revisions);
		m_path_cancel.reset();
		m_path_future_is_water = false;
		if (stale_request || stale_terrain || cancelled_request || result.empty()) {
			if (stale_terrain) {
				m_failed_ground_segments.clear();
				m_ground_projection_failed = false;
				m_ground_full_drop_retry = false;
				m_ground_safe_drop_revisions.clear();
			} else if (result.empty() && !stale_request && !cancelled_request &&
					   !budget_exceeded && !worker_deferred && worker_error.empty()) {
				if (!m_ground_full_drop_retry &&
						getMovementDropHeight() < m_definition->drop_height) {
					m_ground_full_drop_retry = true;
					m_ground_full_drop_retry_segment = m_path_request_segment_target;
					m_ground_safe_drop_revisions = m_path_terrain_revisions;
					m_path_retry_timer = 0.0f;
					m_path_failed = false;
					m_path_deferred = true;
					m_last_decision_failure = "safe_drop_retry";
					tracePathEvent("path_result", "ground", request_id, m_path_start,
							m_path_request_target, "safe_drop_retry", result.size(),
							path_result.expansions, path_result.elapsed_ms);
					return false;
				}
				remember_failed_segment(m_path_request_segment_target, start);
			}
			const char *reason = stale_request			 ? "stale_request"
								 : stale_terrain		 ? "stale_terrain"
								 : cancelled_request	 ? "cancelled"
								 : budget_exceeded		 ? "budget_exceeded"
								 : worker_deferred		 ? "queue_full"
								 : !worker_error.empty() ? "worker_error"
														 : "no_path";
			tracePathEvent("path_result", "ground", request_id, m_path_start,
					m_path_request_target, reason, result.size(), path_result.expansions,
					path_result.elapsed_ms, worker_error);
			m_path.clear();
			m_path_terrain_revisions.clear();
			if (m_ground_full_drop_retry && result.empty() && !stale_request &&
					!stale_terrain && !cancelled_request && !budget_exceeded &&
					!worker_deferred && worker_error.empty()) {
				m_ground_full_drop_retry = false;
				m_ground_safe_drop_revisions.clear();
			}
			m_path_retry_timer = stale_terrain						  ? 0.5f
								 : stale_request || cancelled_request ? 0.0f
								 : worker_deferred					  ? 0.5f
																	  : 3.0f;
			m_path_deferred = stale_request || stale_terrain || cancelled_request ||
							  budget_exceeded || worker_deferred;
			m_path_failed = !m_path_deferred;
			m_last_decision_failure = stale_request		  ? "stale_ground_path"
									  : stale_terrain	  ? "stale_ground_path_terrain"
									  : cancelled_request ? "cancelled_ground_path"
									  : budget_exceeded	  ? "ground_path_budget"
									  : worker_deferred	  ? "ground_path_queue_full"
									  : !worker_error.empty() ? "ground_path_worker_error"
															  : "no_path";
			return false;
		}
		m_path = std::move(result);
		tracePathEvent("path_result", "ground", request_id, m_path_start,
				m_path_request_target, "accepted", m_path.size(), path_result.expansions,
				path_result.elapsed_ms);
		m_path_index = 0;
		m_path_target = segment_goal;
		m_path_lifetime = 8.0f;
		m_path_retry_timer = 0.0f;
		m_ground_full_drop_retry = false;
		m_ground_safe_drop_revisions.clear();
	}
	if (!m_path.empty() &&
			!fm_mob_path_terrain_is_current(m_env->getMap(), m_path_terrain_revisions)) {
		const v3pos_t rejected_target = m_path[std::min(m_path_index, m_path.size() - 1)];
		tracePathSegmentRejected("ground", m_path_active_request,
				oposToPos(getBasePosition(), BS), rejected_target,
				"terrain_revision_changed");
		m_path.clear();
		m_path_terrain_revisions.clear();
		m_failed_ground_segments.clear();
		m_ground_projection_failed = false;
		m_ground_full_drop_retry = false;
		m_ground_safe_drop_revisions.clear();
		m_path_retry_timer = 0.5f;
		m_path_deferred = true;
		m_last_decision_failure = "changed_ground_path_terrain";
		return false;
	}
	if (m_path.empty()) {
		if (m_path_retry_timer > 0.0f ||
				!m_env->getMobEnvironment().takeMobPathBudget()) {
			m_path_deferred = true;
			return false;
		}
		m_path_retry_timer = 3.0f;
		std::vector<FmMobPathObjectAvoidance> object_avoidance;
		if (hasObjectAvoidanceSelectors() && m_definition->avoid_radius > 0.0f &&
				(m_definition->avoid_hard || m_definition->avoid_cost > 0.0f)) {
			object_avoidance.reserve(std::min<size_t>(m_nearby_objects.size(), 32));
			for (const auto &object : m_nearby_objects) {
				if (object && matchesAvoidanceTarget(object.get())) {
					object_avoidance.push_back({oposToPos(object->getBasePosition(), BS),
							m_definition->avoid_radius, m_definition->avoid_cost,
							m_definition->avoid_hard});
					if (object_avoidance.size() == 32)
						break;
				}
			}
		}
		const v3pos_t offsets[] = {
				{0, 0, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
		for (const v3pos_t &offset : offsets) {
			const v3pos_t destination = segment_goal + offset;
			v3opos_t candidate = intToFloat(destination, BS);
			const bool walking_to_shore = isWalkingToShore();
			if (walking_to_shore) {
				if (!mobFindStandingHeight(m_env->getMap(), candidate,
							m_prop.collisionbox, destination.Y - 1, &candidate))
					continue;
			} else {
				candidate.Y = pos.Y + (destination.Y - start.Y) * BS;
			}
			if (!hasGroundSupport(candidate))
				continue;
			aabb3f box = m_prop.collisionbox;
			box.MinEdge *= BS;
			box.MaxEdge *= BS;
			if (collision_check_intersection(m_env, m_env->getGameDef(), box,
						oposToV3f(candidate), this, false))
				continue;
			FmMobPathSnapshot snapshot = fm_mob_snapshot_ground_path(m_env->getMap(),
					m_env->getGameDef()->ndef(), start, destination,
					static_cast<unsigned int>(m_definition->jump_height),
					static_cast<unsigned int>(std::floor(
							m_ground_full_drop_retry
									? (m_definition->drop_height < 0.0f
													  ? static_cast<float>(
																FM_MOB_MAX_GROUND_DROP)
													  : std::min(
																m_definition->drop_height,
																static_cast<float>(
																		FM_MOB_MAX_GROUND_DROP)))
									: getMovementDropHeight())),
					static_cast<unsigned int>(std::clamp(
							static_cast<int>(std::ceil(m_prop.collisionbox.MaxEdge.Y -
													   m_prop.collisionbox.MinEdge.Y)),
							1, 16)),
					m_avoid_node_ids, m_avoid_soft_node_ids,
					m_definition->avoid_soft_cost,
					m_hunt_target_id != 0 && m_definition->hunt_cover_distance > 0.0f
							? static_cast<unsigned int>(
									  std::ceil(m_definition->hunt_cover_distance))
							: 0);
			if (snapshot.nodes.empty())
				continue;
			if (walking_to_shore && canSwimAt(pos, m_prop.collisionbox))
				snapshot.allow_unsupported_start = true;
			appendHazardAvoidanceCosts(&object_avoidance);
			fm_mob_apply_object_avoidance_costs(snapshot, object_avoidance);
			m_path_terrain_revisions = snapshot.terrain_revisions;
			m_path_start = start;
			m_path_request_target = goal;
			m_path_request_segment_target = segment_goal;
			if (++m_path_next_request == 0)
				++m_path_next_request;
			m_path_active_request = m_path_next_request;
			m_path_cancellation_reported = 0;
			m_path_cancel = std::make_shared<std::atomic_bool>(false);
			m_path_future_is_water = false;
			m_path_future =
					m_env->getMobEnvironment().getMobWorkerPool().findPathWithMetrics(
							std::move(snapshot), m_path_cancel, getWorkerOwner());
			tracePathEvent("path_submitted", "ground", m_path_active_request, start,
					segment_goal, "submitted");
			m_path_deferred = true;
			return false;
		}
		m_path_retry_timer = 3.0f;
		remember_failed_segment(segment_goal, start);
		m_ground_full_drop_retry = false;
		m_ground_safe_drop_revisions.clear();
		m_path_failed = true;
		m_last_decision_failure = "no_path_endpoint";
		return false;
	}
	while (m_path_index < m_path.size()) {
		const v3opos_t waypoint = intToFloat(m_path[m_path_index], BS);
		v3f delta = oposToV3f(waypoint - pos);
		delta.Y = 0.0f;
		if (delta.getLengthSQ() < 0.3f * 0.3f * BS * BS &&
				m_path[m_path_index].Y == start.Y) {
			++m_path_index;
			continue;
		}
		delta.normalize();
		if (!canWalkToward(delta) && !tryStartJump(delta) && !tryStartDrop(delta)) {
			tracePathSegmentRejected("ground", m_path_active_request, start,
					m_path[m_path_index], "movement_check_failed");
			m_path.clear();
			m_path_terrain_revisions.clear();
			remember_failed_segment(segment_goal, start);
			m_ground_full_drop_retry = false;
			m_ground_safe_drop_revisions.clear();
			m_path_retry_timer = 0.5f;
			m_path_failed = true;
			m_last_decision_failure = "path_obstructed";
			return false;
		}
		*direction = delta;
		return true;
	}
	const std::size_t exhausted_waypoints = m_path.size();
	m_path.clear();
	if (differs(start, segment_goal, 1)) {
		tracePathEvent("path_follow_complete", "ground", m_path_active_request, start,
				segment_goal, "waypoint_unreached", exhausted_waypoints);
		remember_failed_segment(segment_goal, start);
		m_ground_full_drop_retry = false;
		m_ground_safe_drop_revisions.clear();
		m_path_terrain_revisions.clear();
		m_path_retry_timer = 0.5f;
		m_last_decision_failure = "ground_waypoint_unreached";
		m_path_failed = true;
		return false;
	}
	if (!differs(segment_goal, goal, 1)) {
		m_has_ground_route_target = false;
		return false;
	}
	m_ground_segment_goal = start;
	return followGroundPath(target, direction);
}
