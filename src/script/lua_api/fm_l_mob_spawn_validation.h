// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <array>
#include <string>

class ServerEnvironment;

// Validate an untraced natural-spawn candidate without constructing Lua
// position or collision-box tables. Coordinates are in node units.
const char *fmValidateNativeMobSpawnCandidate(ServerEnvironment *env, double x, double y,
		double z, double ground_y, const std::array<double, 6> &box, bool swims,
		bool swims_in_lava, double extra_headroom, bool check_support,
		bool check_collision, const std::string &actor = "");
