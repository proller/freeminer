// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <functional>
#include <utility>

namespace fm_behavior_tree
{
// Tick eligible leaves in profile order. The first executor that reports a
// running or completed action stops the selector.
template <typename LeafRange, typename Eligible, typename Execute>
bool tick_selector(const LeafRange &leaves, Eligible &&eligible, Execute &&execute)
{
	for (const auto &leaf : leaves) {
		if (std::invoke(eligible, leaf) && std::invoke(execute, leaf))
			return true;
	}
	return false;
}
} // namespace fm_behavior_tree
