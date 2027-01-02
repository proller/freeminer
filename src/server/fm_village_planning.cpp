// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fm_village_planning.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <set>

namespace fm_village_planning
{
namespace
{
} // namespace

std::optional<PadPlan> select_pad(const v3pos_t &origin,
		const std::vector<PadColumn> &columns, const PadLimits &limits)
{
	if (columns.empty() || columns.size() > 64 || limits.max_grade_shift < 0 ||
			limits.max_grade_shift > 8 || limits.max_fill_depth < 0 ||
			limits.max_fill_depth > 4 || limits.max_edits == 0 || limits.max_edits > 32)
		return std::nullopt;
	for (const auto &column : columns)
		if (!column.valid || !column.safe_top)
			return std::nullopt;
	const pos_t base_grade = origin.Y - 1;
	PadPlan best;
	bool found = false;
	for (pos_t shift = -limits.max_grade_shift; shift <= limits.max_grade_shift;
			++shift) {
		const pos_t grade = base_grade + shift;
		PadPlan candidate;
		candidate.origin = v3pos_t(origin.X, grade + 1, origin.Z);
		candidate.grade = grade;
		std::int32_t roughness = 0;
		for (const auto &column : columns) {
			const pos_t delta = column.top - grade;
			if (delta > 1 || delta < -limits.max_fill_depth) {
				candidate.edits = limits.max_edits + 1;
				break;
			}
			const v3pos_t top = origin + column.offset;
			const v3pos_t surface(top.X, column.top, top.Z);
			if (delta == 1) {
				if (!column.can_cut) {
					candidate.edits = limits.max_edits + 1;
					break;
				}
				candidate.cuts.push_back({surface, column.node_name, column.param2});
				++candidate.edits;
			} else if (delta < 0) {
				for (pos_t y = column.top + 1; y <= grade; ++y) {
					candidate.fills.emplace_back(surface.X, y, surface.Z);
					++candidate.edits;
				}
			} else {
				candidate.retained_supports.push_back(surface);
			}
			roughness += std::abs(delta);
			if (candidate.edits > limits.max_edits)
				break;
		}
		if (candidate.edits > limits.max_edits)
			continue;
		candidate.score = static_cast<std::int32_t>(
				candidate.edits * 100 + std::abs(grade - base_grade) * 20 + roughness);
		if (!found || candidate.score < best.score ||
				(candidate.score == best.score && candidate.grade < best.grade)) {
			best = std::move(candidate);
			found = true;
		}
	}
	return found ? std::optional<PadPlan>(std::move(best)) : std::nullopt;
}

} // namespace fm_village_planning
