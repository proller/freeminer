// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fm_village_needs
{

// No active damage process is extrapolated beyond this finite planning horizon.
inline constexpr double SAFE_TIME_HORIZON_SECONDS = 365.0 * 86400.0;

struct SurvivalSnapshot
{
	double hp = 20.0;
	double hp_max = 20.0;
	double hunger = 100.0;
	double hunger_max = 100.0;
	double hunger_drain = 1.0;
	double food_seek_fraction = 0.85;
	bool native_forage = false;
	double last_heat = 20.0;
	double cold_below = 0.0;
	double hot_above = 40.0;
	double cold_damage_rate = 0.0;
	double hot_damage_rate = 0.0;
	// Current contact damage rate, not a fractional accumulated damage value.
	double contact_rate = 0.0;
	bool seeking_air = false;
};

struct SurvivalFacts
{
	bool threat = false;
	bool transfer_pending = false;
	bool can_interrupt = true;
	bool carried_meal = false;
	bool stock_meal = false;
	bool forage_available = false;
	bool shelter_available = false;
	std::string previous_action;
	double thermal_margin = 2.0;
};

struct SurvivalDecision
{
	std::string action;
	std::string reason;
	double hunger_seconds = SAFE_TIME_HORIZON_SECONDS;
	double environment_seconds = SAFE_TIME_HORIZON_SECONDS;
};

// Value-only policy: no map, object, inventory, or journal access. Invalid or
// non-finite snapshots fail closed instead of producing a plausible action.
std::optional<SurvivalDecision> decide_survival(
		const SurvivalSnapshot &snapshot, const SurvivalFacts &facts);

struct RoleNeed
{
	std::string role;
	std::uint32_t current = 0;
	std::uint32_t target = 0;
	double demand = 0.0;
	// Number of queued jobs for this role; used to spread new residents toward
	// equally urgent but less loaded work.
	std::uint32_t jobs = 0;
};

struct RoleSnapshot
{
	std::uint32_t population = 1;
	bool threat = false;
	std::string fallback = "gatherer";
	std::vector<RoleNeed> roles;
};

struct RoleDecision
{
	std::string role;
	std::string reason;
};

// Input order is part of the tie-break contract and is never sorted in place.
std::optional<RoleDecision> select_role(const RoleSnapshot &snapshot);

} // namespace fm_village_needs
