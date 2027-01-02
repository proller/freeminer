// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "settings.h"

void fm_set_mob_defaults(Settings *settings)
{
	settings->setDefault("fm_mob_max_active", "400");
	settings->setDefault("fm_mob_spawn_attempts_per_cycle", "3");
	settings->setDefault("fm_mob_spawn_probes_per_cycle", "64");
	settings->setDefault("fm_mob_natural_spawning", "true");
	settings->setDefault("fm_mob_decisions_per_step", "128");
	settings->setDefault("fm_mob_decision_queue_age_seconds", "30");
	settings->setDefault("fm_mob_near_distance", "32");
	settings->setDefault("fm_mob_mid_distance", "64");
	settings->setDefault("fm_mob_tier_hysteresis", "2");
	settings->setDefault("fm_mob_tier_update_interval", "1.0");
	settings->setDefault("fm_mob_near_decision_interval", "0.25");
	settings->setDefault("fm_mob_mid_decision_interval", "1.0");
	settings->setDefault("fm_mob_far_decision_interval", "4.0");
	settings->setDefault("fm_mob_near_perception_interval", "0.5");
	settings->setDefault("fm_mob_mid_perception_interval", "2.0");
	settings->setDefault("fm_mob_far_perception_interval", "8.0");
	settings->setDefault("fm_mob_near_stats_interval", "1.0");
	settings->setDefault("fm_mob_mid_stats_interval", "2.0");
	settings->setDefault("fm_mob_far_stats_interval", "4.0");
	settings->setDefault("fm_mob_near_weather_interval", "1.0");
	settings->setDefault("fm_mob_mid_weather_interval", "2.0");
	settings->setDefault("fm_mob_far_weather_interval", "4.0");
	settings->setDefault("fm_mob_workers", "2");
	settings->setDefault("fm_mob_brain_enabled", "true");
	settings->setDefault("fm_mob_log_region", "");
	settings->setDefault("fm_mob_log_events", "all");
	settings->setDefault("fm_mob_brain_trace_limit", "1000");
}
