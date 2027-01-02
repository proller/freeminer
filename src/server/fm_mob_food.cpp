// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_food.h"
#include "serverenvironment.h"
#include "server/fm_mob_environment.h"

#include <algorithm>

std::string fm_mob_food_node_key(const v3pos_t &pos)
{
	return "node:" + std::to_string(pos.X) + "," + std::to_string(pos.Y) + "," +
		   std::to_string(pos.Z);
}

bool FmMobEnvironment::reserveMobFood(
		const std::string &food, const std::string &owner, float ttl)
{
	const auto found = m_mob_food_claims.find(food);
	if (found != m_mob_food_claims.end() && found->second.owner != owner)
		return false;
	if (found == m_mob_food_claims.end())
		m_mob_food_claims.emplace(food, FmMobFoodClaim{owner, ttl});
	else if (ttl > found->second.remaining)
		found->second.remaining = ttl;
	return true;
}

bool FmMobEnvironment::isMobFoodReserved(
		const std::string &food, const std::string &owner) const
{
	const auto found = m_mob_food_claims.find(food);
	return found != m_mob_food_claims.end() && found->second.owner != owner;
}

void FmMobEnvironment::releaseMobFood(const std::string &food, const std::string &owner)
{
	const auto found = m_mob_food_claims.find(food);
	if (found != m_mob_food_claims.end() && found->second.owner == owner)
		m_mob_food_claims.erase(found);
}

void FmMobEnvironment::stepMobFoodClaims(float dtime)
{
	const float elapsed = std::clamp(dtime, 0.0f, 1.0f);
	for (auto it = m_mob_food_claims.begin(); it != m_mob_food_claims.end();) {
		it->second.remaining -= elapsed;
		if (it->second.remaining <= 0.0f)
			it = m_mob_food_claims.erase(it);
		else
			++it;
	}
}
