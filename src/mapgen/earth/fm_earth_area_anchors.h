// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>

namespace fm_earth_mobs
{

template <typename Nodes>
std::optional<std::pair<double, double>> areaCentroid(const Nodes &nodes)
{
	if (nodes.size() < 4 || nodes.front().x != nodes.back().x ||
			nodes.front().z != nodes.back().z)
		return std::nullopt;
	double twice_area = 0.0;
	double centroid_x = 0.0;
	double centroid_z = 0.0;
	for (std::size_t i = 0; i + 1 < nodes.size(); ++i) {
		const auto &a = nodes[i];
		const auto &b = nodes[i + 1];
		const double cross = double(a.x) * b.z - double(b.x) * a.z;
		twice_area += cross;
		centroid_x += (double(a.x) + b.x) * cross;
		centroid_z += (double(a.z) + b.z) * cross;
	}
	if (std::abs(twice_area) < 1.0)
		return std::nullopt;
	return std::pair{centroid_x / (3.0 * twice_area), centroid_z / (3.0 * twice_area)};
}

template <typename Nodes, typename X, typename Z>
bool areaContains(const Nodes &nodes, X px, Z pz)
{
	if (nodes.size() < 3)
		return false;
	bool inside = false;
	for (std::size_t i = 0, j = nodes.size() - 1; i < nodes.size(); j = i++) {
		const auto &a = nodes[i];
		const auto &b = nodes[j];
		const double x = px;
		const double z = pz;
		if ((double(a.z) > z) != (double(b.z) > z) &&
				x < (double(b.x - a.x) * (z - a.z) / double(b.z - a.z) + a.x))
			inside = !inside;
	}
	return inside;
}

} // namespace fm_earth_mobs
