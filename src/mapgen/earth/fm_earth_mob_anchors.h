// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "irrlichttypes.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace fm_earth_mobs
{

inline constexpr std::int64_t MOB_ANCHOR_POSITION_LIMIT = 300000;

enum class AnchorKind : std::uint8_t
{
	Street = 1,
	Frontage = 2,
	Park = 3,
	Farmhouse = 4,
	Pasture = 5,
	FoodVenue = 6,
	Workplace = 7,
	Wetland = 8,
	Coast = 9
};

enum class WorkplaceKind : std::uint8_t
{
	None = 0,
	Office = 1,
	Retail = 2,
	Education = 3,
	Healthcare = 4,
	Food = 5,
	Civic = 6,
	Market = 7,
	Transit = 8,
	Farm = 9
};

// Feature IDs are serialized as decimal strings so Lua numbers cannot lose
// precision for OSM's 64-bit identifiers. Positions remain node coordinates.
struct Anchor
{
	AnchorKind kind;
	char source_type; // n, w, r, or f for a locally generated fallback
	std::uint64_t source_id;
	v3pos_t position;
	double latitude = std::numeric_limits<double>::quiet_NaN();
	double longitude = std::numeric_limits<double>::quiet_NaN();
	std::string opening_hours;
	std::string route_id;
	WorkplaceKind workplace_kind = WorkplaceKind::None;
	std::vector<std::uint64_t> connected_route_ids;
	int route_layer = 0;
	std::uint64_t source_node_id = 0;
};

inline std::string quoteLuaString(const std::string &value)
{
	std::string quoted = "\"";
	for (unsigned char c : value) {
		if (c == '\\' || c == '"') {
			quoted += '\\';
			quoted += static_cast<char>(c);
		} else if (c >= 32 && c < 127) {
			quoted += static_cast<char>(c);
		} else {
			quoted += "?";
		}
	}
	quoted += '"';
	return quoted;
}

// Assign the source column to the chunk containing the nominal terrain-level
// standing node. This choice is independent of vertical generation order.
inline bool ownsTerrainAnchor(pos_t min_y, pos_t max_y, std::int64_t terrain_y)
{
	const std::int64_t standing_y = terrain_y + 1;
	return standing_y >= min_y && standing_y <= max_y;
}

// OSM layer separates pedestrian ways that share a node but pass on different
// bridge decks or through tunnels. Bridge and tunnel tags supply the usual
// implicit level only when an explicit, valid layer is absent.
inline int pedestrianRouteLayer(std::string_view layer, bool bridge, bool tunnel)
{
	if (!layer.empty()) {
		int parsed = 0;
		const auto result =
				std::from_chars(layer.data(), layer.data() + layer.size(), parsed);
		if (result.ec == std::errc{} && result.ptr == layer.data() + layer.size() &&
				parsed >= -5 && parsed <= 5)
			return parsed;
	}
	if (bridge != tunnel)
		return bridge ? 1 : -1;
	return 0;
}

inline std::string serializeAnchors(const std::vector<Anchor> &anchors)
{
	std::string data = "return {version=5,anchors={";
	for (const auto &a : anchors) {
		if (a.source_type != 'n' && a.source_type != 'w' && a.source_type != 'r' &&
				a.source_type != 'f')
			continue;
		const auto kind = static_cast<unsigned int>(a.kind);
		if (kind < 1 || kind > 9)
			continue;
		data += "{kind=" + std::to_string(kind) + ",source_type='" + a.source_type +
				"',source_id='" + std::to_string(a.source_id) +
				"',pos={x=" + std::to_string(a.position.X) +
				",y=" + std::to_string(a.position.Y) +
				",z=" + std::to_string(a.position.Z) + "}";
		if (std::isfinite(a.latitude) && a.latitude >= -90.0 && a.latitude <= 90.0 &&
				std::isfinite(a.longitude) && a.longitude >= -180.0 &&
				a.longitude <= 180.0)
			data += ",latitude=" + std::to_string(a.latitude) +
					",longitude=" + std::to_string(a.longitude);
		if ((a.kind == AnchorKind::Park || a.kind == AnchorKind::FoodVenue ||
					a.kind == AnchorKind::Workplace) &&
				!a.opening_hours.empty() && a.opening_hours.size() <= 128)
			data += ",opening_hours=" + quoteLuaString(a.opening_hours);
		if (!a.route_id.empty() && a.route_id.size() <= 20)
			data += ",route_id=" + quoteLuaString(a.route_id);
		if (a.kind == AnchorKind::Street)
			data += ",route_layer=" + std::to_string(a.route_layer);
		if (a.kind == AnchorKind::Street && !a.connected_route_ids.empty()) {
			data += ",connected_routes={";
			const auto count = std::min<std::size_t>(a.connected_route_ids.size(), 8);
			for (std::size_t i = 0; i < count; ++i)
				data += quoteLuaString(std::to_string(a.connected_route_ids[i])) + ",";
			data += "}";
		}
		if (a.kind == AnchorKind::Street && a.source_node_id != 0)
			data += ",source_node_id=" + quoteLuaString(std::to_string(a.source_node_id));
		if (a.kind == AnchorKind::Workplace && a.workplace_kind != WorkplaceKind::None)
			data += ",workplace_kind=" +
					std::to_string(static_cast<unsigned int>(a.workplace_kind));
		data += "},";
	}
	data += "}}";
	return data;
}

} // namespace fm_earth_mobs
