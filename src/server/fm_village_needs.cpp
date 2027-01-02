// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fm_village_needs.h"

#include "server/fm_behavior_tree.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <utility>

namespace fm_village_needs
{
namespace
{

bool finite_range(double value, double minimum, double maximum)
{
	return std::isfinite(value) && value >= minimum && value <= maximum;
}

bool valid_survival(const SurvivalSnapshot &snapshot, const SurvivalFacts &facts)
{
	return finite_range(snapshot.hp_max, 1.0, 65535.0) &&
		   std::floor(snapshot.hp_max) == snapshot.hp_max &&
		   finite_range(snapshot.hp, 0.0, snapshot.hp_max) &&
		   std::floor(snapshot.hp) == snapshot.hp &&
		   finite_range(snapshot.hunger_max, 0.0, 100.0) &&
		   finite_range(snapshot.hunger, 0.0, snapshot.hunger_max) &&
		   finite_range(snapshot.hunger_drain, 0.0, 100.0) &&
		   finite_range(snapshot.food_seek_fraction, 0.0, 1.0) &&
		   finite_range(snapshot.last_heat, -32768.0, 32767.0) &&
		   finite_range(snapshot.cold_below, -1000.0, 1000.0) &&
		   finite_range(snapshot.hot_above, -1000.0, 1000.0) &&
		   finite_range(snapshot.cold_damage_rate, 0.0, 100.0) &&
		   finite_range(snapshot.hot_damage_rate, 0.0, 100.0) &&
		   finite_range(snapshot.contact_rate, 0.0, 100000.0) &&
		   std::isfinite(facts.thermal_margin) && facts.thermal_margin >= 0.0 &&
		   facts.previous_action.size() <= 64 &&
		   (snapshot.hunger_max > 0.0 ||
				   (snapshot.hunger == 0.0 && snapshot.hunger_drain == 0.0));
}

double estimated_seconds(double amount, double rate)
{
	if (amount <= 0.0)
		return 0.0;
	if (rate <= 0.0)
		return SAFE_TIME_HORIZON_SECONDS;
	const double estimate = amount / rate;
	return std::isfinite(estimate) ? std::clamp(estimate, 0.0, SAFE_TIME_HORIZON_SECONDS)
								   : SAFE_TIME_HORIZON_SECONDS;
}

SurvivalDecision environment_action(
		const SurvivalFacts &facts, SurvivalDecision decision, const std::string &reason)
{
	decision.action = facts.shelter_available ? "seek_shelter" : "flee";
	decision.reason = reason;
	return decision;
}

bool meal_action(const std::string &action)
{
	return action == "eat_carried" || action == "seek_meal" || action == "forage";
}

bool meal_available(const std::string &action, const SurvivalSnapshot &snapshot,
		const SurvivalFacts &facts)
{
	if (action == "eat_carried")
		return facts.carried_meal;
	if (action == "seek_meal")
		return facts.stock_meal;
	return action == "forage" && snapshot.native_forage && facts.forage_available;
}

std::optional<SurvivalDecision> continue_meal(const SurvivalSnapshot &snapshot,
		const SurvivalFacts &facts, const SurvivalDecision &base)
{
	if (!meal_action(facts.previous_action) || snapshot.hunger_max <= 0.0 ||
			snapshot.hunger >= snapshot.hunger_max * 0.8 ||
			(facts.previous_action == "forage" &&
					(facts.carried_meal || facts.stock_meal)) ||
			!meal_available(facts.previous_action, snapshot, facts))
		return std::nullopt;
	SurvivalDecision result = base;
	result.action = facts.previous_action;
	result.reason = "hunger_hysteresis";
	return result;
}

SurvivalDecision hunger_action(const SurvivalSnapshot &snapshot,
		const SurvivalFacts &facts, const SurvivalDecision &base)
{
	if (auto continued = continue_meal(snapshot, facts, base))
		return std::move(*continued);
	SurvivalDecision result = base;
	result.reason = "hunger";
	if (facts.carried_meal)
		result.action = "eat_carried";
	else if (facts.stock_meal)
		result.action = "seek_meal";
	else if (snapshot.native_forage && facts.forage_available)
		result.action = "forage";
	else {
		result.action = "wait";
		result.reason = "no_reachable_meal";
	}
	return result;
}

bool environment_recovered(const SurvivalSnapshot &snapshot, const SurvivalFacts &facts)
{
	if (snapshot.seeking_air || snapshot.contact_rate > 0.0)
		return false;
	const bool cold_safe =
			snapshot.cold_damage_rate <= 0.0 ||
			snapshot.last_heat - snapshot.cold_below >= facts.thermal_margin;
	const bool hot_safe = snapshot.hot_damage_rate <= 0.0 ||
						  snapshot.hot_above - snapshot.last_heat >= facts.thermal_margin;
	return cold_safe && hot_safe;
}

enum class SurvivalLeaf : std::uint8_t
{
	TransferPending,
	InterruptionBlocked,
	Threat,
	ImmediateHazard,
	HungerDeadline,
	ThermalHazard,
	EnvironmentHysteresis,
	ContinueMeal,
	Hunger,
	Work
};

inline constexpr std::array<SurvivalLeaf, 10> survival_tree{{
		SurvivalLeaf::TransferPending,
		SurvivalLeaf::InterruptionBlocked,
		SurvivalLeaf::Threat,
		SurvivalLeaf::ImmediateHazard,
		SurvivalLeaf::HungerDeadline,
		SurvivalLeaf::ThermalHazard,
		SurvivalLeaf::EnvironmentHysteresis,
		SurvivalLeaf::ContinueMeal,
		SurvivalLeaf::Hunger,
		SurvivalLeaf::Work,
}};

std::optional<SurvivalDecision> tick_survival_tree(const SurvivalSnapshot &snapshot,
		const SurvivalFacts &facts, SurvivalDecision base, bool hunger_begging,
		bool thermal_risk)
{
	std::optional<SurvivalDecision> selected;
	fm_behavior_tree::tick_selector(
			survival_tree, [](SurvivalLeaf) { return true; },
			[&](SurvivalLeaf leaf) {
				const auto choose = [&](SurvivalDecision decision) {
					selected = std::move(decision);
					return true;
				};
				switch (leaf) {
				case SurvivalLeaf::TransferPending:
					if (facts.transfer_pending) {
						base.action = "work";
						base.reason = "transfer_pending";
						return choose(base);
					}
					return false;
				case SurvivalLeaf::InterruptionBlocked:
					if (!facts.can_interrupt) {
						base.action = "work";
						base.reason = "interruption_blocked";
						return choose(base);
					}
					return false;
				case SurvivalLeaf::Threat:
					if (facts.threat) {
						base.action = "flee";
						base.reason = "threat";
						return choose(base);
					}
					return false;
				case SurvivalLeaf::ImmediateHazard:
					if (snapshot.seeking_air || snapshot.contact_rate > 0.0) {
						return choose(environment_action(facts, base,
								snapshot.seeking_air ? "needs_air" : "contact_risk"));
					}
					return false;
				case SurvivalLeaf::HungerDeadline:
					if (hunger_begging && thermal_risk) {
						if (base.hunger_seconds < base.environment_seconds)
							return choose(hunger_action(snapshot, facts, base));
						return choose(environment_action(facts, base, "thermal_risk"));
					}
					return false;
				case SurvivalLeaf::ThermalHazard:
					if (thermal_risk)
						return choose(environment_action(facts, base, "thermal_risk"));
					return false;
				case SurvivalLeaf::EnvironmentHysteresis:
					if ((facts.previous_action == "seek_shelter" ||
								facts.previous_action == "flee") &&
							!environment_recovered(snapshot, facts)) {
						base.action = facts.previous_action;
						base.reason = "thermal_hysteresis";
						return choose(base);
					}
					return false;
				case SurvivalLeaf::ContinueMeal:
					if (auto continued = continue_meal(snapshot, facts, base))
						return choose(std::move(*continued));
					return false;
				case SurvivalLeaf::Hunger:
					if (hunger_begging)
						return choose(hunger_action(snapshot, facts, base));
					return false;
				case SurvivalLeaf::Work:
					base.action = "work";
					base.reason = "healthy";
					return choose(base);
				}
				return false;
			});
	return selected;
}

bool valid_role_name(const std::string &role)
{
	if (role.empty() || role.size() > 64)
		return false;
	return std::all_of(role.begin(), role.end(), [](unsigned char value) {
		return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
			   (value >= '0' && value <= '9') || value == '_' || value == '-';
	});
}

bool valid_roles(const RoleSnapshot &snapshot)
{
	if (snapshot.population < 1 || snapshot.population > 128 || snapshot.roles.empty() ||
			snapshot.roles.size() > 16 || !valid_role_name(snapshot.fallback))
		return false;
	std::set<std::string> unique;
	for (const auto &role : snapshot.roles) {
		if (!valid_role_name(role.role) || !unique.insert(role.role).second ||
				role.current > 128 || role.target > 128 || role.jobs > 512 ||
				!finite_range(role.demand, 0.0, 100000.0))
			return false;
	}
	return true;
}

} // namespace

std::optional<SurvivalDecision> decide_survival(
		const SurvivalSnapshot &snapshot, const SurvivalFacts &facts)
{
	if (!valid_survival(snapshot, facts))
		return std::nullopt;

	const bool cold_risk =
			snapshot.cold_damage_rate > 0.0 && snapshot.last_heat < snapshot.cold_below;
	const bool hot_risk =
			snapshot.hot_damage_rate > 0.0 && snapshot.last_heat > snapshot.hot_above;
	const double damage_rate = (cold_risk ? snapshot.cold_damage_rate : 0.0) +
							   (hot_risk ? snapshot.hot_damage_rate : 0.0);
	const bool thermal_risk = damage_rate > 0.0;
	const bool immediate = snapshot.seeking_air || snapshot.contact_rate > 0.0;

	SurvivalDecision base;
	base.hunger_seconds = estimated_seconds(snapshot.hunger, snapshot.hunger_drain);
	base.environment_seconds = immediate ? 0.0
							   : thermal_risk
									   ? estimated_seconds(snapshot.hp, damage_rate)
									   : SAFE_TIME_HORIZON_SECONDS;

	const bool hunger_begging =
			snapshot.hunger_max > 0.0 &&
			snapshot.hunger <= snapshot.hunger_max * snapshot.food_seek_fraction;
	return tick_survival_tree(snapshot, facts, base, hunger_begging, thermal_risk);
}

std::optional<RoleDecision> select_role(const RoleSnapshot &snapshot)
{
	if (!valid_roles(snapshot))
		return std::nullopt;
	if (snapshot.threat) {
		const auto guard = std::find_if(
				snapshot.roles.begin(), snapshot.roles.end(), [](const RoleNeed &role) {
					return role.role == "guard" && role.current < role.target;
				});
		if (guard != snapshot.roles.end())
			return RoleDecision{"guard", "threat"};
	}

	const RoleNeed *best = nullptr;
	std::size_t best_index = 0;
	for (std::size_t i = 0; i < snapshot.roles.size(); ++i) {
		const RoleNeed &candidate = snapshot.roles[i];
		if (candidate.demand <= 0.0)
			continue;
		if (!best) {
			best = &candidate;
			best_index = i;
			continue;
		}
		const int deficit =
				static_cast<int>(candidate.target) - static_cast<int>(candidate.current);
		const int best_deficit =
				static_cast<int>(best->target) - static_cast<int>(best->current);
		const bool better =
				candidate.demand != best->demand	 ? candidate.demand > best->demand
				: deficit != best_deficit			 ? deficit > best_deficit
				: candidate.jobs != best->jobs		 ? candidate.jobs < best->jobs
				: candidate.current != best->current ? candidate.current < best->current
				: i != best_index					 ? i < best_index
													 : candidate.role < best->role;
		if (better) {
			best = &candidate;
			best_index = i;
		}
	}
	if (best)
		return RoleDecision{best->role, "demand"};

	const auto quota = std::find_if(snapshot.roles.begin(), snapshot.roles.end(),
			[](const RoleNeed &role) { return role.current < role.target; });
	if (quota != snapshot.roles.end())
		return RoleDecision{quota->role, "quota"};
	return RoleDecision{snapshot.fallback, "fallback"};
}

} // namespace fm_village_needs
