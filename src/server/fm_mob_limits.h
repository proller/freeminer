// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "constants.h"

namespace fm_mob_limits
{
// Keep native mobs inside the current active-object and static-object
// round-trip envelope. The wide limit remains gated by USE_POS32 and the
// signed F1000 range used by the outer static-object record.
#if USE_POS32
inline constexpr float max_position_nodes = 200000.0f;
#else
inline constexpr float max_position_nodes = 30000.0f;
#endif

inline constexpr float max_position_world = max_position_nodes * BS;
inline constexpr float max_progression_radius_nodes = 2.828427125f * max_position_nodes;
} // namespace fm_mob_limits
