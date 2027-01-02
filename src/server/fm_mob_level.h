// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <string>

#include "irr_v3d.h"
#include "server/fm_mob_definition.h"

float fm_mob_sample_level_field(u64 world_seed, const std::string &species,
		const FmMobDefinition &definition, v3pos_t position);
u16 fm_mob_sample_level(u64 world_seed, const std::string &species,
		const FmMobDefinition &definition, v3pos_t position);
