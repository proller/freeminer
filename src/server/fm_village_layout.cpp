// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fm_village_layout.h"

#include <algorithm>
#include <array>
#include <utility>

namespace fm_village_layout
{
namespace
{

bool valid_local(const v3pos_t &pos)
{
	return pos.X >= -LOCAL_LIMIT && pos.X <= LOCAL_LIMIT && pos.Y >= -LOCAL_LIMIT &&
		   pos.Y <= LOCAL_LIMIT && pos.Z >= -LOCAL_LIMIT && pos.Z <= LOCAL_LIMIT;
}

bool valid_rotation(int rotation)
{
	return rotation == 0 || rotation == 90 || rotation == 180 || rotation == 270;
}

v3pos_t rotate(const v3pos_t &pos, int rotation)
{
	switch (rotation) {
	case 90:
		return {static_cast<pos_t>(-pos.Z), pos.Y, pos.X};
	case 180:
		return {static_cast<pos_t>(-pos.X), pos.Y, static_cast<pos_t>(-pos.Z)};
	case 270:
		return {pos.Z, pos.Y, static_cast<pos_t>(-pos.X)};
	default:
		return pos;
	}
}

void include(const v3pos_t &pos, LayoutBounds &bounds, bool first)
{
	if (first) {
		bounds = {pos.X, pos.Y, pos.Z, pos.X, pos.Y, pos.Z};
		return;
	}
	bounds.min_x = std::min(bounds.min_x, pos.X);
	bounds.min_y = std::min(bounds.min_y, pos.Y);
	bounds.min_z = std::min(bounds.min_z, pos.Z);
	bounds.max_x = std::max(bounds.max_x, pos.X);
	bounds.max_y = std::max(bounds.max_y, pos.Y);
	bounds.max_z = std::max(bounds.max_z, pos.Z);
}

struct CompiledRotation
{
	int rotation = 0;
	LayoutBounds bounds;
	std::vector<v3pos_t> floor;
	v3pos_t entrance;
};

struct CompiledVariant
{
	std::string id;
	std::vector<CompiledRotation> rotations;
};

bool valid_variant_id(const std::string &id)
{
	if (id.empty() || id.size() > MAX_VARIANT_ID_BYTES)
		return false;
	for (const unsigned char c : id) {
		const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
		const bool digit = c >= '0' && c <= '9';
		if (!letter && !digit && c != '_' && c != '-')
			return false;
	}
	return true;
}

std::optional<std::vector<LayoutCandidate>> compile_variants(
		const LayoutVariantsInput &input, bool require_ids)
{
	if (input.origins.empty() || input.origins.size() > MAX_ORIGINS ||
			input.variants.empty() || input.variants.size() > MAX_VARIANTS ||
			input.rotations.empty() || input.rotations.size() > MAX_ROTATIONS)
		return std::nullopt;

	const std::size_t candidate_count =
			input.origins.size() * input.variants.size() * input.rotations.size();
	if (candidate_count > MAX_CANDIDATES)
		return std::nullopt;

	std::array<bool, 4> seen_rotations{};
	for (const int rotation : input.rotations) {
		if (!valid_rotation(rotation))
			return std::nullopt;
		const std::size_t index = static_cast<std::size_t>(rotation / 90);
		if (seen_rotations[index])
			return std::nullopt;
		seen_rotations[index] = true;
	}
	for (std::size_t i = 0; i < input.variants.size(); ++i) {
		const auto &variant = input.variants[i];
		if ((require_ids && !valid_variant_id(variant.id)) || variant.positions.empty() ||
				variant.positions.size() > MAX_POSITIONS ||
				!valid_local(variant.entrance))
			return std::nullopt;
		for (std::size_t j = 0; j < i; ++j)
			if (variant.id == input.variants[j].id)
				return std::nullopt;
		for (const auto &pos : variant.positions)
			if (!valid_local(pos))
				return std::nullopt;
	}

	std::vector<CompiledVariant> geometry;
	geometry.reserve(input.variants.size());
	for (const auto &variant : input.variants) {
		CompiledVariant compiled_variant;
		compiled_variant.id = variant.id;
		compiled_variant.rotations.reserve(input.rotations.size());
		for (const int rotation : input.rotations) {
			CompiledRotation compiled;
			compiled.rotation = rotation;
			compiled.entrance = rotate(variant.entrance, rotation);
			bool first = true;
			for (const auto &pos : variant.positions) {
				const v3pos_t rotated = rotate(pos, rotation);
				include(rotated, compiled.bounds, first);
				first = false;
				if (rotated.Y == 0)
					compiled.floor.push_back(rotated);
			}
			std::sort(compiled.floor.begin(), compiled.floor.end(),
					[](const v3pos_t &a, const v3pos_t &b) {
						if (a.X != b.X)
							return a.X < b.X;
						if (a.Z != b.Z)
							return a.Z < b.Z;
						return a.Y < b.Y;
					});
			compiled.floor.erase(
					std::unique(compiled.floor.begin(), compiled.floor.end()),
					compiled.floor.end());
			compiled_variant.rotations.push_back(std::move(compiled));
		}
		geometry.push_back(std::move(compiled_variant));
	}

	std::vector<LayoutCandidate> candidates;
	candidates.reserve(candidate_count);
	for (std::size_t i = 0; i < input.origins.size(); ++i) {
		for (const auto &variant : geometry) {
			for (const auto &compiled : variant.rotations) {
				candidates.push_back({input.origins[i], static_cast<std::uint32_t>(i + 1),
						compiled.rotation, compiled.bounds, compiled.floor,
						compiled.entrance, variant.id});
			}
		}
	}
	return candidates;
}

} // namespace

std::optional<std::vector<LayoutCandidate>> compile_layout(const LayoutInput &input)
{
	LayoutVariantsInput variants;
	variants.origins = input.origins;
	variants.variants.push_back({"", input.positions, input.entrance});
	variants.rotations = input.rotations;
	return compile_variants(variants, false);
}

std::optional<std::vector<LayoutCandidate>> compile_layout_variants(
		const LayoutVariantsInput &input)
{
	return compile_variants(input, true);
}

} // namespace fm_village_layout
