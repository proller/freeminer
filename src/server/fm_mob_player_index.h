// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "irrlichttypes.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

// A small, immutable-after-build k-d tree for the connected-player snapshot.
// Native mobs ask for their nearest player once per tier refresh; building the
// index once per environment step avoids scanning every player for every mob.
class FmMobPlayerIndex
{
public:
	void rebuild(std::vector<v3opos_t> positions)
	{
		m_nodes.clear();
		m_nodes.reserve(positions.size());
		m_root = build(positions, 0, positions.size(), 0);
	}

	float nearestDistance(const v3opos_t &position) const
	{
		if (m_root < 0)
			return std::numeric_limits<float>::max();

		double best_distance_sq = std::numeric_limits<double>::infinity();
		search(m_root, position, best_distance_sq);
		return static_cast<float>(std::sqrt(best_distance_sq));
	}

private:
	struct Node
	{
		v3opos_t position;
		int left = -1;
		int right = -1;
		std::uint8_t axis = 0;
	};

	static double coordinate(const v3opos_t &position, std::uint8_t axis)
	{
		if (axis == 0)
			return position.X;
		if (axis == 1)
			return position.Y;
		return position.Z;
	}

	int build(std::vector<v3opos_t> &positions, std::size_t first, std::size_t last,
			std::uint8_t axis)
	{
		if (first >= last)
			return -1;

		const std::size_t middle = first + (last - first) / 2;
		std::nth_element(positions.begin() + first, positions.begin() + middle,
				positions.begin() + last, [axis](const v3opos_t &a, const v3opos_t &b) {
					for (std::uint8_t offset = 0; offset < 3; ++offset) {
						const std::uint8_t dimension = (axis + offset) % 3;
						const double left = coordinate(a, dimension);
						const double right = coordinate(b, dimension);
						if (left != right)
							return left < right;
					}
					return false;
				});

		const int index = static_cast<int>(m_nodes.size());
		m_nodes.push_back({positions[middle], -1, -1, axis});
		const std::uint8_t next_axis = (axis + 1) % 3;
		m_nodes[index].left = build(positions, first, middle, next_axis);
		m_nodes[index].right = build(positions, middle + 1, last, next_axis);
		return index;
	}

	void search(int index, const v3opos_t &position, double &best_distance_sq) const
	{
		if (index < 0)
			return;

		const Node &node = m_nodes[index];
		const double dx = static_cast<double>(position.X) - node.position.X;
		const double dy = static_cast<double>(position.Y) - node.position.Y;
		const double dz = static_cast<double>(position.Z) - node.position.Z;
		best_distance_sq = std::min(best_distance_sq, dx * dx + dy * dy + dz * dz);

		const double delta =
				coordinate(position, node.axis) - coordinate(node.position, node.axis);
		const int near = delta <= 0.0 ? node.left : node.right;
		const int far = delta <= 0.0 ? node.right : node.left;
		search(near, position, best_distance_sq);
		if (delta * delta <= best_distance_sq)
			search(far, position, best_distance_sq);
	}

	std::vector<Node> m_nodes;
	int m_root = -1;
};
