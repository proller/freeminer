// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "irr_v3d.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fm_village_planning
{

struct MaterialStep
{
	std::string role;
	std::string preferred_item;
};

struct MaterialPlan
{
	bool complete = false;
	std::vector<std::string> items;
	std::map<std::string, std::uint32_t> bill;
	std::string blocker;
};

// Allocate stock in input order. Each material role first prefers one uniform
// option, then explicitly permits a mixed palette when stock is fragmented.
MaterialPlan select_materials(const std::vector<MaterialStep> &steps,
		const std::map<std::string, std::vector<std::string>> &options,
		const std::map<std::string, std::uint32_t> &stock);

struct PadColumn
{
	v3pos_t offset;
	pos_t top = 0;
	bool valid = false;
	bool safe_top = false;
	bool can_cut = false;
	std::string node_name;
	std::uint8_t param2 = 0;
};

struct PadCut
{
	v3pos_t pos;
	std::string node_name;
	std::uint8_t param2 = 0;
};

struct PadPlan
{
	v3pos_t origin;
	pos_t grade = 0;
	std::vector<PadCut> cuts;
	std::vector<v3pos_t> fills;
	std::vector<v3pos_t> retained_supports;
	std::uint32_t edits = 0;
	std::int32_t score = 0;
};

struct PadLimits
{
	pos_t max_grade_shift = 4;
	pos_t max_fill_depth = 3;
	std::uint32_t max_edits = 16;
};

// Column data is captured from the actual map by the Lua API. Unknown nodes
// fail closed. Only one cut per column and fills from the verified support
// upward are considered; each edit remains a normal Lua worker transaction.
std::optional<PadPlan> select_pad(const v3pos_t &origin,
		const std::vector<PadColumn> &columns, const PadLimits &limits);

} // namespace fm_village_planning
