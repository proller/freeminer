// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <cctype>
#include <cstdint>
#include <optional>
#include "irr_v3d.h"
#include "server/fm_mob_genome.h"
#include <string>
#include <utility>
#include <vector>

inline bool fm_mob_valid_stat_id(const std::string &id)
{
	if (id.empty() || id.size() > 64 || id == "hp" || id == "hunger")
		return false;
	const unsigned char first = static_cast<unsigned char>(id.front());
	if (!std::isalpha(first) && first != '_')
		return false;
	for (const unsigned char c : id)
		if (!std::isalnum(c) && c != '_' && c != ':' && c != '-')
			return false;
	return true;
}

struct FmMobStatDefinition
{
	std::string id;
	float minimum = 0.0f;
	float maximum = 100.0f;
	float initial = 0.0f;
	float rate = 0.0f;
	bool seek_food = false;
	float seek_below = 85.0f;
};

struct FmMobReproductionDefinition
{
	bool enabled = false;
	bool asexual = false;
	bool allow_wild = false;
	float radius = 8.0f;
	float reach = 1.5f;
	float satiety = 85.0f;
	float cost = 20.0f;
	float cooldown = 60.0f;
	float gestation_seconds = 0.0f;
	unsigned int child_level = 0;
};

struct FmMobHuntPlayerRule
{
	bool enabled = false;
	pos_t surface_search = 0;
	float depth_min = 0.0f;
	float depth_max = 0.0f;
	pos_t cover_distance = 0;
	int max_light = -1;
	bool target_light_only = false;
	std::vector<std::string> biomes;
	std::vector<std::string> ground_groups;
	std::vector<std::string> ground_nodes;
};
