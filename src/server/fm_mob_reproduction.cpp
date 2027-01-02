// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_reproduction.h"
#include "serverenvironment.h"
#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao.h"
#include "server/fm_mob_birth_journal.h"
#include "server/fm_mob_population.h"
#include "scripting_server.h"
#include "mapblock.h"
#include "noise.h"
#include "settings.h"
#include "util/serialize.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>
#include <unordered_map>

namespace
{

constexpr std::size_t FM_MOB_MAX_PENDING_BIRTHS = 256;

void hashBirthValue(std::uint64_t *hash, std::uint32_t value)
{
	for (unsigned int shift = 0; shift < 32; shift += 8) {
		*hash ^= (value >> shift) & 0xff;
		*hash *= 1099511628211ULL;
	}
}

void hashBirthString(std::uint64_t *hash, const std::string &value)
{
	for (const unsigned char byte : value) {
		*hash ^= byte;
		*hash *= 1099511628211ULL;
	}
	hashBirthValue(hash, static_cast<std::uint32_t>(value.size()));
}

bool updateBirthJournal(MapBlock *block, const FmMobBirthJournalEntry *add,
		std::uint64_t remove_birth_id = 0)
{
	if (!block || (add && !fm_mob_birth_journal::valid(*add)))
		return false;
	FmMobBirthJournal journal;
	if (!fm_mob_birth_journal::decode(block->getStoredStaticData(), &journal))
		return false;
	if (add) {
		for (const auto &entry : journal.entries) {
			if (entry.birth_id == add->birth_id)
				return entry.phase == add->phase &&
					   entry.parent_count == add->parent_count &&
					   entry.species == add->species &&
					   entry.parent_guids == add->parent_guids &&
					   entry.parent_blocks == add->parent_blocks &&
					   entry.parent_birth_counts == add->parent_birth_counts &&
					   entry.definition_hash == add->definition_hash &&
					   entry.child_block == add->child_block &&
					   entry.child_position == add->child_position &&
					   entry.child_guid == add->child_guid &&
					   entry.child_static_data == add->child_static_data;
			if (entry.child_guid == add->child_guid)
				return false;
			for (std::size_t parent = 0; parent < add->parent_count; ++parent) {
				for (std::size_t existing = 0; existing < entry.parent_count;
						++existing) {
					if (add->parent_guids[parent] == entry.parent_guids[existing] ||
							add->parent_guids[parent] == entry.child_guid ||
							entry.parent_guids[existing] == add->child_guid)
						return false;
				}
			}
		}
		if (journal.entries.size() >= fm_mob_birth_journal::MAX_ENTRIES_PER_BLOCK)
			return false;
		journal.entries.push_back(*add);
	}
	if (remove_birth_id) {
		journal.entries.erase(
				std::remove_if(journal.entries.begin(), journal.entries.end(),
						[&](const auto &entry) {
							return entry.birth_id == remove_birth_id;
						}),
				journal.entries.end());
	}
	std::string encoded;
	if (fm_mob_birth_journal::encode(journal, &encoded) != FmMobBirthJournalResult::Ok)
		return false;
	return block->setStoredStaticData(encoded);
}

std::uint64_t fm_mob_brain_mix64(std::uint64_t value)
{
	value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
	value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
	return value ^ (value >> 31);
}

}

std::uint64_t fm_mob_birth_definition_hash(
		FmMobSAO &first, FmMobSAO &second, std::uint8_t parent_count)
{
	std::uint64_t hash = 14695981039346656037ULL;
	hashBirthString(&hash, first.getName());
	hashBirthValue(&hash, parent_count);
	const FmMobSAO *parents[] = {&first, &second};
	for (std::size_t i = 0; i < parent_count && i < 2; ++i) {
		const FmMobSAO *parent = parents[i];
		const auto &definition = parent->getDefinition();
		const auto &reproduction = definition.reproduction;
		hashBirthValue(&hash, reproduction.enabled ? 1 : 0);
		hashBirthValue(&hash, reproduction.asexual ? 1 : 0);
		for (const float value :
				{definition.hunger_max, reproduction.cost, reproduction.cooldown}) {
			std::uint32_t bits = 0;
			static_assert(sizeof(bits) == sizeof(value), "32-bit floats are required");
			std::memcpy(&bits, &value, sizeof(bits));
			hashBirthValue(&hash, bits);
		}
	}
	return hash ? hash : 1;
}

fm_mob_brain::Model fm_mob_brain::mutate(const Model &donor, std::uint64_t birth_id,
		std::uint16_t chance_per_thousand, MutationInfo *mutation)
{
	if (mutation)
		*mutation = {};
	if (chance_per_thousand > 1000 || !validInheritance(donor))
		return donor;
	Model child = donor;
	std::uint64_t model_hash =
			birth_id ^ (std::uint64_t(donor.id) << 32) ^ 0x9e3779b97f4a7c15ULL;
	model_hash = (model_hash ^ (model_hash >> 30)) * 0xbf58476d1ce4e5b9ULL;
	model_hash = (model_hash ^ (model_hash >> 27)) * 0x94d049bb133111ebULL;
	model_hash ^= model_hash >> 31;
	child.id = static_cast<std::uint32_t>(model_hash);
	if (!child.id)
		child.id = 1;
	if (!chance_per_thousand)
		return child;

	// Versioned domain separation keeps brain mutation draws stable and isolated
	// from unrelated uses of the world RNG.
	constexpr std::uint64_t mutation_domain_v1 = 0x464d4d4f42425231ULL; // "FMMOBBR1"
	const std::uint64_t donor_component = std::uint64_t(donor.id) << 32;
	const std::uint64_t state =
			fm_mob_brain_mix64(birth_id ^ donor_component ^ mutation_domain_v1);
	const std::uint64_t sequence =
			fm_mob_brain_mix64(birth_id + donor_component + mutation_domain_v1);
	PcgRandom random(state, sequence);
	if (random.range(1000U) >= chance_per_thousand)
		return child;

	constexpr std::size_t output_weights = INPUTS * HIDDEN + HIDDEN;
	constexpr std::size_t output_bias = output_weights + HIDDEN * OUTPUTS;
	constexpr std::size_t eligible_coefficients =
			(OUTPUTS - FIRST_MUTABLE_GOAL) * (HIDDEN + 1);
	for (int attempt = 0; attempt < 8; ++attempt) {
		const std::size_t selected =
				random.range(static_cast<u32>(eligible_coefficients));
		const std::size_t goal = FIRST_MUTABLE_GOAL + selected / (HIDDEN + 1);
		const std::size_t coefficient = selected % (HIDDEN + 1);
		const std::size_t index = coefficient < HIDDEN
										  ? output_weights + goal * HIDDEN + coefficient
										  : output_bias + goal;
		const int direction = random.range(2U) == 0 ? -1 : 1;
		const int step = 8 + static_cast<int>(random.range(25U));
		const int founder = child.founder_parameters[index];
		const int lower = std::max(-8192, founder - 256);
		const int upper = std::min(8192, founder + 256);
		const int changed =
				std::clamp<int>(child.parameters[index] + direction * step, lower, upper);
		if (std::abs(changed - child.parameters[index]) < 8)
			continue;
		std::int32_t total_drift = 0;
		for (std::size_t i = 0; i < PARAMETERS; ++i) {
			const int value = i == index ? changed : child.parameters[i];
			total_drift += std::abs(value - child.founder_parameters[i]);
		}
		if (total_drift > 1024)
			continue;
		child.parameters[index] = static_cast<std::int16_t>(changed);
		if (mutation) {
			mutation->applied = true;
			mutation->index = index;
			mutation->delta =
					static_cast<std::int16_t>(changed - int(donor.parameters[index]));
		}
		return child;
	}
	return child;
}

fm_mob_brain::ModelV2 fm_mob_brain::mutateV2(const ModelV2 &donor, std::uint64_t birth_id,
		std::uint16_t chance_per_thousand, MutationInfo *mutation)
{
	if (mutation)
		*mutation = {};
	if (chance_per_thousand > 1000 || !validNetwork<FMB2_OUTPUTS>(donor.parameters))
		return donor;
	ModelV2 child = donor;
	if (!child.has_founder) {
		child.founder_id = child.id;
		child.founder_parameters = child.parameters;
		child.has_founder = true;
	}
	if (!validInheritanceV2(child))
		return donor;
	std::uint64_t model_hash =
			birth_id ^ (std::uint64_t(donor.id) << 32) ^ 0x9e3779b97f4a7c15ULL;
	model_hash = (model_hash ^ (model_hash >> 30)) * 0xbf58476d1ce4e5b9ULL;
	model_hash = (model_hash ^ (model_hash >> 27)) * 0x94d049bb133111ebULL;
	model_hash ^= model_hash >> 31;
	child.id = static_cast<std::uint32_t>(model_hash);
	if (!child.id)
		child.id = 1;
	if (!chance_per_thousand)
		return child;

	constexpr std::uint64_t mutation_domain_v2 = 0x464d4d4f42425232ULL; // "FMMOBBR2"
	const std::uint64_t donor_component = std::uint64_t(donor.id) << 32;
	const std::uint64_t state =
			fm_mob_brain_mix64(birth_id ^ donor_component ^ mutation_domain_v2);
	const std::uint64_t sequence =
			fm_mob_brain_mix64(birth_id + donor_component + mutation_domain_v2);
	PcgRandom random(state, sequence);
	if (random.range(1000U) >= chance_per_thousand)
		return child;

	constexpr std::size_t output_weights = INPUTS * HIDDEN + HIDDEN;
	constexpr std::size_t output_bias = output_weights + HIDDEN * FMB2_OUTPUTS;
	constexpr std::size_t eligible_coefficients =
			(FMB2_OUTPUTS - FIRST_MUTABLE_GOAL) * (HIDDEN + 1);
	for (int attempt = 0; attempt < 8; ++attempt) {
		const std::size_t selected =
				random.range(static_cast<u32>(eligible_coefficients));
		const std::size_t goal = FIRST_MUTABLE_GOAL + selected / (HIDDEN + 1);
		const std::size_t coefficient = selected % (HIDDEN + 1);
		const std::size_t index = coefficient < HIDDEN
										  ? output_weights + goal * HIDDEN + coefficient
										  : output_bias + goal;
		const int direction = random.range(2U) == 0 ? -1 : 1;
		const int step = 8 + static_cast<int>(random.range(25U));
		const int founder = child.founder_parameters[index];
		const int lower = std::max(-8192, founder - 256);
		const int upper = std::min(8192, founder + 256);
		const int changed =
				std::clamp<int>(child.parameters[index] + direction * step, lower, upper);
		if (std::abs(changed - child.parameters[index]) < 8)
			continue;
		std::int32_t total_drift = 0;
		for (std::size_t i = 0; i < FMB2_PARAMETERS; ++i) {
			const int value = i == index ? changed : child.parameters[i];
			total_drift += std::abs(value - child.founder_parameters[i]);
		}
		if (total_drift > 1024)
			continue;
		child.parameters[index] = static_cast<std::int16_t>(changed);
		if (mutation) {
			mutation->applied = true;
			mutation->index = index;
			mutation->delta =
					static_cast<std::int16_t>(changed - int(donor.parameters[index]));
		}
		return child;
	}
	return child;
}

bool FmMobEnvironment::queueMobBirth(FmMobBirthRequest request)
{
	if (request.species.empty() ||
			(request.parent_count != 1 && request.parent_count != 2) ||
			request.parent_ids[0] == 0 || request.parent_guids[0].empty() ||
			(request.parent_count == 2 &&
					(request.parent_ids[1] == 0 || request.parent_guids[1].empty() ||
							request.parent_guids[0] == request.parent_guids[1])) ||
			(request.parent_count == 1 &&
					(request.parent_ids[1] != request.parent_ids[0] ||
							request.parent_guids[1] != request.parent_guids[0])) ||
			!request.birth_id || request.position_count == 0 ||
			request.position_count > request.positions.size() ||
			(request.overrides.groups && request.overrides.groups->size() > 16) ||
			request.overrides.initial_stats.size() > 16)
		return false;
	for (size_t i = 0; i < request.position_count; ++i) {
		const auto &pos = request.positions[i];
		if (!std::isfinite(pos.X) || !std::isfinite(pos.Y) || !std::isfinite(pos.Z))
			return false;
	}
	std::array<std::string, 2> pair = request.parent_guids;
	if (request.parent_count == 1)
		pair[1] = pair[0];
	std::sort(pair.begin(), pair.end());
	for (const auto &existing : m_pending_mob_births) {
		auto other = existing.parent_guids;
		if (existing.parent_count == 1)
			other[1] = other[0];
		std::sort(other.begin(), other.end());
		if (pair == other && request.parent_count == existing.parent_count)
			return true;
		if (existing.birth_id == request.birth_id)
			return false;
	}
	if (m_pending_mob_births.size() >= FM_MOB_MAX_PENDING_BIRTHS)
		return false;
	// Additional requests can be queued from callbacks only on the environment thread.
	m_pending_mob_births.emplace_back(std::move(request));
	return true;
}

void FmMobEnvironment::cancelMobBirth(const std::array<std::string, 2> &parents)
{
	auto pair = parents;
	std::sort(pair.begin(), pair.end());
	m_pending_mob_births.erase(
			std::remove_if(m_pending_mob_births.begin(), m_pending_mob_births.end(),
					[&](const auto &request) {
						auto other = request.parent_guids;
						if (request.parent_count == 1)
							other[1] = other[0];
						std::sort(other.begin(), other.end());
						return pair == other;
					}),
			m_pending_mob_births.end());
}

void FmMobEnvironment::commitMobBirths()
{
	std::vector<FmMobBirthRequest> work;
	work.swap(m_pending_mob_births);
	std::unordered_map<std::string, std::string> spawn_categories;
	std::unordered_map<std::string, std::string> managed_categories;
	bool quota_categories_loaded = false;
	u32 max_active = 400;
	g_settings->getU32NoEx("fm_mob_max_active", max_active);
	auto &population = getMobPopulationIndex();
	for (auto &request : work) {
		FmMobSAO *parents[2] = {
				dynamic_cast<FmMobSAO *>(m_env.getActiveObject(request.parent_ids[0])),
				request.parent_count == 1
						? dynamic_cast<FmMobSAO *>(
								  m_env.getActiveObject(request.parent_ids[0]))
						: dynamic_cast<FmMobSAO *>(
								  m_env.getActiveObject(request.parent_ids[1])),
		};
		if (!parents[0] || !parents[1] ||
				parents[0]->getGUID() != request.parent_guids[0] ||
				parents[1]->getGUID() != request.parent_guids[1] ||
				parents[0]->isGone() || parents[1]->isGone()) {
			for (size_t i = 0; i < request.parent_count; ++i) {
				FmMobSAO *parent = parents[i];
				const size_t partner_index = 1 - i;
				if (parent && parent->getGUID() == request.parent_guids[i] &&
						parent->hasPendingBirthFrom(request.parent_ids[partner_index],
								request.parent_guids[partner_index]))
					parent->failBirth("parent_unavailable");
			}
			continue;
		}

		auto &first = *parents[0];
		auto &second = *parents[1];
		auto fail = [&](const std::string &reason) {
			if (first.hasPendingBirthFrom(second))
				first.failBirth(reason);
			if (request.parent_count == 2 && second.hasPendingBirthFrom(first))
				second.failBirth(reason);
		};
		if (!first.hasPendingBirthFrom(second) ||
				(request.parent_count == 2 && !second.hasPendingBirthFrom(first)) ||
				!first.canMateWithDeferredBirth(second, request.birth_id) ||
				!second.canMateWithDeferredBirth(first, request.birth_id)) {
			fail("parents_unavailable");
			continue;
		}
		if ((first.getDefinition().has_can_breed_callback &&
					!m_env.getScriptIface()->fm_mob_CanBreed(first.getId(), &second)) ||
				(request.parent_count == 2 &&
						second.getDefinition().has_can_breed_callback &&
						!m_env.getScriptIface()->fm_mob_CanBreed(
								second.getId(), &first)) ||
				!first.canMateWith(second) || !second.canMateWith(first)) {
			fail("parent_policy_denied");
			continue;
		}

		const auto first_pos = first.getBasePosition();
		const auto second_pos = second.getBasePosition();
		const auto &config = first.getDefinition().reproduction;
		const auto &definition = first.getDefinition();
		const bool uses_spawn_category = request.child_wild &&
										 !definition.spawn_category.empty() &&
										 definition.spawn_max_category_population > 0;
		const bool uses_managed_category = !request.child_wild &&
										   !definition.managed_category.empty() &&
										   definition.managed_max_category_population > 0;
		if ((uses_spawn_category || uses_managed_category) && !quota_categories_loaded) {
			if (!population.hasSpeciesCategoryCache()) {
				m_env.getScriptIface()->fm_mob_GetQuotaCategoryMaps(
						&spawn_categories, &managed_categories);
			}
			quota_categories_loaded = true;
		}
		const v3bpos_t block_pos = getNodeBlockPos(oposToPos(first_pos, BS));
		if (first_pos.getDistanceFrom(second_pos) > config.radius * BS) {
			fail("birth_position_changed");
			continue;
		}
		auto block = m_env.getMap().getBlock(block_pos, false, true);
		if (!block ||
				m_env.getScriptIface()->fm_mob_IsProtected(oposToPos(first_pos, BS)) ||
				m_env.getScriptIface()->fm_mob_IsProtected(oposToPos(second_pos, BS))) {
			fail("birth_position_blocked");
			continue;
		}
		const v3bpos_t first_static_block(
				first.m_static_block.X, first.m_static_block.Y, first.m_static_block.Z);
		const v3bpos_t second_static_block(second.m_static_block.X,
				second.m_static_block.Y, second.m_static_block.Z);
		const bool persistent_parents = first.m_static_exists || second.m_static_exists;
		if (persistent_parents &&
				(!first.m_static_exists || !second.m_static_exists ||
						first_static_block != block_pos ||
						second_static_block !=
								getNodeBlockPos(oposToPos(second_pos, BS)))) {
			fail("birth_static_checkpoint_invalid");
			continue;
		}
		auto has_birth_intent_conflict = [&]() {
			bool intent_conflict =
					first.getDeferredBirthId() != 0 ||
					(request.parent_count == 2 && second.getDeferredBirthId() != 0);
			std::array<v3bpos_t, 3> participant_blocks = {
					block_pos, first_static_block, second_static_block};
			for (std::size_t i = 0; i < participant_blocks.size() && !intent_conflict;
					++i) {
				if (std::find(participant_blocks.begin(), participant_blocks.begin() + i,
							participant_blocks[i]) != participant_blocks.begin() + i)
					continue;
				auto participant =
						m_env.getMap().getBlock(participant_blocks[i], false, true);
				FmMobBirthJournal journal;
				if (!participant ||
						!fm_mob_birth_journal::decode(
								participant->getStoredStaticData(), &journal)) {
					intent_conflict = true;
					break;
				}
				for (const auto &pending : journal.entries) {
					if (pending.birth_id == request.birth_id) {
						intent_conflict = true;
						break;
					}
					for (std::size_t parent = 0; parent < request.parent_count;
							++parent) {
						if (pending.child_guid == request.parent_guids[parent]) {
							intent_conflict = true;
							break;
						}
						for (std::size_t existing = 0; existing < pending.parent_count;
								++existing) {
							if (pending.parent_guids[existing] ==
									request.parent_guids[parent]) {
								intent_conflict = true;
								break;
							}
						}
						if (intent_conflict)
							break;
					}
					if (intent_conflict)
						break;
				}
				for (const auto &pending : journal.food_transfers) {
					for (std::size_t parent = 0; parent < request.parent_count;
							++parent) {
						if (std::find(pending.object_guids.begin(),
									pending.object_guids.end(),
									request.parent_guids[parent]) !=
								pending.object_guids.end()) {
							intent_conflict = true;
							break;
						}
					}
					if (intent_conflict)
						break;
				}
				for (const auto &pending : journal.node_food) {
					for (std::size_t parent = 0; parent < request.parent_count;
							++parent) {
						if (pending.mob_guid == request.parent_guids[parent]) {
							intent_conflict = true;
							break;
						}
					}
					if (intent_conflict)
						break;
				}
			}
			return intent_conflict;
		};
		if (persistent_parents && has_birth_intent_conflict()) {
			fail("birth_journal_conflict");
			continue;
		}

		if (first.getBasePosition() != first_pos ||
				second.getBasePosition() != second_pos) {
			fail("parents_moved");
			continue;
		}
		const v3opos_t region_center = first_pos;
		const float region_radius = definition.spawn_region_radius * BS;
		population.refresh(m_env.getServerMap());
		const FmMobPopulationRegionCounts stored_counts = population.countSpecies(
				request.species, region_center, 0.0f,
				definition.spawn_max_per_region > 0 ? region_radius : 0.0f, block_pos);
		const FmMobPopulationRegionCounts active_counts = population.countActiveSpecies(
				request.species, region_center, 0.0f,
				definition.spawn_max_per_region > 0 ? region_radius : 0.0f, block_pos);
		const size_t active_count = population.activeCount();
		const size_t species_count = active_counts.species;
		const size_t stored_species_count = stored_counts.species;
		const size_t region_count = stored_counts.rule_region + active_counts.rule_region;
		const size_t block_count = active_counts.block;
		const size_t stored_block_count = stored_counts.block;
		const size_t category_count =
				uses_spawn_category
						? (population.hasSpeciesCategoryCache()
										  ? population.spawnCategoryPopulationCount(
													definition.spawn_category)
										  : population.categoryCount(
													definition.spawn_category,
													spawn_categories) +
													population.activeCategoryCount(
															definition.spawn_category,
															spawn_categories, true))
				: uses_managed_category
						? (population.hasSpeciesCategoryCache()
										  ? population.managedCategoryPopulationCount(
													definition.managed_category)
										  : population.managedCategoryCount(
													definition.managed_category,
													managed_categories) +
													population.activeCategoryCount(
															definition.managed_category,
															managed_categories, false))
						: 0;
		const auto block_limit = definition.spawn_max_per_block;
		if (active_count >= max_active ||
				(definition.spawn_max_population != 0 &&
						species_count + stored_species_count >=
								definition.spawn_max_population) ||
				(definition.spawn_max_per_region > 0 &&
						region_count >= definition.spawn_max_per_region) ||
				(uses_spawn_category &&
						category_count >= definition.spawn_max_category_population) ||
				(uses_managed_category &&
						category_count >= definition.managed_max_category_population) ||
				(block_limit != 0 && block_count + stored_block_count >=
											 static_cast<size_t>(block_limit))) {
			fail("birth_capacity");
			continue;
		}

		std::shared_ptr<FmMobSAO> child;
		u16 child_id = 0;
		bool context_changed = false;
		for (size_t i = 0; i < request.position_count; ++i) {
			const auto &position = request.positions[i];
			if (first_pos.getDistanceFrom(position) > config.reach * BS ||
					second_pos.getDistanceFrom(position) > config.reach * BS ||
					getNodeBlockPos(oposToPos(position, BS)) != block_pos ||
					m_env.getScriptIface()->fm_mob_IsProtected(oposToPos(position, BS)))
				continue;
			if (first.getBasePosition() != first_pos ||
					second.getBasePosition() != second_pos ||
					!first.hasPendingBirthFrom(second) ||
					(request.parent_count == 2 && !second.hasPendingBirthFrom(first)) ||
					!first.canMateWithDeferredBirth(second, request.birth_id) ||
					!second.canMateWithDeferredBirth(first, request.birth_id)) {
				fail("parent_policy_changed");
				context_changed = true;
				break;
			}
			auto candidate = std::make_shared<FmMobSAO>(&m_env, position, request.species,
					request.child_wild, "", request.overrides, request.inherited_brain,
					request.birth_id, request.genome, request.parent_guids, "",
					request.inherited_brain_v2);
			const u16 candidate_id = m_env.addActiveObject(candidate);
			if (!candidate_id || candidate->isGone())
				continue;
			child = std::move(candidate);
			child_id = candidate_id;
			break;
		}
		if (context_changed)
			continue;
		if (!child) {
			fail("birth_spawn_rejected");
			continue;
		}
		if (persistent_parents &&
				(!child->m_static_exists || child->m_static_block != block_pos)) {
			child->markForRemoval();
			fail("birth_child_not_static_in_parent_block");
			continue;
		}
		if ((first.getDefinition().has_can_breed_callback &&
					!m_env.getScriptIface()->fm_mob_CanBreed(first.getId(), &second)) ||
				(request.parent_count == 2 &&
						second.getDefinition().has_can_breed_callback &&
						!m_env.getScriptIface()->fm_mob_CanBreed(
								second.getId(), &first)) ||
				first.getBasePosition() != first_pos ||
				second.getBasePosition() != second_pos) {
			// On-activate callbacks can change eligibility. Never leave an orphan behind.
			child->markForRemoval();
			fail("parent_policy_changed");
			continue;
		}
		if (persistent_parents) {
			if (has_birth_intent_conflict()) {
				child->markForRemoval();
				fail("birth_journal_conflict");
				continue;
			}
			if (!first.canDeferBirth(request.birth_id) ||
					(request.parent_count == 2 &&
							!second.canDeferBirth(request.birth_id))) {
				child->markForRemoval();
				fail("birth_journal_already_pending");
				continue;
			}
			first.deferBirth(request.birth_id, block_pos);
			if (request.parent_count == 2)
				second.deferBirth(request.birth_id, block_pos);
			first.syncStaticState();
			if (request.parent_count == 2)
				second.syncStaticState();
			// The child occupies the first parent's block. Persist a different
			// parent's lock first so a crash cannot save an unjournaled child.
			if (second_static_block != block_pos) {
				auto second_block =
						m_env.getMap().getBlock(second_static_block, false, true);
				if (!second_block || !saveMobMapBlock(second_block.get())) {
					queueMobBirthReplay(block_pos);
					if (second_block)
						queueMobBirthReplay(second_static_block);
					child->markForRemoval();
					fail("birth_parent_lock_checkpoint_failed");
					continue;
				}
			}
			child->syncStaticState();
			FmMobBirthJournalEntry journal_entry;
			journal_entry.birth_id = request.birth_id;
			journal_entry.phase = FmMobBirthJournalEntry::Phase::Prepared;
			journal_entry.parent_count = request.parent_count;
			journal_entry.species = request.species;
			journal_entry.parent_guids = request.parent_guids;
			journal_entry.parent_blocks = {{first_static_block, second_static_block}};
			journal_entry.parent_birth_counts = {
					{first.getBirthCount(), second.getBirthCount()}};
			journal_entry.definition_hash =
					fm_mob_birth_definition_hash(first, second, request.parent_count);
			journal_entry.child_block = block_pos;
			journal_entry.child_position = child->getBasePosition();
			journal_entry.child_guid = child->getGUID();
			child->getStaticData(&journal_entry.child_static_data);
			if (!fm_mob_birth_journal::valid(journal_entry) ||
					!updateBirthJournal(block.get(), &journal_entry)) {
				queueMobBirthReplay(block_pos);
				if (second_static_block != block_pos)
					queueMobBirthReplay(second_static_block);
				child->markForRemoval();
				fail("birth_journal_checkpoint_failed");
				continue;
			}
			if (!saveMobMapBlock(block.get())) {
				queueMobBirthReplay(block_pos);
				if (second_static_block != block_pos)
					queueMobBirthReplay(second_static_block);
				errorstream << "[fm_mob] event=birth_journal_checkpoint_pending species="
							<< request.species << " birth_id=" << request.birth_id
							<< " block=" << block_pos << std::endl;
				continue;
			}
		}
		if (!first.commitBirth(second, request.birth_id)) {
			if (persistent_parents) {
				// Once the prepared intent is durable, this transaction cannot be
				// rolled back by deleting the journal: the saved child may already
				// be authoritative. Finish it through the receipt-based replay path.
				replayMobBirths(block.get());
				if (!first.hasBirthReceipt(request.birth_id) ||
						(request.parent_count == 2 &&
								!second.hasBirthReceipt(request.birth_id))) {
					errorstream << "[fm_mob] event=birth_replay_pending species="
								<< request.species << " birth_id=" << request.birth_id
								<< " block=" << block_pos << std::endl;
					continue;
				}
			} else {
				child->markForRemoval();
				fail("parent_policy_changed");
				continue;
			}
		}
		if (persistent_parents) {
			first.syncStaticState();
			if (request.parent_count == 2)
				second.syncStaticState();
			child->syncStaticState();
			std::vector<std::shared_ptr<MapBlock>> checkpoint_blocks;
			bool checkpoint_ready = true;
			for (const v3bpos_t &position :
					{first_static_block, second_static_block, block_pos}) {
				auto participant = m_env.getMap().getBlock(position, false, true);
				if (!participant) {
					checkpoint_ready = false;
					break;
				}
				if (std::none_of(checkpoint_blocks.begin(), checkpoint_blocks.end(),
							[&](const auto &existing) {
								return existing->getPos() == position;
							}))
					checkpoint_blocks.push_back(std::move(participant));
			}
			bool checkpoint_saved = checkpoint_ready;
			for (const auto &participant : checkpoint_blocks) {
				if (!saveMobMapBlock(participant.get())) {
					checkpoint_saved = false;
					break;
				}
			}
			bool journal_cleared = false;
			if (!checkpoint_saved) {
				queueMobBirthReplay(block_pos);
				errorstream << "[fm_mob] event=birth_checkpoint_failed species="
							<< request.species << " birth_id=" << request.birth_id
							<< " child_block=" << block_pos << std::endl;
			} else {
				const std::string prepared_journal_data = block->getStoredStaticData();
				journal_cleared =
						updateBirthJournal(block.get(), nullptr, request.birth_id);
				if (journal_cleared) {
					if (!saveMobMapBlock(block.get())) {
						journal_cleared = false;
						// Restore the prepared intent in memory so the retry can replay it.
						block->setStoredStaticData(prepared_journal_data);
						queueMobBirthReplay(block_pos);
						errorstream
								<< "[fm_mob] event=birth_journal_clear_failed species="
								<< request.species << " birth_id=" << request.birth_id
								<< " block=" << block_pos << std::endl;
					}
				} else {
					queueMobBirthReplay(block_pos);
				}
			}
			// Clearing the intent makes its parent locks stale. Reconcile them now;
			// unavailable blocks are revisited by the bounded replay queue.
			FmMobBirthJournal remaining_births;
			if (fm_mob_birth_journal::decode(
						block->getStoredStaticData(), &remaining_births) &&
					journal_cleared &&
					std::none_of(remaining_births.entries.begin(),
							remaining_births.entries.end(), [&](const auto &entry) {
								return entry.birth_id == request.birth_id;
							})) {
				for (const v3bpos_t &parent_block_pos :
						{first_static_block, second_static_block}) {
					auto parent_block =
							m_env.getMap().getBlock(parent_block_pos, false, true);
					if (parent_block)
						reconcileMobBirthDeferrals(parent_block.get());
					else
						queueMobBirthReplay(parent_block_pos);
				}
			}
		} else {
			block->raiseModified(MOD_STATE_WRITE_NEEDED, MOD_REASON_STATIC_DATA_CHANGED);
		}
		if (tracestream &&
				(first.isLogSelected(FmMobTraceFamily::Reproduction) ||
						second.isLogSelected(FmMobTraceFamily::Reproduction) ||
						child->isLogSelected(FmMobTraceFamily::Reproduction))) {
			tracestream << "[fm_mob] event=birth reason=committed species="
						<< request.species << " parent_a=" << first.getGUID()
						<< " parent_b=" << second.getGUID()
						<< " child=" << child->getGUID() << " id=" << child_id
						<< " parent_model_a=" << first.getBrainModelId()
						<< " parent_model_b=" << second.getBrainModelId()
						<< " child_model=" << child->getBrainModelId()
						<< " birth_id=" << request.birth_id
						<< " brain_mutation_applied=" << request.brain_mutation.applied;
			if (request.brain_mutation.applied)
				tracestream << " brain_mutation_index=" << request.brain_mutation.index
							<< " brain_mutation_delta=" << request.brain_mutation.delta;
			tracestream << " pos_nodes=" << child->getBasePosition().X / BS << ","
						<< child->getBasePosition().Y / BS << ","
						<< child->getBasePosition().Z / BS << std::endl;
		}
	}
}
