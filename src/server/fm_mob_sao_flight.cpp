#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

void FmMobSAO::updateFlightMovement(float dtime)
{
	if (m_is_flying) {
		if (m_has_flight_landing && (!hasGroundSupport(m_flight_landing) ||
											!isFlightClearAt(m_flight_landing))) {
			m_has_flight_landing = false;
			m_has_flight_waypoint = false;
			m_flight_route.clear();
			m_flight_route_index = 0;
		}
		const v3f velocity = getVelocity();
		const v3opos_t position = getBasePosition();
		while (m_has_flight_waypoint && m_flight_route_index < m_flight_route.size() &&
				position.getDistanceFrom(m_flight_route[m_flight_route_index]) <=
						0.65f * BS)
			++m_flight_route_index;
		m_has_flight_waypoint = m_flight_route_index < m_flight_route.size();
		const v3opos_t flight_target = m_has_flight_waypoint
											   ? m_flight_route[m_flight_route_index]
											   : m_flight_landing;
		const float lookahead = std::clamp(dtime, 0.15f, 0.35f);
		constexpr float diagonal = 0.70710678f;
		const float headings[][2] = {
				{1.0f, 0.0f}, {diagonal, diagonal}, {diagonal, -diagonal}};
		const float heading_penalties[] = {0.0f, 0.2f, 0.2f};
		float best_score = std::numeric_limits<float>::max();
		v3f best_velocity = velocity;
		bool found_clear_heading = false;
		aabb3f flight_box = m_prop.collisionbox;
		flight_box.MinEdge *= BS;
		flight_box.MaxEdge *= BS;
		for (std::size_t heading = 0; heading < 3; ++heading) {
			v3f candidate_velocity = velocity;
			candidate_velocity.X = (velocity.X * headings[heading][0] -
									velocity.Z * headings[heading][1]);
			candidate_velocity.Z = (velocity.X * headings[heading][1] +
									velocity.Z * headings[heading][0]);
			const v3opos_t delta = v3opos_t::from(candidate_velocity) * lookahead;
			const int samples = std::clamp(
					static_cast<int>(std::ceil(delta.getLength() / (0.25f * BS))), 1, 8);
			float avoidance_cost = 0.0f;
			bool blocked = false;
			for (int sample_index = 1; sample_index <= samples; ++sample_index) {
				const v3opos_t sample =
						position + delta * (static_cast<float>(sample_index) / samples);
				if (isAvoidedAt(sample) || isDangerousAt(sample) ||
						isObjectAvoidedAt(sample) ||
						collision_check_intersection(m_env, m_env->getGameDef(),
								flight_box, oposToV3f(sample), this,
								m_prop.collideWithObjects)) {
					blocked = true;
					break;
				}
				avoidance_cost += softAvoidanceCostAt(sample) +
								  softObjectAvoidanceCostAt(sample) +
								  softHazardAvoidanceCostAt(sample);
			}
			if (blocked)
				continue;
			float score = heading_penalties[heading] + avoidance_cost / samples;
			if (m_current_goal == "temperature_seek" && m_has_comfort_goal) {
				v3opos_t flight_goal = m_has_flight_waypoint
											   ? m_flight_route[m_flight_route_index]
											   : m_comfort_goal;
				if (!m_has_flight_waypoint && m_path_index < m_path.size())
					flight_goal = intToFloat(m_path[m_path_index], BS);
				v3f desired = oposToV3f(flight_goal - position);
				desired.Y = 0.0f;
				v3f candidate_heading = candidate_velocity;
				candidate_heading.Y = 0.0f;
				if (desired.getLengthSQ() > 0.01f &&
						candidate_heading.getLengthSQ() > 0.01f) {
					desired.normalize();
					candidate_heading.normalize();
					const float alignment = std::clamp(
							candidate_heading.dotProduct(desired), -1.0f, 1.0f);
					score += 1.0f - alignment;
				}
			}
			if (m_has_flight_landing) {
				v3f desired = oposToV3f(flight_target - position);
				desired.Y = 0.0f;
				v3f candidate_heading = candidate_velocity;
				candidate_heading.Y = 0.0f;
				if (desired.getLengthSQ() > 0.01f &&
						candidate_heading.getLengthSQ() > 0.01f) {
					desired.normalize();
					candidate_heading.normalize();
					score += 1.5f *
							 (1.0f - std::clamp(candidate_heading.dotProduct(desired),
											 -1.0f, 1.0f));
				}
			}
			if (score < best_score) {
				best_score = score;
				best_velocity = candidate_velocity;
				found_clear_heading = true;
			}
		}
		if (found_clear_heading) {
			if (m_has_flight_landing) {
				const float horizontal_distance = static_cast<float>(std::hypot(
						flight_target.X - position.X, flight_target.Z - position.Z));
				if (m_flight_timer > 0.0f) {
					const float target_height =
							m_has_flight_waypoint
									? m_flight_route[m_flight_route_index].Y
									: m_flight_landing.Y +
											  (horizontal_distance > 2.0f * BS ? 1.5f
																			   : 0.6f) *
													  BS;
					const float vertical_error = target_height - position.Y;
					best_velocity.Y =
							std::clamp(vertical_error * 0.8f, -0.5f * BS, 0.75f * BS);
				} else {
					best_velocity.Y = std::min(best_velocity.Y, -0.25f * BS);
				}
				if (horizontal_distance < 1.5f * BS) {
					const float approach =
							std::clamp(horizontal_distance / (1.5f * BS), 0.15f, 1.0f);
					best_velocity.X *= approach;
					best_velocity.Z *= approach;
				}
				if (horizontal_distance <= 1.0f * BS && !m_has_flight_waypoint &&
						position.Y >= m_flight_landing.Y) {
					m_flight_timer = 0.0f;
					best_velocity.Y = std::min(best_velocity.Y, -0.25f * BS);
				}
			}
			if (best_velocity != velocity)
				setVelocity(best_velocity);
		} else {
			v3f stopped_velocity = velocity;
			stopped_velocity.X = stopped_velocity.Z = 0.0f;
			if (stopped_velocity.Y > 0.0f)
				stopped_velocity.Y = 0.0f;
			setVelocity(stopped_velocity);
			m_flight_timer = 0.0f;
			m_has_flight_landing = false;
			m_has_flight_waypoint = false;
			m_flight_route.clear();
			m_flight_route_index = 0;
			m_decision_timer = m_decision_interval;
		}
	}
}
