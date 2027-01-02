#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"
#include "server/fm_mob_behavior_tree.h"

using namespace fm_mob_sao_detail;

bool FmMobSAO::updateBrainDecisionV2(bool food_available, float food_distance,
		ServerActiveObject *food_candidate, bool has_node_food,
		v3pos_t node_food_position, ServerActiveObject *validated_hunt_target,
		bool *hunt_intent_selected)
{
	if (hunt_intent_selected)
		*hunt_intent_selected = false;
	if (m_definition->brain_mode == "rules" || !m_brain_model_v2)
		return false;
	const auto &tree = m_behavior_tree;
	const bool hazard = m_path_failed || isAvoidedAt(getBasePosition());
	const bool threat_present = m_neural_threat_present != 0;
	const auto threat_proximity = m_neural_threat_proximity;
	const bool has_follow_selectors =
			m_definition->follow_radius > 0.0f &&
			(!m_definition->follow_species.empty() ||
					!m_definition->follow_factions.empty() ||
					!m_definition->follow_groups.empty() ||
					!m_definition->follow_lua_entities.empty() ||
					!m_definition->follow_lua_groups.empty() ||
					m_definition->follow_players);
	v3opos_t herd_target;
	const bool has_regroup_target =
			has_follow_selectors || findCurrentHerdTarget(&herd_target);
	const auto eligible = [&] {
		auto actions = wildlifeTreeEligibleActions(
				food_available, hazard, has_regroup_target, tree.allowed);
		if (tree.allows_hunt && validated_hunt_target &&
				!validated_hunt_target->isGone() && m_env &&
				m_env->getActiveObject(validated_hunt_target->getId()) ==
						validated_hunt_target)
			actions |= 1u << static_cast<unsigned int>(fm_mob_brain::GoalV2::Hunt);
		return actions;
	};
	if (m_brain_future_v2.valid()) {
		const bool same_hunt_target =
				m_brain_v2_pending_hunt_id ==
						(validated_hunt_target ? validated_hunt_target->getId() : 0) &&
				m_brain_v2_pending_hunt_guid ==
						(validated_hunt_target ? validated_hunt_target->getGUID()
											   : std::string{});
		if (m_brain_pending_remaining <= 0.0f || m_brain_pending_tree != tree.kind ||
				!same_hunt_target || m_brain_pending_goal != m_current_goal ||
				m_brain_pending_eligible != eligible() ||
				m_brain_v2_pending_threat_present !=
						(threat_present ? fm_mob_brain::SCALE : 0) ||
				m_brain_v2_pending_threat_proximity != threat_proximity) {
			if (m_brain_pending_trace && tracestream)
				tracestream << "[fm_mob] event=brain_discarded species=" << m_init_name
							<< " guid=" << getGUID() << " job=" << m_brain_pending_id
							<< " schema=fmb2 reason=state_changed" << std::endl;
			if (m_brain_cancel)
				m_brain_cancel->store(true, std::memory_order_relaxed);
			m_brain_cancel.reset();
			m_brain_future_v2 = std::future<FmMobBrainV2Result>{};
			m_brain_pending_goal.clear();
			m_brain_v2_pending_hunt_id = 0;
			m_brain_v2_pending_hunt_guid.clear();
			++m_brain_next_id;
			return false;
		}
		if (m_brain_future_v2.wait_for(std::chrono::seconds(0)) !=
				std::future_status::ready)
			return m_definition->brain_mode == "active";
		FmMobBrainV2Result result;
		try {
			result = m_brain_future_v2.get();
		} catch (const std::exception &error) {
			if (m_brain_pending_trace && tracestream)
				tracestream << "[fm_mob] event=brain_fallback species=" << m_init_name
							<< " guid=" << getGUID() << " job=" << m_brain_pending_id
							<< " schema=fmb2 reason=" << error.what() << std::endl;
			m_brain_cancel.reset();
			m_brain_pending_goal.clear();
			m_brain_pending_trace = false;
			return false;
		}
		const auto submitted_tree = m_brain_pending_tree;
		const auto submitted_eligible = m_brain_pending_eligible;
		const auto submitted_goal = m_brain_pending_goal;
		const auto submitted_id = m_brain_pending_id;
		const auto submitted_scores = m_brain_v2_pending_base_scores;
		const auto submitted_margin = m_brain_v2_pending_switch_margin;
		const bool submitted_trace = m_brain_pending_trace;
		const auto submitted_model_id = m_brain_model_v2->id;
		m_brain_cancel.reset();
		m_brain_pending_goal.clear();
		const bool selected_hunt =
				result.selected == static_cast<int>(fm_mob_brain::GoalV2::Hunt);
		m_brain_v2_pending_hunt_id = 0;
		m_brain_v2_pending_hunt_guid.clear();
		if (!result.valid || submitted_id != m_brain_next_id ||
				submitted_tree != tree.kind || submitted_goal != m_current_goal ||
				submitted_eligible != eligible() || !m_env || isGone() ||
				m_env->getActiveObject(m_id) != this || result.selected < 0 ||
				result.selected >= static_cast<int>(fm_mob_brain::FMB2_OUTPUTS) ||
				(selected_hunt && !validated_hunt_target)) {
			if (submitted_trace && tracestream)
				tracestream << "[fm_mob] event=brain_stale_result species=" << m_init_name
							<< " guid=" << getGUID() << " job=" << submitted_id
							<< " schema=fmb2" << std::endl;
			return false;
		}
		static constexpr const char *goal_names[] = {"idle", "wander", "forage",
				"return_home", "seek_shelter", "regroup", "hunt"};
		if (submitted_trace && tracestream) {
			tracestream << "[fm_mob] event=brain_result species=" << m_init_name
						<< " tree="
						<< fm_mob_behavior_tree::wildlife_profile_name(tree.kind)
						<< " guid=" << getGUID()
						<< " session=" << fm_mob_trace_session_id()
						<< " mode=" << m_definition->brain_mode
						<< " schema=fmb2 job=" << submitted_id
						<< " model_id=" << submitted_model_id
						<< " submitted_goal=" << submitted_goal
						<< " current_goal=" << m_current_goal
						<< " proposed=" << goal_names[result.selected]
						<< " switch_margin=" << submitted_margin
						<< " eligible=" << submitted_eligible << " scores=";
			for (const auto score : submitted_scores)
				tracestream << score << ',';
			tracestream << " residuals=";
			for (const auto residual : result.residuals)
				tracestream << residual << ',';
			if (selected_hunt && validated_hunt_target)
				tracestream << " target_id=" << validated_hunt_target->getId()
							<< " target_guid=" << validated_hunt_target->getGUID();
			tracestream << std::endl;
		}
		m_brain_pending_trace = false;
		if (m_definition->brain_mode != "active")
			return false;
		return fm_mob_behavior_tree::tick_neural_selector_v2(
				tree, result.selected, eligible(), [&](fm_mob_brain::GoalV2 goal) {
					if (goal == fm_mob_brain::GoalV2::Hunt) {
						// Hand the selected, revalidated target to the surrounding
						// selected-target tree leaf, which owns the full hunt lifecycle.
						if (!hunt_intent_selected)
							return false;
						*hunt_intent_selected = true;
						return true;
					}
					return tickWildlifeActionTreeLeaf(
							static_cast<fm_mob_brain::Goal>(goal), false, food_candidate,
							has_node_food, node_food_position);
				});
	}

	FmMobBrainV2Job job;
	job.model = m_brain_model_v2;
	job.snapshot.eligible = eligible();
	m_brain_v2_pending_hunt_id =
			validated_hunt_target ? validated_hunt_target->getId() : 0;
	m_brain_v2_pending_hunt_guid =
			validated_hunt_target ? validated_hunt_target->getGUID() : std::string{};
	const float scale = static_cast<float>(fm_mob_brain::SCALE);
	job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV2::Idle)] =
			static_cast<std::int16_t>(std::lround(scale * 0.2f));
	job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV2::Wander)] =
			static_cast<std::int16_t>(std::lround(scale * 0.6f));
	if (food_available)
		job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV2::Forage)] =
				static_cast<std::int16_t>(std::lround(scale * 0.8f));
	if (m_has_home && m_definition->home_radius > 0.0f &&
			getBasePosition().getDistanceFrom(intToFloat(m_home_position, BS)) >
					m_definition->home_radius * BS)
		job.snapshot
				.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV2::ReturnHome)] =
				static_cast<std::int16_t>(std::lround(scale * 0.75f));
	if (job.snapshot.eligible &
			(1u << static_cast<unsigned int>(fm_mob_brain::GoalV2::SeekShelter)))
		job.snapshot.base_scores[static_cast<std::size_t>(
				fm_mob_brain::GoalV2::SeekShelter)] =
				static_cast<std::int16_t>(std::lround(scale * (hazard ? 0.75f : 0.0f)));
	if (has_regroup_target)
		job.snapshot
				.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV2::Regroup)] =
				static_cast<std::int16_t>(std::lround(scale * 0.65f));
	if (validated_hunt_target) {
		const float hunt_radius =
				std::max({m_definition->hunt_radius,
						m_definition->defend_allies ? m_definition->defend_radius : 0.0f,
						m_definition->assist_allies ? m_definition->assist_radius
													: 0.0f}) *
				BS;
		const float hunt_distance = static_cast<float>(
				validated_hunt_target->getBasePosition().getDistanceFrom(
						getBasePosition()));
		const float proximity =
				hunt_radius > 0.0f
						? std::clamp(1.0f - hunt_distance / hunt_radius, 0.0f, 1.0f)
						: 0.0f;
		const float profile_bias = fm_mob_behavior_tree::hunt_priority_bias(tree.kind);
		job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV2::Hunt)] =
				static_cast<std::int16_t>(
						std::lround(scale * (0.50f + 0.25f * proximity + profile_bias)));
	}
	for (std::size_t i = 0; i < fm_mob_brain::OUTPUTS; ++i)
		job.snapshot.base_scores[i] += fm_mob_behavior_tree::neural_priority_bias(
				tree, static_cast<fm_mob_brain::Goal>(i));
	job.current_goal = -1;
	if (m_current_goal == "idle")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV2::Idle);
	else if (m_current_goal == "wander")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV2::Wander);
	else if (m_current_goal == "food")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV2::Forage);
	else if (m_current_goal == "return_home")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV2::ReturnHome);
	else if (m_current_goal == "seek_shelter")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV2::SeekShelter);
	else if (m_current_goal == "regroup")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV2::Regroup);
	job.switch_margin = static_cast<std::int16_t>(std::lround(scale * 0.05f));
	m_brain_v2_pending_base_scores = job.snapshot.base_scores;
	m_brain_v2_pending_switch_margin = job.switch_margin;
	std::array<float, fm_mob_brain::INPUTS> features{};
	features[static_cast<std::size_t>(fm_mob_brain::Feature::Health)] =
			m_prop.hp_max ? float(getHP()) / m_prop.hp_max : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::Satiety)] =
			m_definition->hunger_max > 0.0f ? m_hunger / m_definition->hunger_max : 0.0f;
	float thermal_stress = 0.0f;
	if (m_has_heat_sample && m_definition->cold_damage_rate > 0.0f)
		thermal_stress -= std::max(0.0f, m_definition->cold_below - m_last_heat) / 100.0f;
	if (m_has_heat_sample && m_definition->hot_damage_rate > 0.0f)
		thermal_stress += std::max(0.0f, m_last_heat - m_definition->hot_above) / 100.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::ThermalStress)] =
			thermal_stress;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::Hazard)] =
			hazard ? 1.0f : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::ThreatPresent)] =
			threat_present ? 1.0f : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::ThreatProximity)] =
			static_cast<float>(threat_proximity) / fm_mob_brain::SCALE;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::FoodPresent)] =
			food_available ? 1.0f : 0.0f;
	if (food_available && m_definition->food_radius > 0.0f)
		features[static_cast<std::size_t>(fm_mob_brain::Feature::FoodProximity)] =
				1.0f - food_distance / (m_definition->food_radius * BS);
	if (m_has_home && m_definition->sensing_radius > 0.0f)
		features[static_cast<std::size_t>(fm_mob_brain::Feature::HomeDistance)] =
				getBasePosition().getDistanceFrom(intToFloat(m_home_position, BS)) /
				(m_definition->sensing_radius * BS);
	features[static_cast<std::size_t>(fm_mob_brain::Feature::PathFailure)] =
			m_path_failed ? 1.0f : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::GoalElapsed)] =
			std::min(m_goal_elapsed, 30.0f) / 30.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::GoalEligible)] =
			job.current_goal >= 0 && (job.snapshot.eligible & (1u << job.current_goal))
					? 1.0f
					: 0.0f;
	if (!fm_mob_brain::quantize(features, job.snapshot.inputs))
		return false;
	m_brain_pending_id = ++m_brain_next_id;
	m_brain_pending_goal = m_current_goal;
	m_brain_pending_tree = tree.kind;
	m_brain_pending_eligible = job.snapshot.eligible;
	m_brain_v2_pending_threat_present = job.snapshot.inputs[static_cast<std::size_t>(
			fm_mob_brain::Feature::ThreatPresent)];
	m_brain_v2_pending_threat_proximity = job.snapshot.inputs[static_cast<std::size_t>(
			fm_mob_brain::Feature::ThreatProximity)];
	m_brain_pending_remaining = std::max(1.0f, m_decision_interval * 2.0f);
	m_brain_pending_trace = isLogSelected(FmMobTraceFamily::Brain) && tracestream &&
							m_brain_trace_elapsed >= 4.0f &&
							fm_mob_trace_reserve_brain_capture();
	job.cancel = std::make_shared<std::atomic_bool>(false);
	m_brain_cancel = job.cancel;
	m_brain_future_v2 = m_env->getMobEnvironment().getMobWorkerPool().evaluateV2(
			job, getWorkerOwner());
	if (m_brain_pending_trace) {
		m_brain_trace_elapsed = 0.0f;
		static constexpr const char *goal_names[] = {"idle", "wander", "forage",
				"return_home", "seek_shelter", "regroup", "hunt"};
		tracestream << "[fm_mob] event=brain_submitted species=" << m_init_name
					<< " tree=" << fm_mob_behavior_tree::wildlife_profile_name(tree.kind)
					<< " guid=" << getGUID() << " session=" << fm_mob_trace_session_id()
					<< " schema=fmb2 job=" << m_brain_pending_id
					<< " current=" << m_current_goal << " current_id=" << job.current_goal
					<< " margin=" << job.switch_margin
					<< " mask=" << job.snapshot.eligible << " inputs=";
		for (const auto value : job.snapshot.inputs)
			tracestream << value << ',';
		tracestream << " scores=";
		for (const auto value : job.snapshot.base_scores)
			tracestream << value << ',';
		if (validated_hunt_target)
			tracestream << " target_id=" << validated_hunt_target->getId()
						<< " target_guid=" << validated_hunt_target->getGUID();
		tracestream << " goal_names=";
		for (const auto *goal_name : goal_names)
			tracestream << goal_name << ',';
		tracestream << std::endl;
	}
	if (m_brain_future_v2.valid() && m_brain_future_v2.wait_for(std::chrono::seconds(
											 0)) == std::future_status::ready)
		return updateBrainDecisionV2(food_available, food_distance, food_candidate,
				has_node_food, node_food_position, validated_hunt_target);
	return m_definition->brain_mode == "active";
}

bool FmMobSAO::updateBrainDecisionV3(bool food_available, float food_distance,
		ServerActiveObject *food_candidate, bool has_node_food,
		v3pos_t node_food_position, ServerActiveObject *validated_hunt_target,
		bool *hunt_intent_selected)
{
	if (hunt_intent_selected)
		*hunt_intent_selected = false;
	if (m_definition->brain_mode == "rules" || !m_brain_model_v3)
		return false;
	const auto &tree = m_behavior_tree;
	const bool hazard = m_path_failed || isAvoidedAt(getBasePosition());
	const bool threat_present = m_neural_threat_present != 0;
	const auto threat_proximity = m_neural_threat_proximity;
	const bool separate_follow_goal = m_definition->brain_mode == "active" &&
									  static_cast<bool>(m_brain_model_v3) &&
									  tree.allows_follow;
	const bool has_follow_selectors =
			tree.allows_follow && m_definition->follow_radius > 0.0f &&
			(!m_definition->follow_species.empty() ||
					!m_definition->follow_factions.empty() ||
					!m_definition->follow_groups.empty() ||
					!m_definition->follow_lua_entities.empty() ||
					!m_definition->follow_lua_groups.empty() ||
					m_definition->follow_players);
	v3opos_t herd_target;
	const bool has_regroup_target = (!separate_follow_goal && has_follow_selectors) ||
									findCurrentHerdTarget(&herd_target);
	const auto eligible = [&] {
		auto actions = wildlifeTreeEligibleActions(
				food_available, hazard, has_regroup_target, tree.allowed);
		if (tree.allows_hunt && validated_hunt_target &&
				!validated_hunt_target->isGone() && m_env &&
				m_env->getActiveObject(validated_hunt_target->getId()) ==
						validated_hunt_target)
			actions |= 1u << static_cast<unsigned int>(fm_mob_brain::GoalV3::Hunt);
		const bool has_valid_follow_target =
				has_follow_selectors && tickFollowTreeLeaf(getBasePosition(), false) &&
				m_follow_target_id != 0;
		if (has_valid_follow_target)
			actions |= 1u << static_cast<unsigned int>(fm_mob_brain::GoalV3::Follow);
		return actions;
	};
	if (m_brain_future_v3.valid()) {
		const auto current_eligible = eligible();
		const bool same_hunt_target =
				m_brain_v3_pending_hunt_id ==
						(validated_hunt_target ? validated_hunt_target->getId() : 0) &&
				m_brain_v3_pending_hunt_guid ==
						(validated_hunt_target ? validated_hunt_target->getGUID()
											   : std::string{});
		const bool same_follow_target =
				m_brain_v3_pending_follow_id == m_follow_target_id &&
				m_brain_v3_pending_follow_guid == m_follow_target_guid;
		if (m_brain_pending_remaining <= 0.0f || m_brain_pending_tree != tree.kind ||
				!same_hunt_target || !same_follow_target ||
				m_brain_pending_goal != m_current_goal ||
				m_brain_pending_eligible != current_eligible ||
				m_brain_v3_pending_threat_present !=
						(threat_present ? fm_mob_brain::SCALE : 0) ||
				m_brain_v3_pending_threat_proximity != threat_proximity) {
			if (m_brain_pending_trace && tracestream)
				tracestream << "[fm_mob] event=brain_discarded species=" << m_init_name
							<< " guid=" << getGUID() << " job=" << m_brain_pending_id
							<< " schema=fmb3 reason=state_changed" << std::endl;
			if (m_brain_cancel)
				m_brain_cancel->store(true, std::memory_order_relaxed);
			m_brain_cancel.reset();
			m_brain_future_v3 = std::future<FmMobBrainV3Result>{};
			m_brain_pending_goal.clear();
			m_brain_v3_pending_hunt_id = 0;
			m_brain_v3_pending_hunt_guid.clear();
			m_brain_v3_pending_follow_id = 0;
			m_brain_v3_pending_follow_guid.clear();
			++m_brain_next_id;
			return false;
		}
		if (m_brain_future_v3.wait_for(std::chrono::seconds(0)) !=
				std::future_status::ready)
			return m_definition->brain_mode == "active";
		FmMobBrainV3Result result;
		try {
			result = m_brain_future_v3.get();
		} catch (const std::exception &error) {
			if (m_brain_pending_trace && tracestream)
				tracestream << "[fm_mob] event=brain_fallback species=" << m_init_name
							<< " guid=" << getGUID() << " job=" << m_brain_pending_id
							<< " schema=fmb3 reason=" << error.what() << std::endl;
			m_brain_cancel.reset();
			m_brain_pending_goal.clear();
			m_brain_pending_trace = false;
			return false;
		}
		const auto submitted_tree = m_brain_pending_tree;
		const auto submitted_eligible = m_brain_pending_eligible;
		const auto submitted_goal = m_brain_pending_goal;
		const auto submitted_id = m_brain_pending_id;
		const auto submitted_scores = m_brain_v3_pending_base_scores;
		const auto submitted_margin = m_brain_v3_pending_switch_margin;
		const bool submitted_trace = m_brain_pending_trace;
		const auto submitted_model_id = m_brain_model_v3->id;
		const auto submitted_follow_id = m_brain_v3_pending_follow_id;
		const auto submitted_follow_guid = m_brain_v3_pending_follow_guid;
		m_brain_cancel.reset();
		m_brain_pending_goal.clear();
		const bool selected_hunt =
				result.selected == static_cast<int>(fm_mob_brain::GoalV3::Hunt);
		m_brain_v3_pending_hunt_id = 0;
		m_brain_v3_pending_hunt_guid.clear();
		m_brain_v3_pending_follow_id = 0;
		m_brain_v3_pending_follow_guid.clear();
		if (!result.valid || submitted_id != m_brain_next_id ||
				submitted_tree != tree.kind || submitted_goal != m_current_goal ||
				submitted_eligible != current_eligible || !same_follow_target || !m_env ||
				isGone() || m_env->getActiveObject(m_id) != this || result.selected < 0 ||
				result.selected >= static_cast<int>(fm_mob_brain::FMB3_OUTPUTS) ||
				(selected_hunt && !validated_hunt_target)) {
			if (submitted_trace && tracestream)
				tracestream << "[fm_mob] event=brain_stale_result species=" << m_init_name
							<< " guid=" << getGUID() << " job=" << submitted_id
							<< " schema=fmb3" << std::endl;
			return false;
		}
		static constexpr const char *goal_names[] = {"idle", "wander", "forage",
				"return_home", "seek_shelter", "regroup", "hunt", "follow"};
		if (submitted_trace && tracestream) {
			tracestream << "[fm_mob] event=brain_result species=" << m_init_name
						<< " tree="
						<< fm_mob_behavior_tree::wildlife_profile_name(tree.kind)
						<< " guid=" << getGUID()
						<< " session=" << fm_mob_trace_session_id()
						<< " mode=" << m_definition->brain_mode
						<< " schema=fmb3 job=" << submitted_id
						<< " model_id=" << submitted_model_id
						<< " submitted_goal=" << submitted_goal
						<< " current_goal=" << m_current_goal
						<< " proposed=" << goal_names[result.selected]
						<< " switch_margin=" << submitted_margin
						<< " eligible=" << submitted_eligible << " scores=";
			for (const auto score : submitted_scores)
				tracestream << score << ',';
			tracestream << " residuals=";
			for (const auto residual : result.residuals)
				tracestream << residual << ',';
			if (selected_hunt && validated_hunt_target)
				tracestream << " target_id=" << validated_hunt_target->getId()
							<< " target_guid=" << validated_hunt_target->getGUID();
			if (result.selected == static_cast<int>(fm_mob_brain::GoalV3::Follow))
				tracestream << " follow_id=" << submitted_follow_id
							<< " follow_guid=" << submitted_follow_guid;
			tracestream << std::endl;
		}
		m_brain_pending_trace = false;
		if (m_definition->brain_mode != "active")
			return false;
		return fm_mob_behavior_tree::tick_neural_selector_v3(
				tree, result.selected, current_eligible, [&](fm_mob_brain::GoalV3 goal) {
					if (goal == fm_mob_brain::GoalV3::Hunt) {
						// Hand the selected, revalidated target to the surrounding
						// selected-target tree leaf, which owns the full hunt lifecycle.
						if (!hunt_intent_selected)
							return false;
						*hunt_intent_selected = true;
						return true;
					}
					if (goal == fm_mob_brain::GoalV3::Follow)
						return tickSelectedFollowTreeLeaf(getBasePosition(),
								m_env ? m_env->getActiveObject(submitted_follow_id)
									  : nullptr,
								submitted_follow_guid);
					return tickWildlifeActionTreeLeaf(
							static_cast<fm_mob_brain::Goal>(goal), false, food_candidate,
							has_node_food, node_food_position);
				});
	}

	FmMobBrainV3Job job;
	job.model = m_brain_model_v3;
	job.snapshot.eligible = eligible();
	m_brain_v3_pending_follow_id = m_follow_target_id;
	m_brain_v3_pending_follow_guid = m_follow_target_guid;
	m_brain_v3_pending_hunt_id =
			validated_hunt_target ? validated_hunt_target->getId() : 0;
	m_brain_v3_pending_hunt_guid =
			validated_hunt_target ? validated_hunt_target->getGUID() : std::string{};
	const float scale = static_cast<float>(fm_mob_brain::SCALE);
	job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV3::Idle)] =
			static_cast<std::int16_t>(std::lround(scale * 0.2f));
	job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV3::Wander)] =
			static_cast<std::int16_t>(std::lround(scale * 0.6f));
	if (food_available)
		job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV3::Forage)] =
				static_cast<std::int16_t>(std::lround(scale * 0.8f));
	if (m_has_home && m_definition->home_radius > 0.0f &&
			getBasePosition().getDistanceFrom(intToFloat(m_home_position, BS)) >
					m_definition->home_radius * BS)
		job.snapshot
				.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV3::ReturnHome)] =
				static_cast<std::int16_t>(std::lround(scale * 0.75f));
	if (job.snapshot.eligible &
			(1u << static_cast<unsigned int>(fm_mob_brain::GoalV3::SeekShelter)))
		job.snapshot.base_scores[static_cast<std::size_t>(
				fm_mob_brain::GoalV3::SeekShelter)] =
				static_cast<std::int16_t>(std::lround(scale * (hazard ? 0.75f : 0.0f)));
	if (has_regroup_target)
		job.snapshot
				.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV3::Regroup)] =
				static_cast<std::int16_t>(std::lround(scale * 0.65f));
	if (job.snapshot.eligible &
			(1u << static_cast<unsigned int>(fm_mob_brain::GoalV3::Follow))) {
		const float follow_radius = m_definition->follow_radius * BS;
		const float follow_stop = m_definition->follow_distance * BS;
		const float follow_range = std::max(0.001f, follow_radius - follow_stop);
		const float follow_proximity = std::clamp(
				(follow_radius - m_follow_target_distance) / follow_range, 0.0f, 1.0f);
		job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV3::Follow)] =
				static_cast<std::int16_t>(
						std::lround(scale * (0.55f + 0.25f * follow_proximity)));
	}
	if (validated_hunt_target) {
		const float hunt_radius =
				std::max({m_definition->hunt_radius,
						m_definition->defend_allies ? m_definition->defend_radius : 0.0f,
						m_definition->assist_allies ? m_definition->assist_radius
													: 0.0f}) *
				BS;
		const float hunt_distance = static_cast<float>(
				validated_hunt_target->getBasePosition().getDistanceFrom(
						getBasePosition()));
		const float proximity =
				hunt_radius > 0.0f
						? std::clamp(1.0f - hunt_distance / hunt_radius, 0.0f, 1.0f)
						: 0.0f;
		const float profile_bias = fm_mob_behavior_tree::hunt_priority_bias(tree.kind);
		job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::GoalV3::Hunt)] =
				static_cast<std::int16_t>(
						std::lround(scale * (0.50f + 0.25f * proximity + profile_bias)));
	}
	for (std::size_t i = 0; i < fm_mob_brain::OUTPUTS; ++i)
		job.snapshot.base_scores[i] += fm_mob_behavior_tree::neural_priority_bias(
				tree, static_cast<fm_mob_brain::Goal>(i));
	job.current_goal = -1;
	if (m_current_goal == "idle")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV3::Idle);
	else if (m_current_goal == "wander")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV3::Wander);
	else if (m_current_goal == "food")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV3::Forage);
	else if (m_current_goal == "return_home")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV3::ReturnHome);
	else if (m_current_goal == "seek_shelter")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV3::SeekShelter);
	else if (m_current_goal == "regroup")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV3::Regroup);
	else if (m_current_goal == "follow")
		job.current_goal = static_cast<int>(fm_mob_brain::GoalV3::Follow);
	job.switch_margin = static_cast<std::int16_t>(std::lround(scale * 0.05f));
	m_brain_v3_pending_base_scores = job.snapshot.base_scores;
	m_brain_v3_pending_switch_margin = job.switch_margin;
	std::array<float, fm_mob_brain::INPUTS> features{};
	features[static_cast<std::size_t>(fm_mob_brain::Feature::Health)] =
			m_prop.hp_max ? float(getHP()) / m_prop.hp_max : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::Satiety)] =
			m_definition->hunger_max > 0.0f ? m_hunger / m_definition->hunger_max : 0.0f;
	float thermal_stress = 0.0f;
	if (m_has_heat_sample && m_definition->cold_damage_rate > 0.0f)
		thermal_stress -= std::max(0.0f, m_definition->cold_below - m_last_heat) / 100.0f;
	if (m_has_heat_sample && m_definition->hot_damage_rate > 0.0f)
		thermal_stress += std::max(0.0f, m_last_heat - m_definition->hot_above) / 100.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::ThermalStress)] =
			thermal_stress;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::Hazard)] =
			hazard ? 1.0f : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::ThreatPresent)] =
			threat_present ? 1.0f : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::ThreatProximity)] =
			static_cast<float>(threat_proximity) / fm_mob_brain::SCALE;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::FoodPresent)] =
			food_available ? 1.0f : 0.0f;
	if (food_available && m_definition->food_radius > 0.0f)
		features[static_cast<std::size_t>(fm_mob_brain::Feature::FoodProximity)] =
				1.0f - food_distance / (m_definition->food_radius * BS);
	if (m_has_home && m_definition->sensing_radius > 0.0f)
		features[static_cast<std::size_t>(fm_mob_brain::Feature::HomeDistance)] =
				getBasePosition().getDistanceFrom(intToFloat(m_home_position, BS)) /
				(m_definition->sensing_radius * BS);
	features[static_cast<std::size_t>(fm_mob_brain::Feature::PathFailure)] =
			m_path_failed ? 1.0f : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::GoalElapsed)] =
			std::min(m_goal_elapsed, 30.0f) / 30.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::GoalEligible)] =
			job.current_goal >= 0 && (job.snapshot.eligible & (1u << job.current_goal))
					? 1.0f
					: 0.0f;
	if (!fm_mob_brain::quantize(features, job.snapshot.inputs))
		return false;
	m_brain_pending_id = ++m_brain_next_id;
	m_brain_pending_goal = m_current_goal;
	m_brain_pending_tree = tree.kind;
	m_brain_pending_eligible = job.snapshot.eligible;
	m_brain_v3_pending_threat_present = job.snapshot.inputs[static_cast<std::size_t>(
			fm_mob_brain::Feature::ThreatPresent)];
	m_brain_v3_pending_threat_proximity = job.snapshot.inputs[static_cast<std::size_t>(
			fm_mob_brain::Feature::ThreatProximity)];
	m_brain_pending_remaining = std::max(1.0f, m_decision_interval * 2.0f);
	m_brain_pending_trace = isLogSelected(FmMobTraceFamily::Brain) && tracestream &&
							m_brain_trace_elapsed >= 4.0f &&
							fm_mob_trace_reserve_brain_capture();
	job.cancel = std::make_shared<std::atomic_bool>(false);
	m_brain_cancel = job.cancel;
	m_brain_future_v3 = m_env->getMobEnvironment().getMobWorkerPool().evaluateV3(
			job, getWorkerOwner());
	if (m_brain_pending_trace) {
		m_brain_trace_elapsed = 0.0f;
		static constexpr const char *goal_names[] = {"idle", "wander", "forage",
				"return_home", "seek_shelter", "regroup", "hunt", "follow"};
		tracestream << "[fm_mob] event=brain_submitted species=" << m_init_name
					<< " tree=" << fm_mob_behavior_tree::wildlife_profile_name(tree.kind)
					<< " guid=" << getGUID() << " session=" << fm_mob_trace_session_id()
					<< " schema=fmb3 job=" << m_brain_pending_id
					<< " current=" << m_current_goal << " current_id=" << job.current_goal
					<< " margin=" << job.switch_margin
					<< " mask=" << job.snapshot.eligible << " inputs=";
		for (const auto value : job.snapshot.inputs)
			tracestream << value << ',';
		tracestream << " scores=";
		for (const auto value : job.snapshot.base_scores)
			tracestream << value << ',';
		if (validated_hunt_target)
			tracestream << " target_id=" << validated_hunt_target->getId()
						<< " target_guid=" << validated_hunt_target->getGUID();
		if (job.snapshot.eligible &
				(1u << static_cast<unsigned int>(fm_mob_brain::GoalV3::Follow)))
			tracestream << " follow_id=" << m_brain_v3_pending_follow_id
						<< " follow_guid=" << m_brain_v3_pending_follow_guid;
		tracestream << " goal_names=";
		for (const auto *goal_name : goal_names)
			tracestream << goal_name << ',';
		tracestream << std::endl;
	}
	if (m_brain_future_v3.valid() && m_brain_future_v3.wait_for(std::chrono::seconds(
											 0)) == std::future_status::ready)
		return updateBrainDecisionV3(food_available, food_distance, food_candidate,
				has_node_food, node_food_position, validated_hunt_target);
	return m_definition->brain_mode == "active";
}

bool FmMobSAO::updateBrainDecision(bool food_available, float food_distance,
		ServerActiveObject *food_candidate, bool has_node_food,
		v3pos_t node_food_position)
{
	if (m_definition->brain_schema == "fmb3")
		return updateBrainDecisionV3(food_available, food_distance, food_candidate,
				has_node_food, node_food_position);
	if (m_definition->brain_schema == "fmb2")
		return updateBrainDecisionV2(food_available, food_distance, food_candidate,
				has_node_food, node_food_position);
	const bool neural_enabled =
			m_definition->brain_mode != "rules" && static_cast<bool>(m_brain_model);
	const auto &tree = m_behavior_tree;
	const auto neural_tree_profile = tree.kind;
	const auto eligible_actions = [&](bool hazard, bool regroup) {
		return wildlifeTreeEligibleActions(food_available, hazard, regroup, tree.allowed);
	};
	const bool current_hazard =
			neural_enabled && (m_path_failed || isAvoidedAt(getBasePosition()));
	const bool neural_threat_present = m_neural_threat_present != 0;
	const auto neural_threat_proximity = m_neural_threat_proximity;
	const bool has_follow_selectors =
			neural_enabled && m_definition->follow_radius > 0.0f &&
			(!m_definition->follow_species.empty() ||
					!m_definition->follow_factions.empty() ||
					!m_definition->follow_groups.empty() ||
					!m_definition->follow_lua_entities.empty() ||
					!m_definition->follow_lua_groups.empty() ||
					m_definition->follow_players);
	v3opos_t herd_target;
	const bool has_herd_target = neural_enabled && findCurrentHerdTarget(&herd_target);
	const bool has_regroup_target = has_follow_selectors || has_herd_target;
	const auto discard_job = [this] {
		if (m_brain_cancel)
			m_brain_cancel->store(true, std::memory_order_relaxed);
		m_brain_cancel.reset();
		m_brain_future = std::future<FmMobBrainResult>{};
		m_brain_pending_goal.clear();
		m_brain_pending_tree = fm_mob_behavior_tree::WildlifeTree::Generic;
		m_brain_pending_eligible = 0;
		m_brain_pending_threat_present = 0;
		m_brain_pending_threat_proximity = 0;
		m_brain_pending_base_scores.fill(0);
		m_brain_pending_switch_margin = 0;
		++m_brain_next_id;
	};
	if (m_brain_future.valid()) {
		if (m_brain_pending_remaining <= 0.0f ||
				(m_definition->brain_mode == "active" &&
						(m_brain_pending_eligible != eligible_actions(current_hazard,
															 has_regroup_target) ||
								m_brain_pending_threat_present !=
										(neural_threat_present ? fm_mob_brain::SCALE
															   : 0) ||
								m_brain_pending_threat_proximity !=
										neural_threat_proximity ||
								m_brain_pending_tree != neural_tree_profile ||
								m_brain_pending_goal != m_current_goal))) {
			if (m_brain_pending_trace && tracestream)
				tracestream << "[fm_mob] event=brain_discarded guid=" << getGUID()
							<< " job=" << m_brain_pending_id << " reason="
							<< (m_brain_pending_remaining <= 0.0f ? "timeout"
																  : "state_changed")
							<< std::endl;
			discard_job();
			return false;
		}
		if (m_brain_future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			return m_definition->brain_mode == "active";

		FmMobBrainResult result;
		try {
			result = m_brain_future.get();
		} catch (const std::exception &error) {
			if (m_brain_pending_trace && tracestream) {
				tracestream << "[fm_mob] event=brain_fallback species=" << m_init_name
							<< " guid=" << getGUID() << " job=" << m_brain_pending_id
							<< " reason=" << error.what() << std::endl;
			}
			discard_job();
			return false;
		}
		const std::string submission_goal = m_brain_pending_goal;
		const auto submission_tree = m_brain_pending_tree;
		const u32 submission_eligible = m_brain_pending_eligible;
		const auto submission_base_scores = m_brain_pending_base_scores;
		const auto submission_switch_margin = m_brain_pending_switch_margin;
		const auto submission_threat_present = m_brain_pending_threat_present;
		const auto submission_threat_proximity = m_brain_pending_threat_proximity;
		const u32 submission_id = m_brain_pending_id;
		const auto resolved_goal = fm_mob_behavior_tree::resolve_neural_leaf(
				tree, result.selected, submission_eligible);
		m_brain_future = std::future<FmMobBrainResult>{};
		m_brain_cancel.reset();
		m_brain_pending_goal.clear();
		m_brain_pending_tree = fm_mob_behavior_tree::WildlifeTree::Generic;
		m_brain_pending_eligible = 0;
		m_brain_pending_threat_present = 0;
		m_brain_pending_threat_proximity = 0;
		m_brain_pending_base_scores.fill(0);
		m_brain_pending_switch_margin = 0;
		if (!result.valid || !resolved_goal || submission_id != m_brain_next_id ||
				!m_env || isGone() || m_env->getActiveObject(m_id) != this ||
				(m_definition->brain_mode == "active" &&
						(submission_goal != m_current_goal ||
								submission_eligible != eligible_actions(current_hazard,
															   has_regroup_target) ||
								submission_threat_present !=
										(neural_threat_present ? fm_mob_brain::SCALE
															   : 0) ||
								submission_threat_proximity != neural_threat_proximity ||
								submission_tree != neural_tree_profile))) {
			if (m_brain_pending_trace && tracestream) {
				tracestream << "[fm_mob] event=brain_stale_result species=" << m_init_name
							<< " guid=" << getGUID() << " job=" << m_brain_pending_id
							<< std::endl;
			}
			return false;
		}
		static const char *goal_names[] = {
				"idle", "wander", "forage", "return_home", "seek_shelter", "regroup"};
		if (m_brain_pending_trace && tracestream) {
			tracestream << "[fm_mob] event=brain_result species=" << m_init_name
						<< " tree="
						<< fm_mob_behavior_tree::wildlife_profile_name(
								   neural_tree_profile)
						<< " guid=" << getGUID()
						<< " session=" << fm_mob_trace_session_id()
						<< " mode=" << m_definition->brain_mode
						<< " job=" << m_brain_pending_id
						<< " model_id=" << (m_brain_model ? m_brain_model->id : 0)
						<< " submitted_goal=" << submission_goal
						<< " current_goal=" << m_current_goal
						<< " proposed=" << goal_names[result.selected]
						<< " switch_margin=" << submission_switch_margin
						<< " eligible=" << submission_eligible << " candidate_scores=";
			for (std::size_t i = 0; i < fm_mob_brain::OUTPUTS; ++i) {
				if (!(submission_eligible & (1u << i)))
					continue;
				const auto adjusted =
						static_cast<std::int64_t>(submission_base_scores[i]) +
						fm_mob_brain::roundScaled(
								static_cast<std::int64_t>(result.residuals[i]) * 409);
				tracestream << goal_names[i] << ':' << adjusted << ',';
			}
			tracestream << " residuals=";
			for (const auto residual : result.residuals)
				tracestream << residual << ',';
			tracestream << std::endl;
		}
		if (m_definition->brain_mode != "active")
			return false;

		int current_goal = m_current_goal == "idle"		? 0
						   : m_current_goal == "wander" ? 1
						   : m_current_goal == "food"	? 2
														: -1;
		if (m_current_goal == "return_home")
			current_goal = static_cast<int>(fm_mob_brain::Goal::ReturnHome);
		if (m_current_goal == "seek_shelter")
			current_goal = static_cast<int>(fm_mob_brain::Goal::SeekShelter);
		if (m_current_goal == "regroup")
			current_goal = static_cast<int>(fm_mob_brain::Goal::Regroup);
		if (result.selected != current_goal && m_goal_elapsed < 2.0f) {
			if (m_current_goal == "food" && food_available)
				return false;
			if (m_current_goal == "idle" || m_current_goal == "wander" ||
					m_current_goal == "return_home" || m_current_goal == "seek_shelter" ||
					m_current_goal == "regroup")
				return true;
		}
		const std::uint32_t current_eligible =
				eligible_actions(current_hazard, has_regroup_target);
		return fm_mob_behavior_tree::tick_neural_selector(tree,
				static_cast<int>(*resolved_goal), current_eligible,
				[&](fm_mob_brain::Goal goal) {
					return tickWildlifeActionTreeLeaf(goal, false, food_candidate,
							has_node_food, node_food_position);
				});
	}

	// Mandatory actions and selected targets precede this optional pilot goal choice.
	if (m_definition->brain_mode == "rules" || !m_brain_model)
		return false;
	FmMobBrainJob job;
	job.model = m_brain_model;
	const float scale = static_cast<float>(fm_mob_brain::SCALE);
	job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::Goal::Idle)] =
			static_cast<std::int16_t>(std::lround(scale * 0.2f));
	job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::Goal::Wander)] =
			static_cast<std::int16_t>(std::lround(scale * 0.6f));
	if (m_definition->brain_mode == "active" && m_prop.physical && !m_definition->swims &&
			!m_is_flying) {
		if (!m_has_brain_shelter_position && current_hazard &&
				m_brain_shelter_retry_remaining <= 0.0f) {
			m_has_hunt_recovery_position = false;
			if (findHuntRecoveryCover(getBasePosition())) {
				m_brain_shelter_position = m_hunt_recovery_position;
				m_has_brain_shelter_position = true;
			}
			m_has_hunt_recovery_position = false;
		}
	}
	job.snapshot.eligible = eligible_actions(current_hazard, has_regroup_target);
	const bool return_home_available =
			m_has_home && m_definition->home_radius > 0.0f &&
			getBasePosition().getDistanceFrom(intToFloat(m_home_position, BS)) >
					m_definition->home_radius * BS;
	if (return_home_available) {
		job.snapshot
				.base_scores[static_cast<std::size_t>(fm_mob_brain::Goal::ReturnHome)] =
				static_cast<std::int16_t>(std::lround(scale * 0.75f));
	}
	if (job.snapshot.eligible &
			(1u << static_cast<unsigned int>(fm_mob_brain::Goal::SeekShelter))) {
		const float shelter_need = current_hazard ? 0.75f : 0.0f;
		job.snapshot
				.base_scores[static_cast<std::size_t>(fm_mob_brain::Goal::SeekShelter)] =
				static_cast<std::int16_t>(std::lround(scale * shelter_need));
	}
	if (has_herd_target) {
		job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::Goal::Regroup)] =
				static_cast<std::int16_t>(std::lround(scale * 0.7f));
	} else if (has_regroup_target) {
		job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::Goal::Regroup)] =
				static_cast<std::int16_t>(std::lround(scale * 0.65f));
	}
	if (m_current_goal == "idle")
		job.current_goal = static_cast<int>(fm_mob_brain::Goal::Idle);
	else if (m_current_goal == "food")
		job.current_goal = static_cast<int>(fm_mob_brain::Goal::Forage);
	else if (m_current_goal == "wander")
		job.current_goal = static_cast<int>(fm_mob_brain::Goal::Wander);
	else if (m_current_goal == "return_home")
		job.current_goal = static_cast<int>(fm_mob_brain::Goal::ReturnHome);
	else if (m_current_goal == "seek_shelter")
		job.current_goal = static_cast<int>(fm_mob_brain::Goal::SeekShelter);
	else if (m_current_goal == "regroup")
		job.current_goal = static_cast<int>(fm_mob_brain::Goal::Regroup);
	if (food_available) {
		job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::Goal::Forage)] =
				static_cast<std::int16_t>(std::lround(scale * 0.8f));
	}
	for (std::size_t i = 0; i < fm_mob_brain::OUTPUTS; ++i) {
		const auto goal = static_cast<fm_mob_brain::Goal>(i);
		job.snapshot.base_scores[i] +=
				fm_mob_behavior_tree::neural_priority_bias(tree, goal);
	}
	job.switch_margin = static_cast<std::int16_t>(std::lround(scale * 0.05f));

	std::array<float, fm_mob_brain::INPUTS> features{};
	features[static_cast<std::size_t>(fm_mob_brain::Feature::Health)] =
			m_prop.hp_max ? float(getHP()) / m_prop.hp_max : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::Satiety)] =
			m_definition->hunger_max > 0.0f ? m_hunger / m_definition->hunger_max : 0.0f;
	float thermal_stress = 0.0f;
	if (m_has_heat_sample && m_definition->cold_damage_rate > 0.0f)
		thermal_stress -= std::max(0.0f, m_definition->cold_below - m_last_heat) / 100.0f;
	if (m_has_heat_sample && m_definition->hot_damage_rate > 0.0f)
		thermal_stress += std::max(0.0f, m_last_heat - m_definition->hot_above) / 100.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::ThermalStress)] =
			thermal_stress;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::Hazard)] =
			current_hazard ? 1.0f : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::ThreatPresent)] =
			neural_threat_present ? 1.0f : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::ThreatProximity)] =
			static_cast<float>(neural_threat_proximity) / fm_mob_brain::SCALE;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::FoodPresent)] =
			food_available;
	if (food_available && m_definition->food_radius > 0.0f)
		features[static_cast<std::size_t>(fm_mob_brain::Feature::FoodProximity)] =
				1.0f - food_distance / (m_definition->food_radius * BS);
	if (m_has_home && m_definition->sensing_radius > 0.0f)
		features[static_cast<std::size_t>(fm_mob_brain::Feature::HomeDistance)] =
				getBasePosition().getDistanceFrom(intToFloat(m_home_position, BS)) /
				(m_definition->sensing_radius * BS);
	features[static_cast<std::size_t>(fm_mob_brain::Feature::PathFailure)] =
			m_path_failed ? 1.0f : 0.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::GoalElapsed)] =
			std::min(m_goal_elapsed, 30.0f) / 30.0f;
	features[static_cast<std::size_t>(fm_mob_brain::Feature::GoalEligible)] =
			job.current_goal >= 0 && (job.snapshot.eligible & (1u << job.current_goal))
					? 1.0f
					: 0.0f;
	if (!fm_mob_brain::quantize(features, job.snapshot.inputs))
		return false;

	m_brain_pending_id = ++m_brain_next_id;
	m_brain_pending_goal = m_current_goal;
	m_brain_pending_tree = neural_tree_profile;
	m_brain_pending_eligible = job.snapshot.eligible;
	m_brain_pending_threat_present = job.snapshot.inputs[static_cast<std::size_t>(
			fm_mob_brain::Feature::ThreatPresent)];
	m_brain_pending_threat_proximity = job.snapshot.inputs[static_cast<std::size_t>(
			fm_mob_brain::Feature::ThreatProximity)];
	m_brain_pending_base_scores = job.snapshot.base_scores;
	m_brain_pending_switch_margin = job.switch_margin;
	m_brain_pending_trace = isLogSelected(FmMobTraceFamily::Brain) && tracestream &&
							m_brain_trace_elapsed >= 4.0f &&
							fm_mob_trace_reserve_brain_capture();
	m_brain_pending_remaining = std::max(1.0f, m_decision_interval * 2.0f);
	job.cancel = std::make_shared<std::atomic_bool>(false);
	m_brain_cancel = job.cancel;
	m_brain_future =
			m_env->getMobEnvironment().getMobWorkerPool().evaluate(job, getWorkerOwner());
	if (m_brain_pending_trace) {
		m_brain_trace_elapsed = 0.0f;
		tracestream << "[fm_mob] event=brain_submitted species=" << m_init_name
					<< " tree="
					<< fm_mob_behavior_tree::wildlife_profile_name(neural_tree_profile)
					<< " guid=" << getGUID() << " session=" << fm_mob_trace_session_id()
					<< " job=" << m_brain_pending_id
					<< " current=" << m_brain_pending_goal
					<< " current_id=" << job.current_goal
					<< " margin=" << job.switch_margin
					<< " mask=" << static_cast<unsigned int>(job.snapshot.eligible)
					<< " inputs=";
		for (const auto value : job.snapshot.inputs)
			tracestream << value << ',';
		tracestream << " scores=";
		for (const auto value : job.snapshot.base_scores)
			tracestream << value << ',';
		tracestream << std::endl;
	}
	if (m_brain_future.valid() &&
			m_brain_future.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
		return updateBrainDecision(food_available, food_distance);
	return m_definition->brain_mode == "active";
}
