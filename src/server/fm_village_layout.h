// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "irr_v3d.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fm_village_layout
{

constexpr std::size_t MAX_ORIGINS = 24;
constexpr std::size_t MAX_POSITIONS = 64;
constexpr std::size_t MAX_ROTATIONS = 4;
constexpr std::size_t MAX_VARIANTS = 2;
constexpr std::size_t MAX_VARIANT_ID_BYTES = 64;
constexpr std::size_t MAX_CANDIDATES = 96;
constexpr pos_t LOCAL_LIMIT = 64;

struct LayoutBounds
{
	pos_t min_x = 0;
	pos_t min_y = 0;
	pos_t min_z = 0;
	pos_t max_x = 0;
	pos_t max_y = 0;
	pos_t max_z = 0;
};

struct LayoutInput
{
	std::vector<v3pos_t> origins;
	std::vector<v3pos_t> positions;
	v3pos_t entrance;
	std::vector<int> rotations = {0, 90, 180, 270};
};

struct LayoutVariant
{
	std::string id;
	std::vector<v3pos_t> positions;
	v3pos_t entrance;
};

struct LayoutVariantsInput
{
	std::vector<v3pos_t> origins;
	std::vector<LayoutVariant> variants;
	std::vector<int> rotations = {0, 90, 180, 270};
};

struct LayoutCandidate
{
	v3pos_t origin;
	std::uint32_t origin_index = 0;
	int rotation = 0;
	LayoutBounds bounds;
	std::vector<v3pos_t> floor;
	v3pos_t entrance;
	std::string variant_id;
};

// Compile advisory local geometry only. Bounds, floor offsets, and entrance stay
// relative to the template; origins are retained as metadata and never added.
// Duplicate steps remain inputs to bounds while floor offsets are deduplicated
// after rotation. Duplicate origins produce independent candidates with their
// original 1-based indices. Rotations must be valid and unique, preserving their
// supplied order within each origin. Empty rotations in LayoutInput are invalid;
// the Lua API supplies the default above only when its argument is omitted/nil.
std::optional<std::vector<LayoutCandidate>> compile_layout(const LayoutInput &input);

// Compile up to two independent geometry variants. Candidates are ordered by
// origin, then variant, then the supplied rotation order. Each variant/rotation
// pair is transformed once and reused for every origin. Variant IDs contain 1 to
// 64 ASCII letters, digits, underscores, or hyphens and must be unique.
std::optional<std::vector<LayoutCandidate>> compile_layout_variants(
		const LayoutVariantsInput &input);

} // namespace fm_village_layout
