// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "irr_v3d.h"
#include "mapnode.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

class Map;
class NodeDefManager;

// Keep ground routes local while allowing species with an unrestricted drop
// setting to traverse a full 24-node vertical segment.
constexpr unsigned int FM_MOB_MAX_GROUND_DROP = 24;
constexpr pos_t FM_MOB_GROUND_SEGMENT_AXIS = 18;

// Return a deterministic intermediate point inside the local A* search bounds.
// False means the final goal already fits in one segment.
bool fm_mob_project_ground_segment(const v3pos_t &start, const v3pos_t &goal,
		v3pos_t &segment, pos_t maximum_axis = FM_MOB_GROUND_SEGMENT_AXIS);

struct FmMobPathObjectAvoidance
{
	v3pos_t position;
	float radius = 0.0f;
	float cost = 0.0f;
	bool hard = false;
};

struct FmMobPathBlockRevision
{
	v3pos_t sample_position;
	std::uint64_t identity = 0;
	std::uint64_t revision = 0;
};

struct FmMobPathTargetCost
{
	v3pos_t target;
	unsigned int cost = 0;
};

struct FmMobPathCostResult
{
	std::vector<FmMobPathTargetCost> costs;
	bool complete = false;
	bool budget_exceeded = false;
};

// Search a small loaded area. Empty means no usable route.
std::vector<v3pos_t> fm_mob_find_ground_path(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const v3pos_t &goal, unsigned int max_jump = 0,
		unsigned int max_drop = 0, const std::vector<content_t> &hard_avoid_nodes = {},
		const std::vector<content_t> &soft_avoid_nodes = {}, float soft_avoid_cost = 0.0f,
		const std::vector<FmMobPathObjectAvoidance> &object_avoidance = {},
		unsigned int clearance = 1);
// Reuse one captured terrain volume while preserving the original per-target
// search bounds and reachability semantics. When requested, stop after the
// first reachable target and return the ordered result prefix. nullopt means
// the batch is invalid.
std::optional<std::vector<bool>> fm_mob_find_ground_paths(Map &map,
		const NodeDefManager *ndef, const v3pos_t &start,
		const std::vector<v3pos_t> &targets, unsigned int max_jump = 0,
		unsigned int max_drop = 0, bool stop_after_first_reachable = false,
		unsigned int clearance = 1);
// Reuse one terrain capture for the same lengths returned by repeated path calls.
std::optional<std::vector<std::int64_t>> fm_mob_find_ground_path_costs(Map &map,
		const NodeDefManager *ndef, const v3pos_t &start,
		const std::vector<v3pos_t> &targets, unsigned int max_jump = 0,
		unsigned int max_drop = 0, unsigned int clearance = 1);
// Test ordered origins against one destination while sharing the same loaded
// terrain capture. Each route keeps the same directed search and local bounds.
std::optional<std::vector<bool>> fm_mob_find_ground_paths_to(Map &map,
		const NodeDefManager *ndef, const std::vector<v3pos_t> &starts,
		const v3pos_t &goal, unsigned int max_jump = 0, unsigned int max_drop = 0,
		bool stop_after_first_reachable = false, unsigned int clearance = 1);

// Immutable, bounded terrain used by worker threads. 0 is unknown, 1 is
// passable and 2 is walkable support.
struct FmMobPathSnapshot
{
	enum class Profile : unsigned char
	{
		Ground,
		Water
	};

	v3pos_t min;
	v3pos_t size;
	v3pos_t start;
	v3pos_t goal;
	unsigned int max_jump = 0;
	unsigned int max_drop = 0;
	unsigned int clearance = 1;
	unsigned int cover_distance = 0;
	// Rescue paths can originate in known water. Other paths remain strict.
	bool allow_unsupported_start = false;
	Profile profile = Profile::Ground;
	v3pos_t body_min;
	v3pos_t body_max;
	std::vector<unsigned char> nodes;
	// Fixed-point costs for soft-avoidance nodes; one unit is half a normal step.
	std::vector<unsigned char> soft_costs;
	// Optional per-node liquid flow direction in {-1, 0, 1}. Empty for
	// snapshots that do not model currents.
	std::vector<std::array<signed char, 3>> currents;
	std::vector<FmMobPathBlockRevision> terrain_revisions;
	// Time spent capturing this immutable snapshot on the server thread.
	std::uint64_t capture_time_us = 0;
};

class FmMobPathBudgetExceeded : public std::runtime_error
{
public:
	explicit FmMobPathBudgetExceeded(size_t expansions = 0) :
			std::runtime_error("mob path search budget exceeded"),
			m_expansions(expansions)
	{
	}
	size_t getExpansions() const { return m_expansions; }

private:
	size_t m_expansions;
};

FmMobPathSnapshot fm_mob_snapshot_ground_path(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const v3pos_t &goal, unsigned int max_jump,
		unsigned int max_drop, unsigned int clearance = 1,
		const std::vector<content_t> &hard_avoid_nodes = {},
		const std::vector<content_t> &soft_avoid_nodes = {}, float soft_avoid_cost = 0.0f,
		unsigned int cover_distance = 0);
FmMobPathSnapshot fm_mob_snapshot_ground_targets(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const std::vector<v3pos_t> &targets, unsigned int max_jump,
		unsigned int max_drop, unsigned int clearance = 1,
		const std::vector<content_t> &hard_avoid_nodes = {},
		const std::vector<content_t> &soft_avoid_nodes = {}, float soft_avoid_cost = 0.0f,
		unsigned int cover_distance = 0);
FmMobPathSnapshot fm_mob_snapshot_water_path(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const v3pos_t &goal, const v3pos_t &body_min,
		const v3pos_t &body_max, const std::vector<content_t> &hard_avoid_nodes = {},
		const std::vector<content_t> &soft_avoid_nodes = {}, float soft_avoid_cost = 0.0f,
		bool lava = false);
FmMobPathSnapshot fm_mob_snapshot_water_targets(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const std::vector<v3pos_t> &targets,
		const v3pos_t &body_min, const v3pos_t &body_max,
		const std::vector<content_t> &hard_avoid_nodes = {},
		const std::vector<content_t> &soft_avoid_nodes = {}, float soft_avoid_cost = 0.0f,
		bool lava = false);
bool fm_mob_path_terrain_is_current(
		Map &map, const std::vector<FmMobPathBlockRevision> &revisions);
void fm_mob_apply_object_avoidance_costs(FmMobPathSnapshot &snapshot,
		const std::vector<FmMobPathObjectAvoidance> &object_avoidance);
std::vector<v3pos_t> fm_mob_find_ground_path(const FmMobPathSnapshot &snapshot,
		const std::atomic_bool *cancel = nullptr, size_t max_expansions = 4096,
		size_t *expansions_out = nullptr);
FmMobPathCostResult fm_mob_find_ground_path_costs(const FmMobPathSnapshot &snapshot,
		const std::vector<v3pos_t> &targets, const std::atomic_bool *cancel = nullptr,
		size_t max_expansions = 4096);
FmMobPathCostResult fm_mob_find_water_path_costs(const FmMobPathSnapshot &snapshot,
		const std::vector<v3pos_t> &targets, const std::atomic_bool *cancel = nullptr,
		size_t max_expansions = 4096);
