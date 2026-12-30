// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <mutex>
#include "irr_v3d.h"
#include "util/unordered_map_hash.h"

namespace farmesh
{
// Serialize the final writes for each block across the merger and OSM fallback.
// This also orders their ready notifications, so real merged data wins a race.
inline std::unique_lock<std::mutex> lockFarBlockWrite(
		const v3bpos_t &pos, block_step_t step)
{
	static std::array<std::mutex, 64> locks;
	return std::unique_lock(locks[(v3bposHash{}(pos) ^ step) % locks.size()]);
}
}
