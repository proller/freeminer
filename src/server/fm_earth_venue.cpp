// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_earth_venue.h"
#include "server/fm_village_brain.h"

#include <cmath>
#include <cstdint>
#include <set>
#include <string>

namespace
{
void set_error(std::string *error, const char *name)
{
	if (error)
		*error = name;
}

bool within_radius(const v3pos_t &pos, const v3pos_t &center, int radius,
		std::int64_t radius_squared)
{
	const std::int64_t dx =
			static_cast<std::int64_t>(pos.X) - static_cast<std::int64_t>(center.X);
	const std::int64_t dy =
			static_cast<std::int64_t>(pos.Y) - static_cast<std::int64_t>(center.Y);
	const std::int64_t dz =
			static_cast<std::int64_t>(pos.Z) - static_cast<std::int64_t>(center.Z);
	// A single axis beyond the radius already exceeds the squared bound, and
	// skipping it keeps the following squares inside int64 even at pos_t extrema.
	if (dx < -radius || dx > radius || dy < -radius || dy > radius || dz < -radius ||
			dz > radius)
		return false;
	return dx * dx + dy * dy + dz * dz <= radius_squared;
}
} // namespace

namespace fm_earth_venue
{

std::optional<std::vector<std::size_t>> filter(
		const std::vector<Anchor> &anchors, const Query &query, std::string *error)
{
	if (error)
		error->clear();
	if (anchors.size() > max_entries) {
		set_error(error, "too_many_entries");
		return std::nullopt;
	}
	if (query.kind < 0 || query.kind > max_kind) {
		set_error(error, "invalid_kind");
		return std::nullopt;
	}
	if (query.radius < 0 || query.radius > max_radius) {
		set_error(error, "invalid_radius");
		return std::nullopt;
	}
	if (query.day < 0 || query.day > max_day) {
		set_error(error, "invalid_day");
		return std::nullopt;
	}
	if (!std::isfinite(query.timeofday) || query.timeofday < 0.0 ||
			query.timeofday > 1.0) {
		set_error(error, "invalid_timeofday");
		return std::nullopt;
	}
	if (query.weekday_origin < 0 || query.weekday_origin > 6) {
		set_error(error, "invalid_weekday_origin");
		return std::nullopt;
	}

	std::set<std::string> component;
	if (query.has_component) {
		if (query.component.size() > max_component_routes) {
			set_error(error, "too_many_component_routes");
			return std::nullopt;
		}
		for (const std::string &route : query.component) {
			if (route.size() > max_route_id_length) {
				set_error(error, "component_route_too_long");
				return std::nullopt;
			}
			if (!component.insert(route).second) {
				set_error(error, "duplicate_component_route");
				return std::nullopt;
			}
		}
	}

	for (const Anchor &anchor : anchors) {
		if (anchor.kind < 0 || anchor.kind > max_kind) {
			set_error(error, "invalid_anchor_kind");
			return std::nullopt;
		}
		if (anchor.route_id.size() > max_route_id_length) {
			set_error(error, "route_id_too_long");
			return std::nullopt;
		}
		if (anchor.connected_routes.size() > max_connected_routes) {
			set_error(error, "too_many_connected_routes");
			return std::nullopt;
		}
		std::set<std::string> connected;
		for (const std::string &route : anchor.connected_routes) {
			if (route.size() > max_route_id_length) {
				set_error(error, "connected_route_too_long");
				return std::nullopt;
			}
			if (!connected.insert(route).second) {
				set_error(error, "duplicate_connected_route");
				return std::nullopt;
			}
		}
		if (anchor.opening_hours.size() > max_opening_hours_length) {
			set_error(error, "opening_hours_too_long");
			return std::nullopt;
		}
	}

	const std::int64_t radius_squared =
			static_cast<std::int64_t>(query.radius) * query.radius;
	const bool route_filter = query.has_component && !query.component.empty();
	std::vector<std::size_t> matches;
	for (std::size_t index = 0; index < anchors.size(); ++index) {
		const Anchor &anchor = anchors[index];
		if (anchor.kind != query.kind)
			continue;
		if (!within_radius(anchor.pos, query.center, query.radius, radius_squared))
			continue;
		if (route_filter) {
			bool connected_match = false;
			if (!anchor.route_id.empty() && component.count(anchor.route_id))
				connected_match = true;
			if (!connected_match) {
				for (const std::string &route : anchor.connected_routes) {
					if (component.count(route)) {
						connected_match = true;
						break;
					}
				}
			}
			if (!connected_match)
				continue;
		}
		if (query.check_open && !anchor.opening_hours.empty() &&
				!fm_village_brain::earth_citizen_venue_open(anchor.opening_hours,
						query.day, query.timeofday, query.weekday_origin))
			continue;
		matches.push_back(index + 1);
	}
	return matches;
}

} // namespace fm_earth_venue
