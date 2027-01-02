// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <atomic>
#include <cstdint>

#include "irr_v3d.h"
#include "mapnode.h"

class Circuit;
class ServerEnvironment;
struct ActiveABM;

// Runtime snapshot validation must distinguish replacement blocks at the same position.
class FmMapBlockTerrain
{
public:
	FmMapBlockTerrain() :
			m_identity(s_next_identity.fetch_add(1, std::memory_order_relaxed))
	{
	}
	void touch() { m_revision.fetch_add(1, std::memory_order_relaxed); }
	std::uint64_t identity() const { return m_identity; }
	std::uint64_t revision() const { return m_revision.load(std::memory_order_relaxed); }

private:
	inline static std::atomic_uint64_t s_next_identity{1};
	std::atomic_uint64_t m_revision{1};
	const std::uint64_t m_identity;
};
