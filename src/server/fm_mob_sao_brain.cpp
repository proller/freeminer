#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

void FmMobSAO::updateDecision()
{
	if (isGone())
		return;
	tickWildlifeDecisionTreeNode();
}

void FmMobSAO::runScheduledDecision()
{
	updateAmphibiousMode();
	m_decision_queued = false;
	if (isGone() || m_is_jumping)
		return;
	FmMobPhaseTimer phase_timer(m_env, FmMobTimingPhase::Decision);
	const bool trace_decision = isLogSelected(FmMobTraceFamily::Decision) && tracestream;
	const auto decision_started = trace_decision
										  ? std::chrono::steady_clock::now()
										  : std::chrono::steady_clock::time_point{};
	const std::string old_goal =
			isLogSelected(FmMobTraceFamily::Decision) && verbosestream ? m_current_goal
																	   : std::string();
	updateDecision();
	if (isLogSelected(FmMobTraceFamily::Decision) && verbosestream &&
			old_goal != m_current_goal) {
		if (m_diag_goal_cooldown <= 0.0f) {
			verbosestream << "[fm_mob] event=goal_change reason=decision species="
						  << m_init_name << " guid=" << getGUID() << " id=" << m_id
						  << " from=" << old_goal << " to=" << m_current_goal
						  << " failure="
						  << (m_last_decision_failure.empty() ? "none"
															  : m_last_decision_failure)
						  << std::endl;
			m_diag_goal_cooldown = 5.0f;
		} else if (m_diag_goal_suppressed < std::numeric_limits<u32>::max()) {
			++m_diag_goal_suppressed;
		}
	}
	if (trace_decision) {
		++m_diag_decision_sequence;
		if (m_diag_trace_elapsed >= 4.0f) {
			m_diag_trace_elapsed = 0.0f;
			const v3pos_t pos = oposToPos(getBasePosition(), BS);
			const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
					std::chrono::steady_clock::now() - decision_started)
											.count();
			tracestream << "[fm_mob] event=decision_sample reason=periodic species="
						<< m_init_name << " guid=" << getGUID() << " id=" << m_id
						<< " seq=" << m_diag_decision_sequence
						<< " tier=" << (int)m_distance_tier << " goal=" << m_current_goal
						<< " hp=" << getHP() << '/' << m_prop.hp_max
						<< " hunger=" << m_hunger << " heat=" << m_last_heat
						<< " thermal=" << m_thermal_damage
						<< " contact=" << m_node_contact_damage
						<< " breath=" << m_breath_remaining
						<< " nearby=" << m_nearby_objects.size()
						<< " threat=" << (m_has_threat ? 1 : 0)
						<< " target_present=" << (getSelectedTarget().empty() ? 0 : 1)
						<< " score_flee=" << m_goal_scores[0]
						<< " score_food=" << m_goal_scores[1]
						<< " score_home=" << m_goal_scores[2]
						<< " score_wander=" << m_goal_scores[3]
						<< " candidates=flee:" << m_goal_evaluated[0] << "/"
						<< m_goal_eligible[0] << "/" << m_goal_reasons[0]
						<< ",food:" << m_goal_evaluated[1] << "/" << m_goal_eligible[1]
						<< "/" << m_goal_reasons[1] << ",home:" << m_goal_evaluated[2]
						<< "/" << m_goal_eligible[2] << "/" << m_goal_reasons[2]
						<< ",wander:" << m_goal_evaluated[3] << "/" << m_goal_eligible[3]
						<< "/" << m_goal_reasons[3] << " failure="
						<< (m_last_decision_failure.empty() ? "none"
															: m_last_decision_failure)
						<< " pos_nodes=" << pos.X << "," << pos.Y << "," << pos.Z
						<< " elapsed_us=" << elapsed_us << std::endl;
		}
	}
}

u32 FmMobSAO::nextRandom()
{
	u32 value = m_rng_state;
	value ^= value << 13;
	value ^= value >> 17;
	value ^= value << 5;
	m_rng_state = value ? value : 1;
	return m_rng_state;
}

std::string FmMobSAO::getSelectedTarget() const
{
	if (m_has_threat)
		return m_threat_object_guid;
	if (!m_hunt_target_guid.empty()) {
		return m_hunt_target_guid;
	}
	if (m_mate_id != 0) {
		return m_mate_guid;
	}
	if (m_has_food_target)
		return m_food_object_guid;
	if (m_has_food_node_target) {
		std::ostringstream target;
		target << m_food_node_target;
		return target.str();
	}
	return {};
}
