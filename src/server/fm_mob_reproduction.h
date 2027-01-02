// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_definition.h"
#include "server/fm_mob_brain.h"
#include <array>
#include <memory>
#include <string>

class FmMobSAO;

struct FmMobBirthRequest
{
	std::string species;
	std::array<u16, 2> parent_ids{{0, 0}};
	std::array<std::string, 2> parent_guids;
	u8 parent_count = 2;
	std::uint64_t birth_id = 0;
	std::array<v3opos_t, 9> positions;
	u8 position_count = 0;
	FmMobInstanceOverrides overrides;
	FmMobGenome genome;
	std::shared_ptr<const fm_mob_brain::Model> inherited_brain;
	std::shared_ptr<const fm_mob_brain::ModelV2> inherited_brain_v2;
	fm_mob_brain::MutationInfo brain_mutation;
	bool child_wild = false;
};

std::uint64_t fm_mob_birth_definition_hash(
		FmMobSAO &first, FmMobSAO &second, std::uint8_t parent_count = 2);
