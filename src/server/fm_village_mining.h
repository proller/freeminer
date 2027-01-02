// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fm_village_mining
{

inline constexpr std::size_t MAX_PERSONAL_SLOTS = 8;
inline constexpr std::size_t MAX_TOOLS = 8;
inline constexpr std::size_t MAX_CUTS = 8;
inline constexpr std::size_t MAX_PROVISIONS = 16;
inline constexpr std::uint64_t MAX_STACK = 65535;
inline constexpr std::uint64_t MAX_WEAR = 65536;

struct DigProfile
{
	bool diggable = false;
	double time = 0.0;
	std::uint64_t wear = 0;
};

// remaining_wear is a normalized 1..65536 tool budget. A hand uses wear=0 in
// its cut profiles and may have remaining_wear=0. Only a personal inventory
// tool sets frees_personal_slot, never a wielded or stock tool.
struct ToolBudget
{
	std::uint64_t remaining_wear = 0;
	bool frees_personal_slot = false;
};

struct CutBudget
{
	std::string drop;
	std::uint64_t count = 0;
	std::uint64_t max_stack = 0;
	std::uint64_t partial_capacity = 0;
	// Parallel to ShiftInput::tools.
	std::vector<DigProfile> tools;
};

struct ProvisionBill
{
	std::string item;
	std::uint64_t required = 0;
	std::uint64_t carried = 0;
	std::uint64_t stock = 0;
};

struct ShiftInput
{
	std::uint64_t empty_slots = 0;
	bool at_entrance = false;
	bool route_valid = false;
	bool return_route_valid = false;
	bool light_valid = false;
	bool transaction_pending = false;
	std::vector<ToolBudget> tools;
	std::vector<CutBudget> cuts;
	std::vector<ProvisionBill> provisions;
};

struct Deficit
{
	std::string item;
	std::uint64_t missing = 0;
};

struct Decision
{
	std::string action;
	std::string reason;
	std::size_t admitted_cuts = 0;
	std::vector<Deficit> deficits;
};

// Advisory budgets only: cuts, tools, and provisions are not reservations.
// Ordinary per-cut checks must revalidate the world, inventory, and stock.
// The first unaffordable cut stops the preview; later cuts are not required.
// Invalid normalized input returns nullopt. Otherwise action is work,
// resupply, return, evacuate, or blocked and reason is a stable identifier.
std::optional<Decision> plan_shift(const ShiftInput &input);

} // namespace fm_village_mining
