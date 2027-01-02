// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fm_village_mining.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>

namespace fm_village_mining
{
namespace
{

constexpr double MAX_DIG_TIME = 30.0;
constexpr std::uint64_t MAX_PARTIAL = MAX_PERSONAL_SLOTS * MAX_STACK;

std::uint64_t saturated_add(std::uint64_t first, std::uint64_t second)
{
	const std::uint64_t maximum = std::numeric_limits<std::uint64_t>::max();
	return first > maximum - second ? maximum : first + second;
}

std::uint64_t saturated_multiply(std::uint64_t first, std::uint64_t second)
{
	const std::uint64_t maximum = std::numeric_limits<std::uint64_t>::max();
	return first != 0 && second > maximum / first ? maximum : first * second;
}

bool valid_identifier(const std::string &name)
{
	return !name.empty() && name.size() <= 128;
}

bool valid_profile(const DigProfile &profile)
{
	return std::isfinite(profile.time) && profile.time >= 0.0 &&
		   profile.time <= MAX_DIG_TIME && profile.wear <= MAX_WEAR;
}

bool valid_input(const ShiftInput &input)
{
	if (input.empty_slots > MAX_PERSONAL_SLOTS || input.tools.size() > MAX_TOOLS ||
			input.cuts.empty() || input.cuts.size() > MAX_CUTS ||
			input.provisions.size() > MAX_PROVISIONS)
		return false;
	for (const auto &tool : input.tools)
		if (tool.remaining_wear > MAX_WEAR)
			return false;

	std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> drops;
	for (const auto &cut : input.cuts) {
		if (!valid_identifier(cut.drop) || cut.count == 0 || cut.count > 99 ||
				cut.max_stack == 0 || cut.max_stack > MAX_STACK ||
				cut.partial_capacity > MAX_PARTIAL ||
				cut.tools.size() != input.tools.size())
			return false;
		for (const auto &profile : cut.tools)
			if (!valid_profile(profile))
				return false;
		const auto [it, inserted] = drops.emplace(
				cut.drop, std::make_pair(cut.max_stack, cut.partial_capacity));
		if (!inserted &&
				it->second != std::make_pair(cut.max_stack, cut.partial_capacity))
			return false;
	}
	for (const auto &provision : input.provisions)
		if (!valid_identifier(provision.item) || provision.required > MAX_STACK ||
				provision.carried > MAX_STACK || provision.stock > MAX_STACK)
			return false;
	return true;
}

bool strictly_faster(double candidate, double current)
{
	const double scale = std::max({1.0, std::abs(candidate), std::abs(current)});
	const double tolerance = 1e-9 * scale;
	return candidate < current - tolerance;
}

bool store_drop(const CutBudget &cut, std::map<std::string, std::uint64_t> *partials,
		std::uint64_t *empty_slots)
{
	auto [it, inserted] = partials->emplace(cut.drop, cut.partial_capacity);
	(void)inserted;
	std::uint64_t &partial = it->second;
	const std::uint64_t empty_capacity = saturated_multiply(*empty_slots, cut.max_stack);
	if (saturated_add(partial, empty_capacity) < cut.count)
		return false;

	std::uint64_t remaining = cut.count;
	const std::uint64_t merged = std::min(partial, remaining);
	partial -= merged;
	remaining -= merged;
	if (remaining == 0)
		return true;

	const std::uint64_t residual = remaining % cut.max_stack;
	const std::uint64_t slots = remaining / cut.max_stack + (residual != 0 ? 1 : 0);
	*empty_slots -= slots;
	partial = residual != 0 ? cut.max_stack - residual : 0;
	return true;
}

std::vector<Deficit> provision_deficits(const ShiftInput &input)
{
	struct Availability
	{
		std::uint64_t required = 0;
		std::uint64_t carried = 0;
		std::uint64_t stock = 0;
	};
	std::map<std::string, Availability> bills;
	for (const auto &provision : input.provisions) {
		auto &bill = bills[provision.item];
		bill.required = saturated_add(bill.required, provision.required);
		// Repeated rows are repeated requirements, not repeated ownership.
		bill.carried = std::max(bill.carried, provision.carried);
		bill.stock = std::max(bill.stock, provision.stock);
	}

	std::vector<Deficit> deficits;
	for (const auto &[item, bill] : bills) {
		std::uint64_t available = bill.carried;
		if (input.at_entrance)
			available = saturated_add(available, bill.stock);
		if (bill.required > available)
			deficits.push_back({item, bill.required - available});
	}
	return deficits;
}

Decision decision_for(const ShiftInput &input, std::size_t admitted,
		const std::string &stop_reason, std::vector<Deficit> deficits)
{
	Decision decision;
	decision.admitted_cuts = admitted;
	decision.deficits = std::move(deficits);
	if (decision.deficits.empty() && admitted > 0) {
		decision.action = "work";
		decision.reason = admitted == input.cuts.size() ? "cuts_admitted" : stop_reason;
		return decision;
	}

	decision.reason = decision.deficits.empty() ? stop_reason : "provision_deficit";
	if (input.at_entrance)
		decision.action = "resupply";
	else if (input.return_route_valid)
		decision.action = "return";
	else
		decision.action = "blocked";
	return decision;
}

} // namespace

std::optional<Decision> plan_shift(const ShiftInput &input)
{
	if (!valid_input(input))
		return std::nullopt;
	if (input.transaction_pending)
		return Decision{"blocked", "transaction_pending", 0, {}};
	if (!input.route_valid)
		return Decision{"blocked", "route_invalid", 0, {}};
	if (!input.light_valid) {
		if (!input.at_entrance && input.return_route_valid)
			return Decision{"evacuate", "light_invalid", 0, {}};
		return Decision{"blocked", "light_invalid", 0, {}};
	}
	if (!input.at_entrance && !input.return_route_valid)
		return Decision{"blocked", "return_route_invalid", 0, {}};

	auto tools = input.tools;
	std::uint64_t empty_slots = input.empty_slots;
	std::map<std::string, std::uint64_t> partials;
	std::size_t admitted = 0;
	std::string stop_reason = "cuts_admitted";
	for (const auto &cut : input.cuts) {
		std::size_t selected = tools.size();
		double selected_time = 0.0;
		for (std::size_t i = 0; i < tools.size(); ++i) {
			const auto &profile = cut.tools[i];
			if (!profile.diggable || profile.wear > tools[i].remaining_wear)
				continue;
			if (selected == tools.size() ||
					strictly_faster(profile.time, selected_time)) {
				selected = i;
				selected_time = profile.time;
			}
		}
		if (selected == tools.size()) {
			stop_reason = "tool_durability";
			break;
		}

		const auto &profile = cut.tools[selected];
		if (profile.wear != 0) {
			tools[selected].remaining_wear -= profile.wear;
			if (tools[selected].remaining_wear == 0 &&
					tools[selected].frees_personal_slot) {
				empty_slots = std::min<std::uint64_t>(
						MAX_PERSONAL_SLOTS, saturated_add(empty_slots, 1));
				tools[selected].frees_personal_slot = false;
			}
		}
		if (!store_drop(cut, &partials, &empty_slots)) {
			stop_reason = "cargo_capacity";
			break;
		}
		++admitted;
	}

	return decision_for(input, admitted, stop_reason, provision_deficits(input));
}

} // namespace fm_village_mining
