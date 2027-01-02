// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "irr_v3d.h"

namespace fm_earth_venue
{

// Bounded normalized venue anchors. Positions use the project node envelope
// so bindings and callers follow the active 16/32-bit world configuration.
inline constexpr std::size_t max_entries = 64;
inline constexpr int max_kind = 32;
inline constexpr int max_radius = 4096;
inline constexpr std::size_t max_route_id_length = 128;
inline constexpr std::size_t max_connected_routes = 64;
inline constexpr std::size_t max_opening_hours_length = 256;
inline constexpr std::size_t max_component_routes = 2048;
inline constexpr int max_day = 1000000;

struct Anchor
{
	int kind = 0;
	v3pos_t pos;
	std::string route_id;
	std::vector<std::string> connected_routes;
	std::string opening_hours;
};

struct Query
{
	int kind = 0;
	v3pos_t center;
	int radius = 0;
	bool has_component = false;
	std::vector<std::string> component;
	bool check_open = false;
	int day = 0;
	double timeofday = 0.0;
	int weekday_origin = 0;
};

// Normalized pure filter. Returns 1-based entry indices in input order, or
// nullopt with a stable error name when the normalized input is invalid.
std::optional<std::vector<std::size_t>> filter(const std::vector<Anchor> &anchors,
		const Query &query, std::string *error = nullptr);

} // namespace fm_earth_venue
