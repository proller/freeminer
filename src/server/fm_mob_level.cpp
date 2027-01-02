// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_level.h"

#include <algorithm>
#include <cmath>

namespace
{

u64 mix64(u64 value)
{
	value += 0x9e3779b97f4a7c15ULL;
	value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
	value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
	return value ^ (value >> 31);
}

u64 hashSpecies(const std::string &species)
{
	u64 hash = 14695981039346656037ULL;
	for (unsigned char value : species) {
		hash ^= value;
		hash *= 1099511628211ULL;
	}
	return hash;
}

s64 floorDiv(s64 value, s64 divisor)
{
	s64 quotient = value / divisor;
	if (value % divisor < 0)
		--quotient;
	return quotient;
}

double lattice(u64 seed, s64 x, s64 z)
{
	const u64 bits = mix64(seed ^ mix64(static_cast<u64>(x)) ^
						   mix64(static_cast<u64>(z) + 0xd1b54a32d192ed03ULL));
	return static_cast<double>(bits >> 11) * (1.0 / 9007199254740992.0);
}

double smooth(double value)
{
	return value * value * (3.0 - 2.0 * value);
}

double sampleOctave(u64 seed, s64 x, s64 z, s64 spread)
{
	const s64 cell_x = floorDiv(x, spread);
	const s64 cell_z = floorDiv(z, spread);
	const double local_x = static_cast<double>(x - cell_x * spread) / spread;
	const double local_z = static_cast<double>(z - cell_z * spread) / spread;
	const double tx = smooth(local_x);
	const double tz = smooth(local_z);
	const double a = lattice(seed, cell_x, cell_z);
	const double b = lattice(seed, cell_x + 1, cell_z);
	const double c = lattice(seed, cell_x, cell_z + 1);
	const double d = lattice(seed, cell_x + 1, cell_z + 1);
	const double north = a + (b - a) * tx;
	const double south = c + (d - c) * tx;
	return north + (south - north) * tz;
}

}

float fm_mob_sample_level_field(u64 world_seed, const std::string &species,
		const FmMobDefinition &definition, v3pos_t position)
{
	const s64 base_spread = std::max(1, definition.spawn_level_spread);
	const unsigned int octaves = std::clamp(definition.spawn_level_octaves, 1, 8);
	const double persistence =
			std::clamp<double>(definition.spawn_level_persistence, 0.0, 1.0);
	const u64 base_seed =
			mix64(world_seed ^ hashSpecies(species) ^ definition.spawn_level_salt);
	double sum = 0.0;
	double amplitude = 1.0;
	double amplitude_sum = 0.0;
	for (unsigned int octave = 0; octave < octaves; ++octave) {
		const s64 spread = std::max<s64>(1, base_spread >> octave);
		sum += sampleOctave(mix64(base_seed + octave), position.X, position.Z, spread) *
			   amplitude;
		amplitude_sum += amplitude;
		amplitude *= persistence;
	}
	if (amplitude_sum <= 0.0)
		return 0.0f;
	return static_cast<float>(std::clamp(sum / amplitude_sum, 0.0, 1.0));
}

u16 fm_mob_sample_level(u64 world_seed, const std::string &species,
		const FmMobDefinition &definition, v3pos_t position)
{
	const int min_level = std::clamp(definition.spawn_min_level, 0, 65535);
	const int max_level = std::clamp(definition.spawn_max_level, min_level, 65535);
	const double field =
			fm_mob_sample_level_field(world_seed, species, definition, position);
	const unsigned int count = static_cast<unsigned int>(max_level - min_level + 1);
	const unsigned int offset =
			std::min(static_cast<unsigned int>(field * count), count - 1);
	return static_cast<u16>(min_level + offset);
}
