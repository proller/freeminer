#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

void FmMobSAO::refreshDistanceTier()
{
	const FmMobTierSettings &settings = m_env->getMobEnvironment().getMobTierSettings();
	const float nearest =
			m_env->getMobEnvironment().getNearestMobPlayerDistance(getBasePosition());
	m_nearest_player_distance = nearest;
	const float near_distance = settings.nearDistance();
	const float mid_distance = settings.midDistance();
	const float hysteresis = settings.hysteresis();
	u8 distance_tier = 2;
	if (m_distance_tier == 0) {
		distance_tier = nearest <= (near_distance + hysteresis) * BS  ? 0
						: nearest <= (mid_distance + hysteresis) * BS ? 1
																	  : 2;
	} else if (m_distance_tier == 1) {
		distance_tier = nearest <= near_distance * BS				  ? 0
						: nearest <= (mid_distance + hysteresis) * BS ? 1
																	  : 2;
	} else {
		distance_tier = nearest <= near_distance * BS  ? 0
						: nearest <= mid_distance * BS ? 1
													   : 2;
	}
	const u8 tier = m_engagement_timer > 0.0f ? 0 : distance_tier;
	const float tier_interval = settings.decisionInterval(tier);
	const float new_decision_interval =
			std::max(m_definition->decision_interval, tier_interval);
	const float new_stats_interval = settings.statsInterval(tier);
	m_perception_interval = settings.perceptionInterval(tier);
	m_weather_interval = settings.weatherInterval(tier);
	if (tier == m_distance_tier) {
		m_decision_interval = new_decision_interval;
		m_stats_interval = new_stats_interval;
		return;
	}
	const u8 old_tier = m_distance_tier;
	m_distance_tier = tier;
	m_env->getMobEnvironment().getMobPopulationIndex().updateActiveDistanceTier(
			m_id, tier);
	m_decision_interval = new_decision_interval;
	m_stats_interval = new_stats_interval;
	if (tier < old_tier)
		m_decision_timer = m_decision_interval;
	if (tier < old_tier) {
		m_perception_timer = m_perception_interval;
	}
}

void FmMobSAO::promoteToNearTier()
{
	m_engagement_timer = std::max(m_engagement_timer, 5.0f);
	if (m_is_wild) {
		// A hit, interaction, or direct food action is recent nearby activity.
		// Do not let a stale far-distance sample finish despawn grace first.
		m_wild_despawn_ms = 0;
		m_nearest_player_distance =
				m_env->getMobEnvironment().getNearestMobPlayerDistance(getBasePosition());
	}
	m_distance_tier = 0;
	m_env->getMobEnvironment().getMobPopulationIndex().updateActiveDistanceTier(
			m_id, m_distance_tier);
	const FmMobTierSettings &settings = m_env->getMobEnvironment().getMobTierSettings();
	m_decision_interval =
			std::max(m_definition->decision_interval, settings.decisionInterval(0));
	m_stats_interval = settings.statsInterval(0);
	m_perception_interval = settings.perceptionInterval(0);
	m_weather_interval = settings.weatherInterval(0);
	m_decision_timer = std::max(m_decision_timer, m_decision_interval);
	m_perception_timer = m_perception_interval;
	if (m_decision_queued)
		m_env->getMobEnvironment().promoteMobDecision(m_id, getGUID());
}
