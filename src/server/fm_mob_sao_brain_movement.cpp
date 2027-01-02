#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

void FmMobSAO::moveToward(
		const v3opos_t &target, bool flee, float speed_factor, bool separate)
{
	if (m_definition->roost_hanging && m_current_goal != "roost") {
		v3f rotation = getRotation();
		if (rotation.X != 0.0f) {
			rotation.X = 0.0f;
			setRotation(rotation);
		}
	}
	m_path_deferred = false;
	m_path_failed = false;
	const bool walking_to_shore = isWalkingToShore();
	const bool swimming = usesWaterMovement() && !walking_to_shore;
	const bool target_is_water =
			m_definition->amphibious && canSwimAt(target, m_prop.collisionbox);
	const bool crossing_waterline =
			m_definition->amphibious && swimming != target_is_water;
	if (crossing_waterline) {
		m_path.clear();
		m_has_ground_route_target = false;
		m_ground_full_drop_retry = false;
		m_ground_safe_drop_revisions.clear();
	}
	v3f direction = oposToV3f(target - getBasePosition());
	if (flee || separate)
		direction = -direction;
	if (!swimming || m_seeking_water || walking_to_shore || crossing_waterline)
		direction.Y = 0.0f;
	const float length = direction.getLength();
	if (length < 0.01f) {
		direction.X = static_cast<float>(static_cast<s32>(nextRandom() % 3) - 1);
		direction.Z = static_cast<float>(static_cast<s32>(nextRandom() % 3) - 1);
		if (direction.getLengthSQ() < 0.01f)
			direction.X = 1.0f;
		direction.normalize();
	} else {
		direction /= length;
	}
	if (flee || separate) {
		m_path.clear();
		m_has_ground_route_target = false;
		m_ground_full_drop_retry = false;
		m_ground_safe_drop_revisions.clear();
	}
	if (m_path_future.valid() && m_path_cancel &&
			(flee || separate || m_path_future_is_water != swimming))
		m_path_cancel->store(true, std::memory_order_relaxed);
	const bool use_water_path =
			swimming && (!m_definition->amphibious || target_is_water) &&
			!crossing_waterline && !flee && !separate &&
			(m_path_future.valid() || !m_path.empty() || !canWalkToward(direction));
	const bool use_path =
			(!swimming || m_seeking_water || walking_to_shore) && !crossing_waterline &&
			!flee && !separate &&
			(m_path_future.valid() || !m_path.empty() || !canWalkToward(direction));
	bool path_ready = false;
	if (use_water_path) {
		path_ready = followWaterPath(target, &direction);
		m_path_failed = !path_ready && !m_path_deferred;
	} else if (use_path) {
		path_ready = followGroundPath(target, &direction);
		m_path_failed = !path_ready && !m_path_deferred;
	}
	const bool herd_steering_goal =
			m_current_goal == "wander" || m_current_goal == "food" ||
			m_current_goal == "graze" || m_current_goal == "herd" ||
			m_current_goal == "herd_space" || m_current_goal == "regroup";
	const float herd_strength = getHerdStrength();
	if (!m_path_deferred && !path_ready && !flee && !separate && !swimming &&
			herd_strength > 0.0f && herd_steering_goal) {
		float center_x = 0.0f;
		float center_z = 0.0f;
		float nearest_x = 0.0f;
		float nearest_z = 0.0f;
		float nearest_distance = m_definition->herd_radius * BS;
		unsigned int neighbors = 0;
		unsigned int examined = 0;
		for (const ServerActiveObjectPtr &object : m_nearby_objects) {
			auto *other = object ? dynamic_cast<FmMobSAO *>(object.get()) : nullptr;
			if (!other || other == this)
				continue;
			if (++examined > 64)
				break;
			if (other->isGone() || !isHerdCompatibleWith(*other) ||
					m_env->getActiveObject(other->getId()) != other)
				continue;
			const v3opos_t offset = other->getBasePosition() - getBasePosition();
			const float distance = std::hypot(offset.X, offset.Z);
			const float vertical_distance = std::abs(offset.Y);
			const float herd_radius = m_definition->herd_radius * BS;
			const float herd_vertical_radius = m_definition->herd_vertical_radius * BS;
			if (!std::isfinite(distance) || !std::isfinite(vertical_distance) ||
					distance >= herd_radius || vertical_distance >= herd_vertical_radius)
				continue;
			center_x += offset.X;
			center_z += offset.Z;
			++neighbors;
			if (distance < nearest_distance) {
				nearest_distance = distance;
				nearest_x = offset.X;
				nearest_z = offset.Z;
			}
		}
		if (neighbors > 0) {
			const float spacing = getHerdSpacing() * BS;
			float herd_x = center_x / neighbors;
			float herd_z = center_z / neighbors;
			float herd_length = std::hypot(herd_x, herd_z);
			float blend = 0.22f * herd_strength;
			if (nearest_distance < spacing && nearest_distance > 0.01f) {
				herd_x = -nearest_x / nearest_distance;
				herd_z = -nearest_z / nearest_distance;
				herd_length = 1.0f;
				blend = 0.5f * herd_strength;
			} else if (herd_length <= spacing * 0.25f) {
				herd_length = 0.0f;
			}
			if (herd_length > 0.01f) {
				herd_x /= herd_length;
				herd_z /= herd_length;
				const float direction_length = std::hypot(direction.X, direction.Z);
				if (direction_length > 0.01f) {
					direction.X = direction.X / direction_length * (1.0f - blend) +
								  herd_x * blend;
					direction.Z = direction.Z / direction_length * (1.0f - blend) +
								  herd_z * blend;
					const float blended_length = std::hypot(direction.X, direction.Z);
					if (blended_length > 0.01f) {
						direction.X /= blended_length;
						direction.Z /= blended_length;
					}
				}
			}
		}
	}
	if (m_path_deferred) {
		direction = v3f(0.0f, 0.0f, 0.0f);
	} else if (!((use_path || use_water_path) && path_ready) &&
			   !selectWalkDirection(&direction)) {
		direction.X = direction.Z = 0.0f;
		if (swimming)
			direction.Y = 0.0f;
		m_last_decision_failure = swimming ? "unsafe_water" : "unsafe_ground";
	} else {
		m_last_decision_failure.clear();
	}
	const float speed = (flee ? m_run_speed : m_walk_speed) * BS * speed_factor;
	v3f velocity = getVelocity();
	velocity.X = direction.X * speed;
	velocity.Z = direction.Z * speed;
	if (swimming && !m_seeking_water)
		velocity.Y = walking_to_shore ? 0.0f : direction.Y * speed;
	const bool thermal_flight =
			m_current_goal == "temperature_seek" && m_has_comfort_goal &&
			!m_path_deferred &&
			std::hypot(m_comfort_goal.X - getBasePosition().X,
					m_comfort_goal.Z - getBasePosition().Z) > 2.0f * BS;
	const bool return_flight =
			m_current_goal == "roost" || m_current_goal == "return_home";
	// Birds may use a bounded, validated flight to follow a ground route around
	// an obstruction. The route still supplies the heading; the flight arc and
	// landing are checked against current terrain before takeoff.
	const bool route_flight = use_path && path_ready && !m_path_deferred;
	const v3opos_t *flight_goal = !flee && !separate ? &target : nullptr;
	if (m_definition->behavior == "bird" &&
			(flee || thermal_flight || return_flight || route_flight) && !m_is_flying &&
			tryStartBirdFlight(direction, flee ? 2.0f : 1.25f,
					m_definition->flight_duration, flight_goal)) {
		velocity = getVelocity();
	}
	setVelocity(velocity);
	if (!m_prop.automatic_face_movement_dir && speed > 0.0f) {
		v3f rotation = getRotation();
		rotation.Y = std::atan2(velocity.Z, velocity.X) * core::RADTODEG;
		setRotation(rotation);
	}
}

bool FmMobSAO::followWaterPath(const v3opos_t &target, v3f *direction)
{
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	const v3pos_t requested_target = oposToPos(target, BS);
	const v3pos_t current = oposToPos(getBasePosition(), BS);
	const auto remember_failed_waypoint = [this](const v3pos_t &waypoint) {
		if (std::find(m_failed_water_waypoints.begin(), m_failed_water_waypoints.end(),
					waypoint) != m_failed_water_waypoints.end())
			return;
		if (m_failed_water_waypoints.size() >= 8)
			m_failed_water_waypoints.erase(m_failed_water_waypoints.begin());
		m_failed_water_waypoints.push_back(waypoint);
	};
	const auto differs = [](const v3pos_t &a, const v3pos_t &b, pos_t tolerance) {
		return std::abs(static_cast<s64>(a.X) - b.X) > tolerance ||
			   std::abs(static_cast<s64>(a.Y) - b.Y) > tolerance ||
			   std::abs(static_cast<s64>(a.Z) - b.Z) > tolerance;
	};
	if (m_path_future.valid() && !m_path_future_is_water) {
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
		m_path.clear();
		m_path_retry_timer = 0.0f;
	}
	if (!m_has_water_route_target || differs(requested_target, m_water_route_target, 1)) {
		if (m_path_cancel)
			m_path_cancel->store(true, std::memory_order_relaxed);
		m_path.clear();
		m_path_retry_timer = 0.0f;
		m_has_water_route_target = true;
		m_water_route_target = requested_target;
		m_water_segment_goal = current;
		m_failed_water_waypoints.clear();
	}
	if (m_path_future.valid()) {
		const bool stale_request = differs(requested_target, m_path_request_target, 1) ||
								   differs(current, m_path_start, 2);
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
			if (stale_terrain)
				m_failed_water_waypoints.clear();
			const char *reason = stale_request			 ? "stale_request"
								 : stale_terrain		 ? "stale_terrain"
								 : cancelled_request	 ? "cancelled"
								 : budget_exceeded		 ? "budget_exceeded"
								 : worker_deferred		 ? "queue_full"
								 : !worker_error.empty() ? "worker_error"
														 : "no_path";
			tracePathEvent("path_result", "water", request_id, m_path_start,
					m_water_segment_goal, reason, result.size(), path_result.expansions,
					path_result.elapsed_ms, worker_error);
			if (!stale_request && !cancelled_request && worker_error.empty() &&
					result.empty() && !stale_terrain && !budget_exceeded)
				remember_failed_waypoint(m_water_segment_goal);
			m_path.clear();
			m_path_terrain_revisions.clear();
			m_path_retry_timer = stale_terrain						  ? 0.5f
								 : stale_request || cancelled_request ? 0.0f
								 : worker_deferred					  ? 0.25f
																	  : 0.5f;
			m_path_deferred = stale_request || stale_terrain || cancelled_request ||
							  budget_exceeded || worker_deferred;
			m_path_failed = !m_path_deferred;
			m_last_decision_failure = stale_request			  ? "stale_water_path"
									  : stale_terrain		  ? "stale_water_path_terrain"
									  : cancelled_request	  ? "cancelled_water_path"
									  : budget_exceeded		  ? "water_path_budget"
									  : worker_deferred		  ? "water_path_queue_full"
									  : !worker_error.empty() ? "water_path_worker_error"
															  : "no_water_path";
			return false;
		}
		m_path = std::move(result);
		tracePathEvent("path_result", "water", request_id, m_path_start,
				m_water_segment_goal, "accepted", m_path.size(), path_result.expansions,
				path_result.elapsed_ms);
		m_path_target = m_water_segment_goal;
		m_path_index = m_path.size() > 1 ? 1 : 0;
		m_path_lifetime = 8.0f;
	}
	if (!m_path.empty() &&
			!fm_mob_path_terrain_is_current(m_env->getMap(), m_path_terrain_revisions)) {
		const v3pos_t rejected_target = m_path[std::min(m_path_index, m_path.size() - 1)];
		tracePathSegmentRejected("water", m_path_active_request,
				oposToPos(getBasePosition(), BS), rejected_target,
				"terrain_revision_changed");
		m_path.clear();
		m_path_terrain_revisions.clear();
		m_failed_water_waypoints.clear();
		m_path_retry_timer = 0.5f;
		m_path_deferred = true;
		m_last_decision_failure = "changed_water_path_terrain";
		return false;
	}
	if (!m_path.empty() &&
			(m_path_lifetime <= 0.0f || m_path_target != m_water_segment_goal))
		m_path.clear();
	if (!m_path.empty()) {
		const v3opos_t position = getBasePosition();
		while (m_path_index < m_path.size()) {
			const v3opos_t waypoint = intToFloat(m_path[m_path_index], BS);
			if (position.getDistanceFrom(waypoint) >= 0.3f * BS)
				break;
			++m_path_index;
		}
		if (m_path_index >= m_path.size()) {
			const std::size_t exhausted_waypoints = m_path.size();
			m_path.clear();
			m_path_terrain_revisions.clear();
			if (!differs(current, m_water_segment_goal, 1)) {
				if (!differs(m_water_segment_goal, m_water_route_target, 1)) {
					tracePathEvent("path_follow_complete", "water", m_path_active_request,
							current, m_water_segment_goal, "goal_reached",
							exhausted_waypoints);
					m_has_water_route_target = false;
					m_failed_water_waypoints.clear();
					return false;
				}
				tracePathEvent("path_follow_complete", "water", m_path_active_request,
						current, m_water_segment_goal, "segment_reached",
						exhausted_waypoints);
			} else {
				remember_failed_waypoint(m_water_segment_goal);
				m_path_terrain_revisions.clear();
				tracePathEvent("path_follow_complete", "water", m_path_active_request,
						current, m_water_segment_goal, "waypoint_unreached",
						exhausted_waypoints);
				m_path_failed = true;
				m_path_retry_timer = 0.5f;
				m_last_decision_failure = "water_waypoint_unreached";
				return false;
			}
		} else {
			const aabb3f &box = m_prop.collisionbox;
			std::size_t best = m_path_index;
			const std::size_t limit = std::min(m_path.size(), m_path_index + 5);
			for (std::size_t candidate = m_path_index + 1; candidate < limit;
					++candidate) {
				const v3opos_t end = intToFloat(m_path[candidate], BS);
				const v3opos_t delta = end - position;
				const float distance = static_cast<float>(delta.getLength() / BS);
				bool safe = true;
				for (float step = 0.0f; safe && step <= distance; step += 0.2f) {
					const v3opos_t sample =
							position + delta * (step / std::max(distance, 0.001f));
					safe = canNavigateWaterAt(sample, box, true);
				}
				if (safe)
					best = candidate;
			}
			const v3opos_t waypoint = intToFloat(m_path[best], BS);
			// Wet waypoints need no ground footing, but still need water-safe
			// navigation. Use the same checks as the segment lookahead above.
			if (!canNavigateWaterAt(waypoint, box, true)) {
				tracePathSegmentRejected("water", m_path_active_request,
						oposToPos(position, BS), m_path[best],
						"live_waypoint_check_failed");
				remember_failed_waypoint(m_path[best]);
				m_path.clear();
				m_path_retry_timer = 0.5f;
				m_path_failed = true;
				m_last_decision_failure = "water_path_obstructed";
				return false;
			}
			v3f next = oposToV3f(waypoint - position);
			const float length = next.getLength();
			if (length > 0.01f)
				*direction = next / length;
			m_path_index = best;
			return length > 0.01f;
		}
	}
	if (getBasePosition().getDistanceFrom(intToFloat(requested_target, BS)) <
			1.25f * BS) {
		m_has_water_route_target = false;
		m_failed_water_waypoints.clear();
		return false;
	}
	if (m_path_retry_timer > 0.0f || !m_env->getMobEnvironment().takeMobPathBudget()) {
		m_path_deferred = true;
		return false;
	}
	const s64 dx = static_cast<s64>(requested_target.X) - current.X;
	const s64 dy = static_cast<s64>(requested_target.Y) - current.Y;
	const s64 dz = static_cast<s64>(requested_target.Z) - current.Z;
	const s64 maximum_axis = std::max({std::abs(dx), std::abs(dy), std::abs(dz)});
	v3pos_t projected = requested_target;
	if (maximum_axis > 20) {
		const double scale = 20.0 / static_cast<double>(maximum_axis);
		projected = v3pos_t(static_cast<pos_t>(std::llround(current.X + dx * scale)),
				static_cast<pos_t>(std::llround(current.Y + dy * scale)),
				static_cast<pos_t>(std::llround(current.Z + dz * scale)));
	}
	const aabb3f &box = m_prop.collisionbox;
	const v3pos_t body_min =
			oposToPos(v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS), BS);
	const v3pos_t body_max =
			oposToPos(v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS), BS);
	v3pos_t segment_goal;
	bool found_goal = false;
	float best_distance = std::numeric_limits<float>::max();
	auto consider_endpoint = [&](pos_t ox, pos_t oy, pos_t oz) {
		const s64 candidate_x = static_cast<s64>(projected.X) + ox;
		const s64 candidate_y = static_cast<s64>(projected.Y) + oy;
		const s64 candidate_z = static_cast<s64>(projected.Z) + oz;
		if (candidate_x < std::numeric_limits<pos_t>::min() ||
				candidate_x > std::numeric_limits<pos_t>::max() ||
				candidate_y < std::numeric_limits<pos_t>::min() ||
				candidate_y > std::numeric_limits<pos_t>::max() ||
				candidate_z < std::numeric_limits<pos_t>::min() ||
				candidate_z > std::numeric_limits<pos_t>::max())
			return;
		const v3pos_t candidate(static_cast<pos_t>(candidate_x),
				static_cast<pos_t>(candidate_y), static_cast<pos_t>(candidate_z));
		if (std::find(m_failed_water_waypoints.begin(), m_failed_water_waypoints.end(),
					candidate) != m_failed_water_waypoints.end())
			return;
		if (std::max(
					{std::abs(candidate_x - current.X), std::abs(candidate_y - current.Y),
							std::abs(candidate_z - current.Z)}) > 24)
			return;
		const v3opos_t candidate_pos = intToFloat(candidate, BS);
		if (!canSwimAt(candidate_pos, box) || isHardUnsafeAt(candidate_pos))
			return;
		const float distance = static_cast<float>(candidate.getDistanceFrom(projected));
		if (distance < best_distance) {
			segment_goal = candidate;
			best_distance = distance;
			found_goal = true;
		}
	};
	// Sample the complete near cube first, followed by deterministic
	// face/edge/corner rings farther out within the bounded local search area.
	for (pos_t oy = -2; oy <= 2; ++oy)
		for (pos_t ox = -2; ox <= 2; ++ox)
			for (pos_t oz = -2; oz <= 2; ++oz)
				consider_endpoint(ox, oy, oz);
	for (pos_t radius = 3; radius <= 24; ++radius)
		for (pos_t oy = -1; oy <= 1; ++oy)
			for (pos_t ox = -1; ox <= 1; ++ox)
				for (pos_t oz = -1; oz <= 1; ++oz)
					if (ox != 0 || oy != 0 || oz != 0)
						consider_endpoint(ox * radius, oy * radius, oz * radius);
	if (!found_goal || !canSwimAt(intToFloat(current, BS), box)) {
		m_path_retry_timer = 0.5f;
		m_path_failed = true;
		m_last_decision_failure = "no_safe_water_path_endpoint";
		return false;
	}
	FmMobPathSnapshot snapshot =
			fm_mob_snapshot_water_path(m_env->getMap(), ndef, current, segment_goal,
					body_min, body_max, m_avoid_node_ids, m_avoid_soft_node_ids,
					m_definition->avoid_soft_cost, m_definition->swims_in_lava);
	if (snapshot.nodes.empty()) {
		m_path_retry_timer = 0.5f;
		m_path_failed = true;
		m_last_decision_failure = "invalid_water_path_snapshot";
		return false;
	}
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
	appendHazardAvoidanceCosts(&object_avoidance);
	fm_mob_apply_object_avoidance_costs(snapshot, object_avoidance);
	m_path_terrain_revisions = snapshot.terrain_revisions;
	for (const v3pos_t &failed : m_failed_water_waypoints) {
		if (current == failed)
			continue;
		for (pos_t z = body_min.Z; z <= body_max.Z; ++z)
			for (pos_t y = body_min.Y; y <= body_max.Y; ++y)
				for (pos_t x = body_min.X; x <= body_max.X; ++x) {
					const s64 node_x = static_cast<s64>(failed.X) + x - snapshot.min.X;
					const s64 node_y = static_cast<s64>(failed.Y) + y - snapshot.min.Y;
					const s64 node_z = static_cast<s64>(failed.Z) + z - snapshot.min.Z;
					if (node_x < 0 || node_y < 0 || node_z < 0 ||
							node_x >= snapshot.size.X || node_y >= snapshot.size.Y ||
							node_z >= snapshot.size.Z)
						continue;
					if (node_x == static_cast<s64>(current.X) - snapshot.min.X &&
							node_y == static_cast<s64>(current.Y) - snapshot.min.Y &&
							node_z == static_cast<s64>(current.Z) - snapshot.min.Z)
						continue;
					const std::size_t index = static_cast<std::size_t>(
							(node_z * snapshot.size.Y + node_y) * snapshot.size.X +
							node_x);
					snapshot.nodes[index] = 0;
				}
	}
	m_path_start = current;
	m_path_request_target = m_water_route_target;
	m_water_segment_goal = segment_goal;
	m_path_target = segment_goal;
	if (++m_path_next_request == 0)
		++m_path_next_request;
	m_path_active_request = m_path_next_request;
	m_path_cancellation_reported = 0;
	m_path_cancel = std::make_shared<std::atomic_bool>(false);
	m_path_future_is_water = true;
	m_path_future = m_env->getMobEnvironment().getMobWorkerPool().findPathWithMetrics(
			std::move(snapshot), m_path_cancel, getWorkerOwner());
	tracePathEvent("path_submitted", "water", m_path_active_request, current,
			segment_goal, "submitted");
	m_path_deferred = true;
	return false;
}
