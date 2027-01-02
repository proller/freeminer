// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <algorithm>
#include <array>

#include "settings.h"

class FmMobTierSettings
{
public:
	FmMobTierSettings() : m_settings(g_settings)
	{
		if (!m_settings)
			return;
		reload();
		for (const char *name : settingNames())
			m_settings->registerChangedCallback(name, onSettingChanged, this);
	}

	~FmMobTierSettings()
	{
		if (m_settings)
			m_settings->deregisterAllChangedCallbacks(this);
	}

	float nearDistance() const { return m_near_distance; }
	float midDistance() const { return m_mid_distance; }
	float hysteresis() const { return m_hysteresis; }
	float updateInterval() const { return m_update_interval; }
	float decisionInterval(std::size_t tier) const { return m_decision_intervals[tier]; }
	float statsInterval(std::size_t tier) const { return m_stats_intervals[tier]; }
	float perceptionInterval(std::size_t tier) const
	{
		return m_perception_intervals[tier];
	}
	float weatherInterval(std::size_t tier) const { return m_weather_intervals[tier]; }

private:
	static const std::array<const char *, 16> &settingNames()
	{
		static const std::array<const char *, 16> names = {"fm_mob_tier_update_interval",
				"fm_mob_near_distance", "fm_mob_mid_distance", "fm_mob_tier_hysteresis",
				"fm_mob_near_decision_interval", "fm_mob_mid_decision_interval",
				"fm_mob_far_decision_interval", "fm_mob_near_stats_interval",
				"fm_mob_mid_stats_interval", "fm_mob_far_stats_interval",
				"fm_mob_near_perception_interval", "fm_mob_mid_perception_interval",
				"fm_mob_far_perception_interval", "fm_mob_near_weather_interval",
				"fm_mob_mid_weather_interval", "fm_mob_far_weather_interval"};
		return names;
	}

	static void onSettingChanged(const std::string &, void *userdata)
	{
		static_cast<FmMobTierSettings *>(userdata)->reload();
	}

	void reload()
	{
		m_near_distance = std::max(0.0f, m_settings->getFloat("fm_mob_near_distance"));
		m_mid_distance =
				std::max(m_near_distance, m_settings->getFloat("fm_mob_mid_distance"));
		m_hysteresis = std::max(0.0f, m_settings->getFloat("fm_mob_tier_hysteresis"));
		m_update_interval =
				std::max(0.05f, m_settings->getFloat("fm_mob_tier_update_interval"));
		static constexpr const char *decision_keys[] = {"fm_mob_near_decision_interval",
				"fm_mob_mid_decision_interval", "fm_mob_far_decision_interval"};
		static constexpr const char *stats_keys[] = {"fm_mob_near_stats_interval",
				"fm_mob_mid_stats_interval", "fm_mob_far_stats_interval"};
		static constexpr const char *perception_keys[] = {
				"fm_mob_near_perception_interval", "fm_mob_mid_perception_interval",
				"fm_mob_far_perception_interval"};
		static constexpr const char *weather_keys[] = {"fm_mob_near_weather_interval",
				"fm_mob_mid_weather_interval", "fm_mob_far_weather_interval"};
		for (std::size_t tier = 0; tier < 3; ++tier) {
			m_decision_intervals[tier] =
					std::max(0.05f, m_settings->getFloat(decision_keys[tier]));
			m_stats_intervals[tier] =
					std::max(0.05f, m_settings->getFloat(stats_keys[tier]));
			m_perception_intervals[tier] =
					std::max(0.05f, m_settings->getFloat(perception_keys[tier]));
			m_weather_intervals[tier] =
					std::max(0.05f, m_settings->getFloat(weather_keys[tier]));
		}
	}

	Settings *m_settings = nullptr;
	float m_near_distance = 0.0f;
	float m_mid_distance = 0.0f;
	float m_hysteresis = 0.0f;
	float m_update_interval = 1.0f;
	std::array<float, 3> m_decision_intervals{};
	std::array<float, 3> m_stats_intervals{};
	std::array<float, 3> m_perception_intervals{};
	std::array<float, 3> m_weather_intervals{};
};
