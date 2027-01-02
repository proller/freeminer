// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "activeobject.h"
#include "constants.h"
#include "server/serveractiveobject.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

// Per-environment-step active object snapshot for native-mob sensing.
// Balanced spatial queries return the nearest bounded candidate set without
// scanning the full active-object table for each mob.
class FmMobSpatialIndex
{
public:
	void clear()
	{
		m_build_entries.clear();
		m_nodes.clear();
		m_nearest.clear();
		m_root = -1;
	}

	void rebuild(const std::vector<ServerActiveObjectPtr> &objects)
	{
		m_build_entries.clear();
		m_build_entries.reserve(objects.size());
		for (const auto &object : objects) {
			if (!object || object->isGone() || !isPerceptionType(object->getType()))
				continue;
			const v3opos_t position = object->getBasePosition();
			if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
					!std::isfinite(position.Z))
				continue;
			m_build_entries.push_back(
					{object, position, object->getId(), object->getType()});
		}
		m_nodes.clear();
		m_nodes.reserve(m_build_entries.size());
		m_root = build(0, m_build_entries.size(), 0);
		m_build_entries.clear();
	}

	void getNearest(const v3opos_t &position, float radius, std::size_t limit,
			std::vector<ServerActiveObjectPtr> *result, bool native_mobs_only = false)
	{
		result->clear();
		m_nearest.clear();
		if (m_root < 0 || limit == 0 || !std::isfinite(position.X) ||
				!std::isfinite(position.Y) || !std::isfinite(position.Z) ||
				!std::isfinite(radius) || radius < 0.0f || radius > 128.0f * BS)
			return;

		const double radius_sq = static_cast<double>(radius) * radius;
		search(m_root, position, radius_sq, limit, native_mobs_only);
		std::sort(m_nearest.begin(), m_nearest.end(),
				[&](const Candidate &a, const Candidate &b) {
					if (a.first != b.first)
						return a.first < b.first;
					return m_nodes[a.second].entry.id < m_nodes[b.second].entry.id;
				});
		result->reserve(m_nearest.size());
		for (const Candidate &candidate : m_nearest) {
			if (auto object = m_nodes[candidate.second].entry.object.lock())
				result->push_back(std::move(object));
		}
	}

private:
	using Candidate = std::pair<double, std::size_t>;

	static bool isPerceptionType(ActiveObjectType type)
	{
		return type == ACTIVEOBJECT_TYPE_PLAYER || type == ACTIVEOBJECT_TYPE_FM_MOB ||
			   type == ACTIVEOBJECT_TYPE_LUAENTITY || type == ACTIVEOBJECT_TYPE_LUAITEM;
	}

	struct Entry
	{
		// This is a positional lookup cache, not an owner. Keeping Lua entity
		// instances alive here can delay their destruction past Lua teardown.
		std::weak_ptr<ServerActiveObject> object;
		v3opos_t position;
		u16 id = 0;
		ActiveObjectType type = ACTIVEOBJECT_TYPE_INVALID;
	};

	struct Node
	{
		Entry entry;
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

	int build(std::size_t first, std::size_t last, std::uint8_t axis)
	{
		if (first >= last)
			return -1;
		const std::size_t middle = first + (last - first) / 2;
		std::nth_element(m_build_entries.begin() + first,
				m_build_entries.begin() + middle, m_build_entries.begin() + last,
				[axis](const Entry &a, const Entry &b) {
					const double left = coordinate(a.position, axis);
					const double right = coordinate(b.position, axis);
					if (left != right)
						return left < right;
					return a.id < b.id;
				});

		const int index = static_cast<int>(m_nodes.size());
		m_nodes.push_back({m_build_entries[middle], -1, -1, axis});
		const std::uint8_t next_axis = (axis + 1) % 3;
		m_nodes[index].left = build(first, middle, next_axis);
		m_nodes[index].right = build(middle + 1, last, next_axis);
		return index;
	}

	void search(int index, const v3opos_t &position, double radius_sq, std::size_t limit,
			bool native_mobs_only)
	{
		if (index < 0)
			return;
		const Node &node = m_nodes[index];
		const double dx = static_cast<double>(position.X) - node.entry.position.X;
		const double dy = static_cast<double>(position.Y) - node.entry.position.Y;
		const double dz = static_cast<double>(position.Z) - node.entry.position.Z;
		const double distance_sq = dx * dx + dy * dy + dz * dz;
		if (distance_sq <= radius_sq &&
				(!native_mobs_only || node.entry.type == ACTIVEOBJECT_TYPE_FM_MOB)) {
			const Candidate candidate(distance_sq, static_cast<std::size_t>(index));
			if (m_nearest.size() < limit) {
				m_nearest.push_back(candidate);
				std::push_heap(m_nearest.begin(), m_nearest.end());
			} else if (candidate < m_nearest.front()) {
				std::pop_heap(m_nearest.begin(), m_nearest.end());
				m_nearest.back() = candidate;
				std::push_heap(m_nearest.begin(), m_nearest.end());
			}
		}

		const double delta = coordinate(position, node.axis) -
							 coordinate(node.entry.position, node.axis);
		const int near = delta <= 0.0 ? node.left : node.right;
		const int far = delta <= 0.0 ? node.right : node.left;
		search(near, position, radius_sq, limit, native_mobs_only);
		const bool need_far_branch =
				m_nearest.size() < limit
						? delta * delta <= radius_sq
						: delta * delta < std::min(radius_sq, m_nearest.front().first);
		// Once full, tied candidates are interchangeable; pruning equality
		// bounds dense clusters whose objects share a plane or exact position.
		if (need_far_branch)
			search(far, position, radius_sq, limit, native_mobs_only);
	}

	std::vector<Entry> m_build_entries;
	std::vector<Node> m_nodes;
	// Perception is queried serially on the environment thread. Retain the
	// bounded top-candidate heap's allocation across mobs and refreshes.
	std::vector<Candidate> m_nearest;
	int m_root = -1;
};
