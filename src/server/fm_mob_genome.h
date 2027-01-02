// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "noise.h"

enum class FmMobGenomeTrait : std::uint8_t
{
	Size,
	Speed,
	Metabolism,
	ThermalTolerance,
	Caution,
	HerdRange,
	Count,
};

constexpr std::size_t FM_MOB_GENOME_TRAIT_COUNT =
		static_cast<std::size_t>(FmMobGenomeTrait::Count);
constexpr std::uint8_t FM_MOB_GENOME_SCHEMA = 3;

struct FmMobGenomeTraitDefinition
{
	bool enabled = false;
	std::int16_t minimum = 0;
	std::int16_t maximum = 0;
	std::int16_t founder_minimum = 0;
	std::int16_t founder_maximum = 0;
	std::uint16_t mutation_chance = 0;
	std::int16_t mutation_step_minimum = 1;
	std::int16_t mutation_step_maximum = 1;
};

struct FmMobGenomeDefinition
{
	std::array<FmMobGenomeTraitDefinition, FM_MOB_GENOME_TRAIT_COUNT> traits{};

	bool enabled() const
	{
		return std::any_of(traits.begin(), traits.end(),
				[](const auto &trait) { return trait.enabled; });
	}
};

struct FmMobGenome
{
	std::uint8_t schema = FM_MOB_GENOME_SCHEMA;
	bool present = false;
	std::array<std::array<std::int16_t, 2>, FM_MOB_GENOME_TRAIT_COUNT> alleles{};
};

namespace fm_mob_genome
{

inline std::uint64_t mix(std::uint64_t value)
{
	value += 0x9e3779b97f4a7c15ULL;
	value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
	value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
	return value ^ (value >> 31);
}

inline std::uint64_t hashString(const std::string &value)
{
	std::uint64_t hash = 1469598103934665603ULL;
	for (unsigned char byte : value) {
		hash ^= byte;
		hash *= 1099511628211ULL;
	}
	return hash;
}

inline std::int16_t clampAllele(
		const FmMobGenomeTraitDefinition &rule, std::int32_t value)
{
	return static_cast<std::int16_t>(
			std::clamp<std::int32_t>(value, rule.minimum, rule.maximum));
}

inline void mutateAllele(
		const FmMobGenomeTraitDefinition &rule, PcgRandom &random, std::int16_t &allele)
{
	if (!rule.mutation_chance || random.range(1000U) >= rule.mutation_chance)
		return;
	const std::int32_t step =
			random.range(rule.mutation_step_minimum, rule.mutation_step_maximum);
	const std::int32_t direction = random.range(2U) == 0 ? -1 : 1;
	allele = clampAllele(rule, static_cast<std::int32_t>(allele) + direction * step);
}

inline bool founder(const FmMobGenomeDefinition &definition, std::uint64_t world_seed,
		const std::string &identity, FmMobGenome *result)
{
	if (!result || !definition.enabled())
		return false;
	result->schema = FM_MOB_GENOME_SCHEMA;
	result->present = true;
	const std::uint64_t base =
			mix(world_seed ^ hashString(identity) ^ 0x47454e4f4d453031ULL);
	for (std::size_t i = 0; i < FM_MOB_GENOME_TRAIT_COUNT; ++i) {
		const auto &rule = definition.traits[i];
		if (!rule.enabled) {
			result->alleles[i] = {{0, 0}};
			continue;
		}
		PcgRandom random(mix(base ^ i), mix(base + i + 1));
		for (auto &allele : result->alleles[i])
			allele = static_cast<std::int16_t>(
					random.range(rule.founder_minimum, rule.founder_maximum));
	}
	return true;
}

inline bool inherit(const FmMobGenomeDefinition &definition, const FmMobGenome &first,
		const FmMobGenome &second, std::uint64_t world_seed, std::uint64_t birth_id,
		const std::string &first_identity, const std::string &second_identity,
		FmMobGenome *result)
{
	if (!result || !definition.enabled() || !birth_id)
		return false;
	std::string low_identity = first_identity;
	std::string high_identity = second_identity;
	const FmMobGenome *low_parent = &first;
	const FmMobGenome *high_parent = &second;
	if (high_identity < low_identity) {
		std::swap(low_identity, high_identity);
		std::swap(low_parent, high_parent);
	}
	const std::uint64_t seed = mix(world_seed ^ birth_id ^ hashString(low_identity) ^
								   hashString(high_identity) ^ 0x47454e4f4d453031ULL);
	PcgRandom random(seed, mix(seed ^ 0x445241574f524445ULL));
	result->schema = FM_MOB_GENOME_SCHEMA;
	result->present = true;
	static constexpr std::array<std::int16_t, 2> neutral{{0, 0}};
	for (std::size_t i = 0; i < FM_MOB_GENOME_TRAIT_COUNT; ++i) {
		const auto &rule = definition.traits[i];
		if (!rule.enabled) {
			result->alleles[i] = {{0, 0}};
			continue;
		}
		const auto &a = low_parent->present ? low_parent->alleles[i] : neutral;
		const auto &b = high_parent->present ? high_parent->alleles[i] : neutral;
		for (std::size_t copy = 0; copy < 2; ++copy) {
			const auto &parent = copy == 0 ? a : b;
			std::int16_t allele = clampAllele(rule, parent[random.range(2U)]);
			mutateAllele(rule, random, allele);
			result->alleles[i][copy] = allele;
		}
	}
	return true;
}

inline bool divide(const FmMobGenomeDefinition &definition, const FmMobGenome &parent,
		std::uint64_t world_seed, std::uint64_t birth_id,
		const std::string &parent_identity, FmMobGenome *result)
{
	if (!result || !definition.enabled() || !birth_id || parent_identity.empty())
		return false;
	const std::uint64_t seed = mix(
			world_seed ^ birth_id ^ hashString(parent_identity) ^ 0x4449564944453031ULL);
	PcgRandom random(seed, mix(seed ^ 0x445241574f524445ULL));
	result->schema = FM_MOB_GENOME_SCHEMA;
	result->present = true;
	static constexpr std::array<std::int16_t, 2> neutral{{0, 0}};
	for (std::size_t i = 0; i < FM_MOB_GENOME_TRAIT_COUNT; ++i) {
		const auto &rule = definition.traits[i];
		if (!rule.enabled) {
			result->alleles[i] = {{0, 0}};
			continue;
		}
		const auto &alleles = parent.present ? parent.alleles[i] : neutral;
		for (std::size_t copy = 0; copy < 2; ++copy) {
			std::int16_t allele = clampAllele(rule, alleles[copy]);
			mutateAllele(rule, random, allele);
			result->alleles[i][copy] = allele;
		}
	}
	return true;
}

inline std::int16_t expression(const FmMobGenome &genome, FmMobGenomeTrait trait)
{
	if (!genome.present || genome.schema != FM_MOB_GENOME_SCHEMA)
		return 0;
	const auto &alleles = genome.alleles[static_cast<std::size_t>(trait)];
	const std::int32_t sum = static_cast<std::int32_t>(alleles[0]) + alleles[1];
	return static_cast<std::int16_t>(sum >= 0 ? (sum + 1) / 2 : (sum - 1) / 2);
}

inline float multiplier(const FmMobGenome &genome, FmMobGenomeTrait trait)
{
	return std::clamp(1.0f + expression(genome, trait) / 1000.0f, 0.1f, 2.0f);
}

inline bool valid(const FmMobGenome &genome)
{
	if (!genome.present || genome.schema != FM_MOB_GENOME_SCHEMA)
		return false;
	for (const auto &trait : genome.alleles)
		for (std::int16_t allele : trait)
			if (allele < -1000 || allele > 1000)
				return false;
	return true;
}

inline bool normalize(const FmMobGenomeDefinition &definition, FmMobGenome *genome)
{
	if (!genome || !valid(*genome))
		return false;
	for (std::size_t i = 0; i < FM_MOB_GENOME_TRAIT_COUNT; ++i) {
		if (!definition.traits[i].enabled)
			continue;
		for (auto &allele : genome->alleles[i])
			allele = clampAllele(definition.traits[i], allele);
	}
	return true;
}

} // namespace fm_mob_genome
