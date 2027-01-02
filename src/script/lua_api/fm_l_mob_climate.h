// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <array>
#include <map>
#include <optional>
#include <tuple>

#include "irrlichttypes.h"
#include "lua.h"

class ServerEnvironment;

namespace fm_mob_climate
{
inline constexpr const char *CONTEXT_METATABLE = "FreeminerNativeMobSpawnClimateContext";

struct Sample
{
	std::optional<double> heat;
	std::optional<double> humidity;
	bool heat_sampled = false;
	bool humidity_sampled = false;
};

struct Context
{
	std::map<std::tuple<pos_t, pos_t, pos_t>, Sample> samples;
};

struct Limits
{
	bool has_climate_limits = false;
	bool temperature_limits_numeric = false;
	bool humidity_limits_numeric = false;
	double minimum_temperature = 0.0;
	double maximum_temperature = 0.0;
	double minimum_humidity = 0.0;
	double maximum_humidity = 0.0;
	double water_heat_offset = 0.0;
	double configured_water_heat_offset = 0.0;
};

struct Result
{
	std::optional<double> temperature;
	std::optional<double> humidity;
	std::optional<double> liquid_heat_adjustment;
	std::optional<bool> temperature_allowed;
	std::optional<bool> humidity_allowed;
};

Context *testContext(lua_State *L, int index);
Result sample(ServerEnvironment &env, const std::array<double, 3> &position,
		bool need_heat, bool need_humidity,
		const std::optional<std::array<double, 6>> &collision_box,
		bool swims_in_lava, const Limits &limits, Context *context);
} // namespace fm_mob_climate
