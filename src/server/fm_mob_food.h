// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "irr_v3d.h"
#include <string>

struct FmMobFoodClaim
{
	std::string owner;
	float remaining = 0.0f;
};

std::string fm_mob_food_node_key(const v3pos_t &pos);
