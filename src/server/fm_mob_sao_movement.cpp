#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

void FmMobSAO::updateWalkVelocity()
{
	const bool swimming = usesWaterMovement();
	m_path.clear();
	m_has_wander_goal = false;
	v3f velocity = getVelocity();
	if (!m_wander || m_walk_speed <= 0.0f || nextRandom() % 8 == 0) {
		m_wander_remaining = 0.75f + static_cast<float>(nextRandom() % 1751) / 1000.0f;
		velocity.X = 0.0f;
		velocity.Z = 0.0f;
		if (swimming)
			velocity.Y = 0.0f;
		setVelocity(velocity);
		return;
	}
	if (m_has_walk_heading) {
		const float turn =
				(static_cast<float>(static_cast<int>(nextRandom() % 2001) - 1000) /
						1000.0f) *
				0.9f;
		m_walk_angle = std::remainder(m_walk_angle + turn, 2.0f * core::PI);
	} else {
		m_walk_angle = static_cast<float>(nextRandom() % 6284) / 1000.0f;
	}
	m_walk_factor = 0.55f + static_cast<float>(nextRandom() % 451) / 1000.0f;
	m_wander_remaining = 3.0f + static_cast<float>(nextRandom() % 3001) / 1000.0f;
	const float vertical =
			swimming ? static_cast<float>(static_cast<int>(nextRandom() % 701) - 350) /
							   1000.0f
					 : 0.0f;
	v3f direction(std::cos(m_walk_angle), vertical, std::sin(m_walk_angle));
	direction.normalize();
	if (!selectWalkDirection(&direction)) {
		m_wander_remaining = 0.5f;
		velocity.X = velocity.Z = 0.0f;
		if (swimming)
			velocity.Y = 0.0f;
		m_last_decision_failure = swimming ? "unsafe_water" : "unsafe_ground";
	} else {
		// selectWalkDirection may already have started a jump or drop. Keep its
		// velocity and let the next decision choose a goal after landing.
		if (m_is_jumping) {
			m_wander_remaining = 0.0f;
			return;
		}
		m_walk_angle = std::atan2(direction.Z, direction.X);
		m_has_walk_heading = true;
		const v3opos_t origin = getBasePosition();
		const aabb3f &box = m_prop.collisionbox;
		aabb3f world_collisionbox = box;
		world_collisionbox.MinEdge *= BS;
		world_collisionbox.MaxEdge *= BS;
		const float distance = 2.0f + static_cast<float>(nextRandom() % 4);
		for (float candidate_distance = distance; candidate_distance >= 1.0f;
				candidate_distance -= 0.5f) {
			const v3opos_t candidate =
					origin + v3opos_t(direction.X * candidate_distance * BS,
									 direction.Y * candidate_distance * BS,
									 direction.Z * candidate_distance * BS);
			if (m_definition->home_radius > 0.0f && m_has_home &&
					candidate.getDistanceFrom(intToFloat(m_home_position, BS)) >
							m_definition->home_radius * BS)
				continue;
			if (isObjectAvoidedAt(candidate) ||
					(m_prop.collideWithObjects &&
							collision_check_intersection(m_env, m_env->getGameDef(),
									world_collisionbox, oposToV3f(candidate), this,
									m_prop.collideWithObjects)))
				continue;
			if (swimming) {
				if (!canSwimAt(candidate, box) || isHardUnsafeAt(candidate))
					continue;
			} else if (!hasGroundSupport(candidate) || isHardUnsafeAt(candidate)) {
				continue;
			}
			m_wander_goal = candidate;
			m_has_wander_goal = true;
			break;
		}
		if (!m_has_wander_goal) {
			m_wander_remaining = 0.5f;
			velocity.X = 0.0f;
			velocity.Z = 0.0f;
			if (swimming)
				velocity.Y = 0.0f;
			m_last_decision_failure = "no_safe_wander_goal";
			setVelocity(velocity);
			return;
		}
		velocity.X = direction.X * m_walk_speed * m_walk_factor * BS;
		velocity.Z = direction.Z * m_walk_speed * m_walk_factor * BS;
		if (swimming)
			velocity.Y = direction.Y * m_walk_speed * m_walk_factor * BS;
	}
	setVelocity(velocity);
	if (!m_prop.automatic_face_movement_dir) {
		v3f rotation = getRotation();
		rotation.Y = std::atan2(velocity.Z, velocity.X) * core::RADTODEG;
		setRotation(rotation);
	}
}

bool FmMobSAO::hasGroundSupport(const v3opos_t &position) const
{
	const aabb3f &box = m_prop.collisionbox;
	const float margin = 0.02f * BS;
	const opos_t min_x = position.X + box.MinEdge.X * BS + margin;
	const opos_t max_x = position.X + box.MaxEdge.X * BS - margin;
	const opos_t min_z = position.Z + box.MinEdge.Z * BS + margin;
	const opos_t max_z = position.Z + box.MaxEdge.Z * BS - margin;
	const opos_t bottom = position.Y + box.MinEdge.Y * BS;
	for (opos_t x : {min_x, max_x}) {
		for (opos_t z : {min_z, max_z}) {
			if (!mobHasSupport(m_env->getMap(), v3opos_t(x, bottom, z)))
				return false;
		}
	}
	return true;
}

bool FmMobSAO::isFlightClearAt(const v3opos_t &position)
{
	if (isHardUnsafeAt(position) || isObjectAvoidedAt(position))
		return false;
	const aabb3f &box = m_prop.collisionbox;
	const v3opos_t inset(0.01f * BS, 0.01f * BS, 0.01f * BS);
	const v3pos_t min =
			oposToPos(position + v3opos_t::from(box.MinEdge) * BS + inset, BS);
	const v3pos_t max =
			oposToPos(position + v3opos_t::from(box.MaxEdge) * BS - inset, BS);
	if (max.X < min.X || max.Y < min.Y || max.Z < min.Z || max.X - min.X > 4 ||
			max.Y - min.Y > 4 || max.Z - min.Z > 4)
		return false;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	for (pos_t x = min.X; x <= max.X; ++x)
		for (pos_t y = min.Y; y <= max.Y; ++y)
			for (pos_t z = min.Z; z <= max.Z; ++z) {
				const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE)
					return false;
				const ContentFeatures &features = ndef->get(node);
				if (features.liquid_type != LIQUID_NONE ||
						features.damage_per_second > 0.0f ||
						itemgroup_get(features.groups, "lava") > 0)
					return false;
			}
	aabb3f collision_box = box;
	collision_box.MinEdge *= BS;
	collision_box.MaxEdge *= BS;
	return !collision_check_intersection(m_env, m_env->getGameDef(), collision_box,
			oposToV3f(position), this, m_prop.collideWithObjects);
}

bool FmMobSAO::tryStartBirdFlight(const v3f &direction, float vertical_speed,
		float lift_seconds, const v3opos_t *goal)
{
	if (m_definition->behavior != "bird" || m_is_flying || m_flight_cooldown > 0.0f ||
			m_definition->flight_distance < 3.0f ||
			m_definition->flight_duration <= 0.0f || lift_seconds <= 0.0f)
		return false;
	v3f forward(direction.X, 0.0f, direction.Z);
	if (forward.getLengthSQ() < 0.0001f) {
		const v3f velocity = getVelocity();
		forward = v3f(velocity.X, 0.0f, velocity.Z);
	}
	if (forward.getLengthSQ() < 0.0001f)
		return false;
	forward.normalize();

	const float duration = std::clamp(lift_seconds, 0.5f, 10.0f);
	const float horizontal_speed = std::max(2.0f, m_walk_speed * 2.0f);
	const float max_distance =
			std::min(m_definition->flight_distance, horizontal_speed * duration * 0.85f);
	if (max_distance < 3.0f)
		return false;
	const v3opos_t origin = getBasePosition();
	const float initial_goal_distance =
			goal ? static_cast<float>(origin.getDistanceFrom(*goal)) : 0.0f;
	const bool use_goal = goal && std::isfinite(initial_goal_distance) &&
						  initial_goal_distance > 2.0f * BS;
	bool have_goal_landing = false;
	v3opos_t goal_landing;
	v3f goal_heading;
	float best_goal_landing_score = std::numeric_limits<float>::max();
	const auto start_flight = [&](const v3opos_t &landing, const v3f &heading) {
		m_flight_landing = landing;
		m_flight_route.clear();
		m_flight_route_index = 0;
		m_has_flight_waypoint = false;
		m_has_flight_landing = true;
		m_is_flying = true;
		m_flight_timer = duration;
		m_flight_cooldown = m_definition->flight_cooldown;
		m_last_decision_failure.clear();
		v3f velocity = getVelocity();
		velocity.X = heading.X * horizontal_speed * BS;
		velocity.Z = heading.Z * horizontal_speed * BS;
		velocity.Y = std::max(velocity.Y, std::clamp(vertical_speed, 0.25f, 3.0f) * BS);
		setVelocity(velocity);
		return true;
	};
	// Straight, collision-checked flights do not need a path-search slot.
	// Longer detours share the server's bounded per-step mob path budget.
	const v3pos_t origin_node = oposToPos(origin, BS);
	const std::array<float, 5> angles = {
			0.0f, -0.3926991f, 0.3926991f, -0.7853982f, 0.7853982f};
	const pos_t min_distance = 3;
	const pos_t max_steps = static_cast<pos_t>(std::floor(max_distance / 2.0f));
	bool have_detour_landing = false;
	v3opos_t detour_landing;
	float best_detour_landing_score = std::numeric_limits<float>::max();
	for (pos_t step = max_steps; step >= 2; --step) {
		const float distance = std::min(max_distance, static_cast<float>(step * 2));
		for (const float angle : angles) {
			const float c = std::cos(angle);
			const float s = std::sin(angle);
			const float heading_x = forward.X * c - forward.Z * s;
			const float heading_z = forward.X * s + forward.Z * c;
			const pos_t dx = static_cast<pos_t>(std::lround(heading_x * distance));
			const pos_t dz = static_cast<pos_t>(std::lround(heading_z * distance));
			for (const pos_t dy : {0, 1, -1}) {
				const v3opos_t landing =
						intToFloat(origin_node + v3pos_t(dx, dy, dz), BS);
				if (std::hypot(landing.X - origin.X, landing.Z - origin.Z) <
								min_distance * BS ||
						!hasGroundSupport(landing) || !isFlightClearAt(landing))
					continue;
				if (m_has_home && m_definition->home_radius > 0.0f &&
						landing.getDistanceFrom(intToFloat(m_home_position, BS)) >
								m_definition->home_radius * BS)
					continue;

				const float cruise_height = std::max(origin.Y, landing.Y) + 1.5f * BS;
				const float horizontal_distance = static_cast<float>(
						std::hypot(landing.X - origin.X, landing.Z - origin.Z));
				const int samples = std::clamp(
						static_cast<int>(std::ceil(horizontal_distance / (0.5f * BS))), 2,
						32);
				bool clear = true;
				for (int i = 1; i <= samples; ++i) {
					const float t = static_cast<float>(i) / samples;
					float y;
					if (t < 0.2f)
						y = origin.Y + (cruise_height - origin.Y) * (t / 0.2f);
					else if (t > 0.8f)
						y = cruise_height +
							(landing.Y - cruise_height) * ((t - 0.8f) / 0.2f);
					else
						y = cruise_height;
					const v3opos_t sample(origin.X + (landing.X - origin.X) * t, y,
							origin.Z + (landing.Z - origin.Z) * t);
					if (!isFlightClearAt(sample)) {
						clear = false;
						break;
					}
				}
				if (!clear) {
					const float desired_distance = max_distance * 0.65f * BS;
					const float forward_distance =
							landing.X * forward.X + landing.Z * forward.Z -
							(origin.X * forward.X + origin.Z * forward.Z);
					const float lateral_distance =
							std::abs((landing.X - origin.X) * forward.Z -
									 (landing.Z - origin.Z) * forward.X);
					float score = std::abs(forward_distance - desired_distance) +
								  lateral_distance * 1.5f +
								  std::abs(landing.Y - origin.Y) * 0.5f;
					if (use_goal) {
						const float remaining =
								static_cast<float>(landing.getDistanceFrom(*goal));
						if (!std::isfinite(remaining) ||
								remaining >= initial_goal_distance - 0.1f * BS)
							continue;
						score = remaining + lateral_distance * 0.2f +
								std::abs(landing.Y - origin.Y) * 0.1f;
					}
					if (score < best_detour_landing_score) {
						best_detour_landing_score = score;
						detour_landing = landing;
						have_detour_landing = true;
					}
					continue;
				}

				const v3f heading(heading_x, 0.0f, heading_z);
				if (!use_goal)
					return start_flight(landing, heading);
				const float remaining =
						static_cast<float>(landing.getDistanceFrom(*goal));
				if (!std::isfinite(remaining) ||
						remaining >= initial_goal_distance - 0.1f * BS)
					continue;
				const float forward_distance = (landing.X - origin.X) * forward.X +
											   (landing.Z - origin.Z) * forward.Z;
				const float lateral_distance =
						std::abs((landing.X - origin.X) * forward.Z -
								 (landing.Z - origin.Z) * forward.X);
				const float score = remaining + lateral_distance * 0.2f -
									std::max(0.0f, forward_distance) * 0.05f;
				if (score < best_goal_landing_score) {
					best_goal_landing_score = score;
					goal_landing = landing;
					goal_heading = heading;
					have_goal_landing = true;
				}
			}
		}
	}
	if (have_goal_landing)
		return start_flight(goal_landing, goal_heading);
	if (have_detour_landing) {
		if (!m_env->getMobEnvironment().takeMobPathBudget()) {
			m_path_deferred = true;
			m_last_decision_failure = "flight_path_budget";
			return false;
		}
		struct FlightSearchNode
		{
			v3pos_t offset;
			float cost = std::numeric_limits<float>::max();
			u32 parent = std::numeric_limits<u32>::max();
			bool closed = false;
		};
		constexpr pos_t key_radius = 32;
		constexpr u32 key_width = 2 * key_radius + 1;
		const auto make_key = [](const v3pos_t &offset, u32 *key) {
			if (offset.X < -key_radius || offset.X > key_radius ||
					offset.Y < -key_radius || offset.Y > key_radius ||
					offset.Z < -key_radius || offset.Z > key_radius)
				return false;
			*key = (static_cast<u32>(offset.X + key_radius) * key_width +
						   static_cast<u32>(offset.Y + key_radius)) *
						   key_width +
				   static_cast<u32>(offset.Z + key_radius);
			return true;
		};
		const auto node_position = [&origin_node](const v3pos_t &offset) {
			return intToFloat(origin_node + offset, BS);
		};
		const v3pos_t goal_offset = oposToPos(detour_landing, BS) - origin_node;
		const v3pos_t start_offset(0, 0, 0);
		u32 start_key = 0;
		u32 goal_key = 0;
		bool found_route =
				make_key(start_offset, &start_key) && make_key(goal_offset, &goal_key);
		std::unordered_map<u32, FlightSearchNode> search_nodes;
		std::priority_queue<std::pair<float, u32>, std::vector<std::pair<float, u32>>,
				std::greater<>>
				open;
		if (found_route) {
			search_nodes.reserve(2048);
			search_nodes.emplace(start_key, FlightSearchNode{start_offset, 0.0f});
			const float goal_distance = static_cast<float>(
					std::hypot(goal_offset.X, goal_offset.Y, goal_offset.Z));
			open.emplace(goal_distance, start_key);
		}
		const v3pos_t directions[] = {v3pos_t(1, 0, 0), v3pos_t(-1, 0, 0),
				v3pos_t(0, 1, 0), v3pos_t(0, -1, 0), v3pos_t(0, 0, 1), v3pos_t(0, 0, -1)};
		const float route_radius = max_distance + 1.0f;
		unsigned int expanded = 0;
		while (found_route && !open.empty() && expanded < 512) {
			const u32 current_key = open.top().second;
			open.pop();
			auto current_it = search_nodes.find(current_key);
			if (current_it == search_nodes.end() || current_it->second.closed)
				continue;
			current_it->second.closed = true;
			++expanded;
			if (current_key == goal_key)
				break;
			const v3pos_t current_offset = current_it->second.offset;
			const float current_cost = current_it->second.cost;
			const v3opos_t current_position =
					current_key == start_key ? origin : node_position(current_offset);
			for (const v3pos_t &direction_step : directions) {
				const v3pos_t next_offset = current_offset + direction_step;
				if (std::abs(static_cast<s64>(next_offset.X)) > route_radius ||
						std::abs(static_cast<s64>(next_offset.Y)) > route_radius ||
						std::abs(static_cast<s64>(next_offset.Z)) > route_radius ||
						std::hypot(next_offset.X, next_offset.Y, next_offset.Z) >
								route_radius)
					continue;
				u32 next_key = 0;
				if (!make_key(next_offset, &next_key))
					continue;
				const v3opos_t next_position = node_position(next_offset);
				const v3opos_t midpoint =
						current_position + (next_position - current_position) * 0.5f;
				if (!isFlightClearAt(midpoint) || !isFlightClearAt(next_position))
					continue;
				const float step_cost = 1.0f + softAvoidanceCostAt(next_position) +
										softObjectAvoidanceCostAt(next_position) +
										softHazardAvoidanceCostAt(next_position);
				const float next_cost = current_cost + step_cost;
				auto next_it =
						search_nodes.try_emplace(next_key, FlightSearchNode{next_offset})
								.first;
				if (next_it->second.closed || next_cost >= next_it->second.cost)
					continue;
				next_it->second.cost = next_cost;
				next_it->second.parent = current_key;
				const float heuristic = static_cast<float>(std::hypot(
						goal_offset.X - next_offset.X, goal_offset.Y - next_offset.Y,
						goal_offset.Z - next_offset.Z));
				open.emplace(next_cost + heuristic, next_key);
			}
		}
		const auto goal_it = search_nodes.find(goal_key);
		found_route =
				found_route && goal_it != search_nodes.end() && goal_it->second.closed;
		std::vector<v3opos_t> flight_route;
		if (found_route) {
			std::vector<v3opos_t> reversed;
			u32 key = goal_key;
			for (unsigned int i = 0; key != start_key && i <= expanded; ++i) {
				auto node = search_nodes.find(key);
				if (node == search_nodes.end() ||
						node->second.parent == std::numeric_limits<u32>::max()) {
					found_route = false;
					break;
				}
				reversed.push_back(node_position(node->second.offset));
				key = node->second.parent;
			}
			if (key != start_key)
				found_route = false;
			if (found_route) {
				std::reverse(reversed.begin(), reversed.end());
				v3opos_t from = origin;
				std::size_t first = 0;
				while (first < reversed.size() && flight_route.size() < 32) {
					std::size_t last = reversed.size() - 1;
					for (;;) {
						const float distance =
								static_cast<float>(from.getDistanceFrom(reversed[last]));
						const int samples = std::clamp(
								static_cast<int>(std::ceil(distance / (0.35f * BS))), 2,
								32);
						bool clear = true;
						for (int i = 1; i <= samples; ++i) {
							const float t = static_cast<float>(i) / samples;
							const v3opos_t sample = from + (reversed[last] - from) * t;
							if (!isFlightClearAt(sample)) {
								clear = false;
								break;
							}
						}
						if (clear)
							break;
						if (last == first) {
							found_route = false;
							break;
						}
						--last;
					}
					if (!found_route)
						break;
					flight_route.push_back(reversed[last]);
					from = reversed[last];
					first = last + 1;
				}
			}
		}
		float route_distance = 0.0f;
		v3opos_t previous_point = origin;
		for (const v3opos_t &point : flight_route) {
			route_distance += static_cast<float>(previous_point.getDistanceFrom(point));
			previous_point = point;
		}
		route_distance +=
				static_cast<float>(previous_point.getDistanceFrom(detour_landing));
		if (found_route && !flight_route.empty() && route_distance <= max_distance * BS) {
			m_flight_landing = detour_landing;
			m_flight_route = std::move(flight_route);
			m_flight_route_index = 0;
			m_has_flight_waypoint = true;
			m_has_flight_landing = true;
			m_is_flying = true;
			m_flight_timer = duration;
			m_flight_cooldown = m_definition->flight_cooldown;
			m_last_decision_failure.clear();
			v3f velocity = getVelocity();
			v3f takeoff = oposToV3f(m_flight_route.front() - origin);
			const float horizontal_length = std::hypot(takeoff.X, takeoff.Z);
			if (horizontal_length > 0.01f) {
				velocity.X = takeoff.X / horizontal_length * horizontal_speed * BS;
				velocity.Z = takeoff.Z / horizontal_length * horizontal_speed * BS;
			}
			velocity.Y =
					std::max(velocity.Y, std::clamp(vertical_speed, 0.25f, 3.0f) * BS);
			setVelocity(velocity);
			return true;
		}
	}
	// Failed flight probes can include the bounded 3D search. Avoid repeating
	// that work on every decision while the local obstruction is unchanged.
	m_flight_cooldown = std::max(0.5f, std::min(2.0f, m_definition->flight_cooldown));
	return false;
}

bool FmMobSAO::canSwimAt(const v3opos_t &position, const aabb3f &box)
{
	return canSwimAtImpl(position, box, false, false);
}

bool FmMobSAO::canNavigateWaterAt(
		const v3opos_t &position, const aabb3f &box, bool reject_hazards)
{
	return canSwimAtImpl(position, box, true, reject_hazards);
}

bool FmMobSAO::canSwimAtImpl(const v3opos_t &position, const aabb3f &box,
		bool check_avoidance, bool reject_hazards)
{
	if (check_avoidance && m_definition->hazard_memory_seconds > 0.0f &&
			m_definition->hazard_memory_radius > 0.0f &&
			m_hazard_memory.remaining > 0.0f && m_hazard_memory.severity > 0.0f) {
		const v3opos_t remembered = intToFloat(m_hazard_memory.position, BS);
		const float candidate_distance =
				static_cast<float>(position.getDistanceFrom(remembered));
		const float current_distance =
				static_cast<float>(getBasePosition().getDistanceFrom(remembered));
		if (candidate_distance <= m_definition->hazard_memory_radius * BS &&
				candidate_distance + 0.02f * BS < current_distance)
			return false;
	}
	const v3opos_t inset(0.01f * BS, 0.01f * BS, 0.01f * BS);
	const v3pos_t min =
			oposToPos(position + v3opos_t::from(box.MinEdge) * BS + inset, BS);
	const v3pos_t max =
			oposToPos(position + v3opos_t::from(box.MaxEdge) * BS - inset, BS);
	if (max.X < min.X || max.Y < min.Y || max.Z < min.Z || max.X - min.X > 15 ||
			max.Y - min.Y > 15 || max.Z - min.Z > 15)
		return false;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	const bool check_avoid_nodes = check_avoidance && !m_avoid_node_ids.empty();
	for (pos_t x = min.X; x <= max.X; ++x)
		for (pos_t y = min.Y; y <= max.Y; ++y)
			for (pos_t z = min.Z; z <= max.Z; ++z) {
				const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE)
					return false;
				if (check_avoid_nodes &&
						std::binary_search(m_avoid_node_ids.begin(),
								m_avoid_node_ids.end(), node.getContent()))
					return false;
				const ContentFeatures &features = ndef->get(node);
				const bool lava = itemgroup_get(features.groups, "lava") > 0;
				const bool matching_liquid =
						m_definition->swims_in_lava
								? lava
								: itemgroup_get(features.groups, "water") > 0 && !lava;
				const bool immune_lava_damage = m_definition->swims_in_lava &&
												m_definition->contact_damage_immune &&
												lava;
				if (features.walkable ||
						(features.damage_per_second > 0 && !immune_lava_damage) ||
						features.liquid_type == LIQUID_NONE || !matching_liquid)
					return false;
				if (reject_hazards &&
						((features.damage_per_second > 0 && !immune_lava_damage) ||
								(lava && !immune_lava_damage)))
					return false;
			}
	return true;
}

void FmMobSAO::updateAmphibiousMode()
{
	updateAmphibiousMode(getBasePosition(), m_prop.collisionbox);
}

void FmMobSAO::updateAmphibiousMode(const v3opos_t &position, const aabb3f &box)
{
	m_amphibious_in_water = m_definition->amphibious && canSwimAt(position, box);
}

bool FmMobSAO::usesWaterMovement() const
{
	return m_definition->swims || m_amphibious_in_water;
}

bool FmMobSAO::findWaterFleeRefuge(
		const v3opos_t &threat_position, FmMobSAO *predator, v3opos_t *refuge)
{
	if (!predator || !refuge || (!m_definition->swims && !m_definition->amphibious) ||
			predator->isGone() || predator->getHP() == 0 ||
			(!std::binary_search(predator->m_definition->hunt_species.begin(),
					 predator->m_definition->hunt_species.end(), m_init_name) &&
					!std::any_of(predator->m_definition->hunt_groups.begin(),
							predator->m_definition->hunt_groups.end(),
							[&](const std::string &group) {
								return std::find(m_groups.begin(), m_groups.end(),
											   group) != m_groups.end();
							})))
		return false;
	const float initial_threat_distance =
			static_cast<float>(getBasePosition().getDistanceFrom(threat_position));
	aabb3f collisionbox = m_prop.collisionbox;
	collisionbox.MinEdge *= BS;
	collisionbox.MaxEdge *= BS;
	float best_score = -std::numeric_limits<float>::max();
	bool found = false;
	// Probe two bounded shells in all 26 directions. Full-body water checks
	// prove that the prey fits and the configured predator does not.
	for (const pos_t radius : {3, 6}) {
		for (pos_t dx = -1; dx <= 1; ++dx)
			for (pos_t dy = -1; dy <= 1; ++dy)
				for (pos_t dz = -1; dz <= 1; ++dz) {
					if (dx == 0 && dy == 0 && dz == 0)
						continue;
					v3f direction(static_cast<float>(dx), static_cast<float>(dy),
							static_cast<float>(dz));
					direction.normalize();
					const float travel = static_cast<float>(radius);
					const v3opos_t candidate =
							getBasePosition() + v3opos_t::from(direction) * (travel * BS);
					bool shoreline_route = true;
					if (m_definition->amphibious) {
						const unsigned int samples = static_cast<unsigned int>(
								std::clamp(std::ceil(travel / 0.5f), 1.0f, 12.0f));
						for (unsigned int sample_index = 1; sample_index <= samples;
								sample_index++) {
							const v3opos_t sample =
									getBasePosition() +
									v3opos_t::from(direction) *
											(static_cast<float>(sample_index) / samples *
													travel * BS);
							if ((!canSwimAt(sample, m_prop.collisionbox) &&
										!hasGroundSupport(sample)) ||
									isHardUnsafeAt(sample) || isObjectAvoidedAt(sample) ||
									collision_check_intersection(m_env,
											m_env->getGameDef(), collisionbox,
											oposToV3f(sample), this,
											m_prop.collideWithObjects)) {
								shoreline_route = false;
								break;
							}
						}
					}
					if (!canSwimAt(candidate, m_prop.collisionbox) || !shoreline_route ||
							((predator->m_definition->swims ||
									 predator->m_definition->amphibious) &&
									predator->canSwimAt(
											candidate, predator->m_prop.collisionbox)) ||
							isHardUnsafeAt(candidate) || isObjectAvoidedAt(candidate) ||
							collision_check_intersection(m_env, m_env->getGameDef(),
									collisionbox, oposToV3f(candidate), this,
									m_prop.collideWithObjects))
						continue;
					const float threat_distance = static_cast<float>(
							candidate.getDistanceFrom(threat_position));
					if (threat_distance < initial_threat_distance + 0.75f * BS)
						continue;
					const float score =
							threat_distance - initial_threat_distance - travel * 0.35f;
					if (score > best_score) {
						best_score = score;
						*refuge = candidate;
						found = true;
					}
				}
	}
	return found;
}

bool FmMobSAO::canEatItemAt(const v3opos_t &position)
{
	if (!usesWaterMovement())
		return true;
	const v3pos_t node_pos = oposToPos(position, BS);
	const MapNode node = m_env->getMap().getNodeTry(node_pos);
	if (node.getContent() == CONTENT_IGNORE)
		return false;
	const ContentFeatures &features = m_env->getGameDef()->ndef()->get(node);
	return !features.walkable && features.liquid_type != LIQUID_NONE &&
		   itemgroup_get(features.groups, "water") > 0 &&
		   canSwimAt(position, m_prop.collisionbox);
}

void FmMobSAO::applyFallDamage(const CollisionMoveResult &movement, bool was_supported)
{
	if (!m_prop.physical ||
			(!m_definition->fall_damage_enabled && !m_definition->alarm_on_impact))
		return;
	const float downward_speed = std::max(0.0f, -getVelocity().Y);
	if (was_supported)
		m_fall_damage_peak_speed = 0.0f;
	else
		m_fall_damage_peak_speed = std::max(m_fall_damage_peak_speed, downward_speed);

	const CollisionInfo *landing = nullptr;
	if (!was_supported && movement.touching_ground) {
		for (const CollisionInfo &collision : movement.collisions) {
			if (collision.axis != COLLISION_AXIS_Y || collision.old_speed.Y >= 0.0f ||
					collision.new_speed.Y < -0.01f * BS)
				continue;
			if (!landing || collision.old_speed.Y < landing->old_speed.Y)
				landing = &collision;
		}
	}
	if (landing && m_definition->alarm_on_impact && m_definition->alarm_radius > 0.0f &&
			m_alarm_cooldown <= 0.0f) {
		const float impact_speed =
				std::max(m_fall_damage_peak_speed, -landing->old_speed.Y) / BS;
		if (std::isfinite(impact_speed) &&
				impact_speed >= m_definition->alarm_impact_speed) {
			const v3opos_t position = getBasePosition();
			if (!publishAlarm(position, position))
				return;
		}
	}
	if (landing && m_definition->fall_damage_enabled &&
			!m_definition->fall_damage_immune && m_definition->behavior != "bird") {
		const float impact_speed =
				std::max(m_fall_damage_peak_speed, -landing->old_speed.Y) / BS;
		const float excess_speed = impact_speed - m_definition->fall_damage_speed;
		if (std::isfinite(excess_speed) && excess_speed > 0.0f &&
				m_definition->fall_damage_per_speed > 0.0f) {
			float surface_factor = 1.0f;
			float water_factor = 1.0f;
			v3pos_t support_position;
			if (landing->type == COLLISION_NODE) {
				const v3opos_t position = getBasePosition();
				const float foot_y =
						position.Y + m_prop.collisionbox.MinEdge.Y * BS - 0.05f * BS;
				support_position =
						oposToPos(v3opos_t(position.X, foot_y, position.Z), BS);
				const MapNode support = m_env->getMap().getNodeTry(support_position);
				if (support.getContent() != CONTENT_IGNORE) {
					const ContentFeatures &support_features =
							m_env->getGameDef()->ndef()->get(support);
					const int added_percent = itemgroup_get(
							support_features.groups, "fall_damage_add_percent");
					surface_factor =
							std::clamp(1.0f + static_cast<float>(added_percent) / 100.0f,
									0.0f, 5.0f);
					if (itemgroup_get(support_features.groups, "lava") <= 0) {
						unsigned int water_depth = 0;
						const NodeDefManager *ndef = m_env->getGameDef()->ndef();
						for (pos_t depth = 1; depth <= 16; ++depth) {
							const MapNode water = m_env->getMap().getNodeTry(
									support_position + v3pos_t(0, depth, 0));
							if (water.getContent() == CONTENT_IGNORE)
								break;
							const ContentFeatures &features = ndef->get(water);
							if (features.liquid_type == LIQUID_NONE ||
									itemgroup_get(features.groups, "water") <= 0 ||
									features.damage_per_second > 0 ||
									itemgroup_get(features.groups, "lava") > 0)
								break;
							++water_depth;
						}
						if (water_depth > 0) {
							water_factor =
									water_depth >= m_definition
															->fall_damage_deep_water_depth
											? m_definition->fall_damage_deep_water_factor
											: m_definition
													  ->fall_damage_shallow_water_factor;
						}
					}
				}
			}
			const float weight_factor =
					m_definition->fall_damage_weight_scaling
							? std::clamp(std::sqrt(m_definition->weight), 0.5f, 2.0f)
							: 1.0f;
			const float damage = excess_speed * m_definition->fall_damage_per_speed *
								 weight_factor * surface_factor * water_factor;
			const int hp_damage =
					std::isfinite(damage)
							? static_cast<int>(std::lround(std::clamp(
									  damage, 0.0f, static_cast<float>(getHP()))))
							: 0;
			if (hp_damage > 0) {
				rememberHazard(oposToPos(getBasePosition(), BS), "fall", hp_damage);
				setHP(static_cast<s32>(getHP()) - hp_damage,
						PlayerHPChangeReason(PlayerHPChangeReason::FALL));
			}
		}
	}
	const bool supported_now =
			movement.touching_ground || hasGroundSupport(getBasePosition());
	m_fall_damage_was_supported = supported_now;
	m_fall_damage_has_support_state = true;
	if (supported_now)
		m_fall_damage_peak_speed = 0.0f;
}

float FmMobSAO::getMovementDropHeight()
{
	if (m_definition->drop_height < 0.0f)
		return static_cast<float>(FM_MOB_MAX_GROUND_DROP);
	float max_drop = std::min(
			m_definition->drop_height, static_cast<float>(FM_MOB_MAX_GROUND_DROP));
	if (!m_definition->fall_damage_enabled || m_definition->fall_damage_immune ||
			m_definition->behavior == "bird")
		return max_drop;
	const float gravity = std::max(0.5f * BS, -getAcceleration().Y) / BS;
	if (!std::isfinite(gravity) || gravity <= 0.0f ||
			!std::isfinite(m_definition->fall_damage_speed) ||
			m_definition->fall_damage_speed <= 0.0f)
		return max_drop;
	const float safe_height = m_definition->fall_damage_speed *
							  m_definition->fall_damage_speed / (2.0f * gravity) * 0.9f;
	return std::min(max_drop, std::max(0.0f, safe_height));
}
