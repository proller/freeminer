// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fm_earth_far_osm_shape.h"
#include <numeric>

namespace earth_far_osm
{
struct FeatureBounds
{
	double min_x, min_z, max_x, max_z;

	bool intersects(const FeatureBounds &other) const
	{
		return max_x >= other.min_x && min_x <= other.max_x && max_z >= other.min_z &&
			   min_z <= other.max_z;
	}

	void include(const FeatureBounds &other)
	{
		min_x = std::min(min_x, other.min_x);
		min_z = std::min(min_z, other.min_z);
		max_x = std::max(max_x, other.max_x);
		max_z = std::max(max_z, other.max_z);
	}
};

inline FeatureBounds featureBounds(const Footprint &feature)
{
	return {double(feature.min_x), double(feature.min_z), double(feature.max_x),
			double(feature.max_z)};
}

inline FeatureBounds featureBounds(const Road &feature)
{
	return {feature.min_x - double(feature.half_width),
			feature.min_z - double(feature.half_width),
			feature.max_x + double(feature.half_width),
			feature.max_z + double(feature.half_width)};
}

inline FeatureBounds featureBounds(const LandArea &feature)
{
	return featureBounds(feature.ring);
}

inline FeatureBounds featureBounds(const Lamp &feature)
{
	return {double(feature.x), double(feature.z), double(feature.x), double(feature.z)};
}

// Each immutable tile level has a bounding-volume hierarchy for each feature
// kind. Query results retain source order (especially land-cover precedence).
// Large polygons need only one entry, even when they cross many far blocks.
template <typename Feature>
class FeatureIndex
{
public:
	explicit FeatureIndex(const std::vector<Feature> &features) : m_order(features.size())
	{
		std::iota(m_order.begin(), m_order.end(), std::size_t{0});
		if (!features.empty())
			build(features, 0, m_order.size());
	}

	std::vector<Feature> select(
			const std::vector<Feature> &features, const FeatureBounds &bounds) const
	{
		std::vector<std::size_t> matches;
		if (!m_nodes.empty())
			query(features, 0, bounds, matches);
		std::sort(matches.begin(), matches.end());
		std::vector<Feature> result;
		result.reserve(matches.size());
		for (const auto index : matches)
			result.push_back(features[index]);
		return result;
	}

private:
	struct Node
	{
		FeatureBounds bounds;
		std::size_t first, end;
		std::size_t left{}, right{};
	};

	std::size_t build(
			const std::vector<Feature> &features, std::size_t first, std::size_t end)
	{
		auto bounds = featureBounds(features[m_order[first]]);
		for (auto i = first + 1; i < end; ++i)
			bounds.include(featureBounds(features[m_order[i]]));
		const auto node = m_nodes.size();
		m_nodes.push_back({bounds, first, end});
		if (end - first <= 16)
			return node;

		const bool split_x = bounds.max_x - bounds.min_x >= bounds.max_z - bounds.min_z;
		const auto center = [&](std::size_t index) {
			const auto box = featureBounds(features[index]);
			return split_x ? box.min_x + box.max_x : box.min_z + box.max_z;
		};
		const auto middle = first + (end - first) / 2;
		std::nth_element(m_order.begin() + first, m_order.begin() + middle,
				m_order.begin() + end,
				[&](auto a, auto b) { return center(a) < center(b); });
		const auto left = build(features, first, middle);
		const auto right = build(features, middle, end);
		m_nodes[node].left = left;
		m_nodes[node].right = right;
		return node;
	}

	void query(const std::vector<Feature> &features, std::size_t index,
			const FeatureBounds &bounds, std::vector<std::size_t> &matches) const
	{
		const auto &node = m_nodes[index];
		if (!node.bounds.intersects(bounds))
			return;
		if (node.left) {
			query(features, node.left, bounds, matches);
			query(features, node.right, bounds, matches);
			return;
		}
		for (auto i = node.first; i < node.end; ++i)
			if (featureBounds(features[m_order[i]]).intersects(bounds))
				matches.push_back(m_order[i]);
	}

	std::vector<std::size_t> m_order;
	std::vector<Node> m_nodes;
};

struct IndexedTile
{
	explicit IndexedTile(Tile &&source) :
			tile(std::move(source)), footprints(tile.footprints), roads(tile.roads),
			paved_areas(tile.paved_areas), water_areas(tile.water_areas),
			land_areas(tile.land_areas), lamps(tile.lamps)
	{
	}

	Tile tile;
	FeatureIndex<Footprint> footprints;
	FeatureIndex<Road> roads;
	FeatureIndex<Footprint> paved_areas;
	FeatureIndex<Footprint> water_areas;
	FeatureIndex<LandArea> land_areas;
	FeatureIndex<Lamp> lamps;
};
} // namespace earth_far_osm
