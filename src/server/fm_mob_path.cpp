// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_path.h"

#include "map.h"
#include "nodedef.h"
#include "log.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <queue>

namespace
{

bool is_shallow_ground_water(Map &map, const NodeDefManager *ndef, const v3pos_t &pos,
		const MapNode &node, const ContentFeatures &def)
{
	if (def.liquid_type == LIQUID_NONE || def.walkable || def.damage_per_second > 0 ||
			itemgroup_get(def.groups, "water") <= 0 ||
			itemgroup_get(def.groups, "lava") > 0 || node.getLevel(ndef) == 0 ||
			node.getLevel(ndef) > 8)
		return false;
	const MapNode below = map.getNodeTry(pos + v3pos_t(0, -1, 0));
	const MapNode above = map.getNodeTry(pos + v3pos_t(0, 1, 0));
	const auto &floor = ndef->get(below);
	const auto &head = ndef->get(above);
	return below.getContent() != CONTENT_IGNORE && above.getContent() != CONTENT_IGNORE &&
		   floor.walkable && floor.liquid_type == LIQUID_NONE &&
		   floor.damage_per_second <= 0 && head.liquid_type == LIQUID_NONE;
}

void capture_terrain_revisions(Map &map, FmMobPathSnapshot &snapshot)
{
	if (snapshot.nodes.empty())
		return;
	const v3pos_t max = snapshot.min + snapshot.size - v3pos_t(1, 1, 1);
	for (pos_t z = snapshot.min.Z; z <= max.Z; ++z) {
		if (z != snapshot.min.Z && z % MAP_BLOCKSIZE != 0)
			continue;
		for (pos_t y = snapshot.min.Y; y <= max.Y; ++y) {
			if (y != snapshot.min.Y && y % MAP_BLOCKSIZE != 0)
				continue;
			for (pos_t x = snapshot.min.X; x <= max.X; ++x) {
				if (x != snapshot.min.X && x % MAP_BLOCKSIZE != 0)
					continue;
				const v3pos_t sample(x, y, z);
				MapBlock *block = map.getBlockNoCreateNoEx(sample);
				snapshot.terrain_revisions.push_back(
						{sample, block ? block->getFmMobTerrainIdentity() : 0,
								block ? block->getFmMobTerrainRevision() : 0});
			}
		}
	}
}

} // namespace

bool fm_mob_project_ground_segment(
		const v3pos_t &start, const v3pos_t &goal, v3pos_t &segment, pos_t maximum_axis)
{
	if (maximum_axis < 1 || maximum_axis > FM_MOB_GROUND_SEGMENT_AXIS)
		return false;
	const s64 dx = static_cast<s64>(goal.X) - start.X;
	const s64 dy = static_cast<s64>(goal.Y) - start.Y;
	const s64 dz = static_cast<s64>(goal.Z) - start.Z;
	const s64 extent = std::max({std::abs(dx), std::abs(dy), std::abs(dz)});
	if (extent <= maximum_axis)
		return false;
	const double progress = static_cast<double>(maximum_axis) / extent;
	const auto projected = [progress](pos_t origin, s64 delta) {
		return static_cast<pos_t>(
				static_cast<s64>(origin) +
				static_cast<s64>(std::llround(static_cast<double>(delta) * progress)));
	};
	segment = {projected(start.X, dx), projected(start.Y, dy), projected(start.Z, dz)};
	return true;
}

std::vector<v3pos_t> fm_mob_find_ground_path(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const v3pos_t &goal, unsigned int max_jump,
		unsigned int max_drop, const std::vector<content_t> &hard_avoid_nodes,
		const std::vector<content_t> &soft_avoid_nodes, float soft_avoid_cost,
		const std::vector<FmMobPathObjectAvoidance> &object_avoidance,
		unsigned int clearance)
{
	if (!ndef)
		return {};
	FmMobPathSnapshot snapshot =
			fm_mob_snapshot_ground_path(map, ndef, start, goal, max_jump, max_drop,
					clearance, hard_avoid_nodes, soft_avoid_nodes, soft_avoid_cost);
	fm_mob_apply_object_avoidance_costs(snapshot, object_avoidance);
	try {
		return fm_mob_find_ground_path(snapshot);
	} catch (const FmMobPathBudgetExceeded &) {
		return {};
	}
}

namespace
{

std::optional<std::vector<bool>> find_ground_path_pairs_in_snapshot(
		const FmMobPathSnapshot &captured, const std::vector<v3pos_t> &starts,
		const std::vector<v3pos_t> &goals, bool stop_after_first_reachable)
{
	if (captured.nodes.empty() || starts.empty() || starts.size() != goals.size())
		return std::nullopt;
	const v3pos_t captured_max = captured.min + captured.size - v3pos_t(1, 1, 1);
	auto source_index = [&captured](const v3pos_t &pos) {
		return static_cast<std::size_t>(
				((pos.Z - captured.min.Z) * captured.size.Y + (pos.Y - captured.min.Y)) *
						captured.size.X +
				(pos.X - captured.min.X));
	};
	std::vector<bool> reachable;
	reachable.reserve(starts.size());
	for (std::size_t i = 0; i < starts.size(); ++i) {
		const v3pos_t &start = starts[i];
		const v3pos_t &goal = goals[i];
		const v3pos_t min(std::min(start.X, goal.X) - 4, std::min(start.Y, goal.Y) - 5,
				std::min(start.Z, goal.Z) - 4);
		const v3pos_t max(std::max(start.X, goal.X) + 4, std::max(start.Y, goal.Y) + 5,
				std::max(start.Z, goal.Z) + 4);
		if (min.X < captured.min.X || min.Y < captured.min.Y || min.Z < captured.min.Z ||
				max.X > captured_max.X || max.Y > captured_max.Y ||
				max.Z > captured_max.Z)
			return std::nullopt;
		FmMobPathSnapshot route;
		route.min = min;
		route.size = max - min + v3pos_t(1, 1, 1);
		route.start = start;
		route.goal = goal;
		route.max_jump = captured.max_jump;
		route.max_drop = captured.max_drop;
		route.clearance = captured.clearance;
		route.cover_distance = captured.cover_distance;
		const std::size_t volume =
				static_cast<std::size_t>(route.size.X) * route.size.Y * route.size.Z;
		route.nodes.reserve(volume);
		if (!captured.soft_costs.empty())
			route.soft_costs.reserve(volume);
		for (pos_t z = min.Z; z <= max.Z; ++z)
			for (pos_t y = min.Y; y <= max.Y; ++y)
				for (pos_t x = min.X; x <= max.X; ++x) {
					const std::size_t index = source_index({x, y, z});
					route.nodes.push_back(captured.nodes[index]);
					if (!captured.soft_costs.empty())
						route.soft_costs.push_back(captured.soft_costs[index]);
				}
		try {
			const bool found = !fm_mob_find_ground_path(route).empty();
			reachable.push_back(found);
			if (found && stop_after_first_reachable)
				break;
		} catch (const FmMobPathBudgetExceeded &) {
			reachable.push_back(false);
		}
	}
	return reachable;
}

} // namespace

std::optional<std::vector<bool>> fm_mob_find_ground_paths(Map &map,
		const NodeDefManager *ndef, const v3pos_t &start,
		const std::vector<v3pos_t> &targets, unsigned int max_jump, unsigned int max_drop,
		bool stop_after_first_reachable, unsigned int clearance)
{
	if (targets.empty() || targets.size() > 16)
		return std::nullopt;
	const FmMobPathSnapshot captured = fm_mob_snapshot_ground_targets(
			map, ndef, start, targets, max_jump, max_drop, clearance);
	return find_ground_path_pairs_in_snapshot(captured,
			std::vector<v3pos_t>(targets.size(), start), targets,
			stop_after_first_reachable);
}

std::optional<std::vector<std::int64_t>> fm_mob_find_ground_path_costs(Map &map,
		const NodeDefManager *ndef, const v3pos_t &start,
		const std::vector<v3pos_t> &targets, unsigned int max_jump, unsigned int max_drop,
		unsigned int clearance)
{
	if (!ndef || targets.empty() || targets.size() > 16)
		return std::nullopt;
	const FmMobPathSnapshot captured = fm_mob_snapshot_ground_targets(
			map, ndef, start, targets, max_jump, max_drop, clearance);
	if (captured.nodes.empty())
		return std::nullopt;
	const v3pos_t captured_max = captured.min + captured.size - v3pos_t(1, 1, 1);
	const auto source_index = [&captured](const v3pos_t &pos) {
		return static_cast<std::size_t>(
				((pos.Z - captured.min.Z) * captured.size.Y + (pos.Y - captured.min.Y)) *
						captured.size.X +
				(pos.X - captured.min.X));
	};
	std::vector<std::int64_t> costs;
	costs.reserve(targets.size());
	for (const v3pos_t &goal : targets) {
		const v3pos_t min(std::min(start.X, goal.X) - 4, std::min(start.Y, goal.Y) - 5,
				std::min(start.Z, goal.Z) - 4);
		const v3pos_t max(std::max(start.X, goal.X) + 4, std::max(start.Y, goal.Y) + 5,
				std::max(start.Z, goal.Z) + 4);
		if (min.X < captured.min.X || min.Y < captured.min.Y || min.Z < captured.min.Z ||
				max.X > captured_max.X || max.Y > captured_max.Y ||
				max.Z > captured_max.Z)
			return std::nullopt;
		FmMobPathSnapshot route;
		route.min = min;
		route.size = max - min + v3pos_t(1, 1, 1);
		route.start = start;
		route.goal = goal;
		route.max_jump = captured.max_jump;
		route.max_drop = captured.max_drop;
		route.clearance = captured.clearance;
		const std::size_t volume =
				static_cast<std::size_t>(route.size.X) * route.size.Y * route.size.Z;
		route.nodes.reserve(volume);
		if (!captured.soft_costs.empty())
			route.soft_costs.reserve(volume);
		for (pos_t z = min.Z; z <= max.Z; ++z)
			for (pos_t y = min.Y; y <= max.Y; ++y)
				for (pos_t x = min.X; x <= max.X; ++x) {
					const std::size_t index = source_index({x, y, z});
					route.nodes.push_back(captured.nodes[index]);
					if (!captured.soft_costs.empty())
						route.soft_costs.push_back(captured.soft_costs[index]);
				}
		try {
			const auto path = fm_mob_find_ground_path(route);
			costs.push_back(path.empty() ? -1 : static_cast<std::int64_t>(path.size()));
		} catch (const FmMobPathBudgetExceeded &) {
			costs.push_back(-1);
		}
	}
	return costs;
}

std::optional<std::vector<bool>> fm_mob_find_ground_paths_to(Map &map,
		const NodeDefManager *ndef, const std::vector<v3pos_t> &starts,
		const v3pos_t &goal, unsigned int max_jump, unsigned int max_drop,
		bool stop_after_first_reachable, unsigned int clearance)
{
	if (starts.empty() || starts.size() > 16)
		return std::nullopt;
	const FmMobPathSnapshot captured = fm_mob_snapshot_ground_targets(
			map, ndef, goal, starts, max_jump, max_drop, clearance);
	return find_ground_path_pairs_in_snapshot(captured, starts,
			std::vector<v3pos_t>(starts.size(), goal), stop_after_first_reachable);
}

void fm_mob_apply_object_avoidance_costs(FmMobPathSnapshot &snapshot,
		const std::vector<FmMobPathObjectAvoidance> &object_avoidance)
{
	if (snapshot.nodes.empty() || object_avoidance.empty())
		return;
	if (snapshot.soft_costs.empty())
		snapshot.soft_costs.resize(snapshot.nodes.size(), 0);
	const v3pos_t high_limit = snapshot.min + snapshot.size - v3pos_t(1, 1, 1);
	for (const FmMobPathObjectAvoidance &avoidance : object_avoidance) {
		if (!std::isfinite(avoidance.radius) || avoidance.radius <= 0.0f ||
				avoidance.radius > 32.0f || !std::isfinite(avoidance.cost) ||
				avoidance.cost < 0.0f || avoidance.cost > 8.0f ||
				(!avoidance.hard && avoidance.cost == 0.0f))
			continue;
		const pos_t extent = static_cast<pos_t>(std::ceil(avoidance.radius));
		const auto clamp_low = [extent](pos_t minimum, pos_t value) {
			return static_cast<pos_t>(
					std::max<s64>(minimum, static_cast<s64>(value) - extent));
		};
		const auto clamp_high = [extent](pos_t maximum, pos_t value) {
			return static_cast<pos_t>(
					std::min<s64>(maximum, static_cast<s64>(value) + extent));
		};
		const v3pos_t low(clamp_low(snapshot.min.X, avoidance.position.X),
				clamp_low(snapshot.min.Y, avoidance.position.Y),
				clamp_low(snapshot.min.Z, avoidance.position.Z));
		const v3pos_t high(clamp_high(high_limit.X, avoidance.position.X),
				clamp_high(high_limit.Y, avoidance.position.Y),
				clamp_high(high_limit.Z, avoidance.position.Z));
		if (low.X > high.X || low.Y > high.Y || low.Z > high.Z)
			continue;
		for (pos_t z = low.Z; z <= high.Z; ++z)
			for (pos_t y = low.Y; y <= high.Y; ++y)
				for (pos_t x = low.X; x <= high.X; ++x) {
					const double dx = static_cast<double>(x) - avoidance.position.X;
					const double dy = static_cast<double>(y) - avoidance.position.Y;
					const double dz = static_cast<double>(z) - avoidance.position.Z;
					const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
					if (distance >= avoidance.radius)
						continue;
					const size_t index = static_cast<size_t>(
							(z - snapshot.min.Z) * snapshot.size.Y * snapshot.size.X +
							(y - snapshot.min.Y) * snapshot.size.X +
							(x - snapshot.min.X));
					if (avoidance.hard) {
						const double start_dx = static_cast<double>(snapshot.start.X) -
												avoidance.position.X;
						const double start_dy = static_cast<double>(snapshot.start.Y) -
												avoidance.position.Y;
						const double start_dz = static_cast<double>(snapshot.start.Z) -
												avoidance.position.Z;
						const double start_distance =
								std::sqrt(start_dx * start_dx + start_dy * start_dy +
										  start_dz * start_dz);
						if (start_distance >= avoidance.radius ||
								distance + 0.001 < start_distance)
							snapshot.nodes[index] = 0;
						continue;
					}
					const int penalty = static_cast<int>(std::ceil(
							2.0 * avoidance.cost * (1.0 - distance / avoidance.radius)));
					snapshot.soft_costs[index] = static_cast<unsigned char>(
							std::min(16, snapshot.soft_costs[index] + penalty));
				}
	}
}

FmMobPathSnapshot fm_mob_snapshot_ground_path(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const v3pos_t &goal, unsigned int max_jump,
		unsigned int max_drop, unsigned int clearance,
		const std::vector<content_t> &hard_avoid_nodes,
		const std::vector<content_t> &soft_avoid_nodes, float soft_avoid_cost,
		unsigned int cover_distance)
{
	const bool capture_timing = static_cast<bool>(tracestream);
	const auto snapshot_started = capture_timing
										  ? std::chrono::steady_clock::now()
										  : std::chrono::steady_clock::time_point{};
	FmMobPathSnapshot s;
	if (!std::isfinite(soft_avoid_cost) || soft_avoid_cost < 0.0f ||
			soft_avoid_cost > 8.0f || max_jump > 4 || max_drop > FM_MOB_MAX_GROUND_DROP ||
			clearance < 1 || clearance > 16 || cover_distance > 16 ||
			std::abs(static_cast<s64>(start.X) - goal.X) > 24 ||
			std::abs(static_cast<s64>(start.Y) - goal.Y) > 24 ||
			std::abs(static_cast<s64>(start.Z) - goal.Z) > 24)
		return s;
	for (pos_t value : {start.X, start.Y, start.Z, goal.X, goal.Y, goal.Z})
		if (static_cast<s64>(value) < std::numeric_limits<pos_t>::min() + 25 ||
				static_cast<s64>(value) > std::numeric_limits<pos_t>::max() - 25)
			return s;
	s.min = v3pos_t(std::min(start.X, goal.X) - 4, std::min(start.Y, goal.Y) - 5,
			std::min(start.Z, goal.Z) - 4);
	const v3pos_t max(std::max(start.X, goal.X) + 4,
			std::max(start.Y, goal.Y) +
					static_cast<pos_t>(std::max(5u, clearance + cover_distance + 2)),
			std::max(start.Z, goal.Z) + 4);
	s.size = max - s.min + v3pos_t(1, 1, 1);
	s.start = start;
	s.goal = goal;
	s.profile = FmMobPathSnapshot::Profile::Ground;
	s.max_jump = max_jump;
	s.max_drop = max_drop;
	s.clearance = clearance;
	s.cover_distance = cover_distance;
	const unsigned char avoid_penalty = static_cast<unsigned char>(std::clamp(
			static_cast<int>(std::ceil(std::max(0.0f, soft_avoid_cost) * 2.0f)), 0, 16));
	const bool use_soft_avoidance = avoid_penalty > 0 && !soft_avoid_nodes.empty();
	s.nodes.reserve(static_cast<size_t>(s.size.X) * s.size.Y * s.size.Z);
	if (use_soft_avoidance)
		s.soft_costs.reserve(static_cast<size_t>(s.size.X) * s.size.Y * s.size.Z);
	for (pos_t z = 0; z < s.size.Z; ++z)
		for (pos_t y = 0; y < s.size.Y; ++y)
			for (pos_t x = 0; x < s.size.X; ++x) {
				const v3pos_t pos = s.min + v3pos_t(x, y, z);
				const MapNode node = map.getNodeTry(pos);
				const auto &def = ndef->get(node);
				const bool hard_avoided =
						node.getContent() != CONTENT_IGNORE &&
						std::binary_search(hard_avoid_nodes.begin(),
								hard_avoid_nodes.end(), node.getContent());
				const bool solid_soil = def.walkable &&
										itemgroup_get(def.groups, "soil") > 0 &&
										itemgroup_get(def.groups, "water") <= 0 &&
										itemgroup_get(def.groups, "lava") <= 0;
				s.nodes.push_back(
						node.getContent() == CONTENT_IGNORE || hard_avoided ||
										def.damage_per_second > 0 ||
										(def.liquid_type != LIQUID_NONE && !solid_soil &&
												!is_shallow_ground_water(
														map, ndef, pos, node, def)) ||
										itemgroup_get(def.groups, "lava") > 0
								? 0
						: def.walkable ? 2
									   : 1);
				if (use_soft_avoidance)
					s.soft_costs.push_back(
							node.getContent() != CONTENT_IGNORE &&
											std::binary_search(soft_avoid_nodes.begin(),
													soft_avoid_nodes.end(),
													node.getContent())
									? avoid_penalty
									: 0);
			}
	capture_terrain_revisions(map, s);
	if (capture_timing)
		s.capture_time_us = static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::microseconds>(
						std::chrono::steady_clock::now() - snapshot_started)
						.count());
	return s;
}

FmMobPathSnapshot fm_mob_snapshot_ground_targets(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const std::vector<v3pos_t> &targets, unsigned int max_jump,
		unsigned int max_drop, unsigned int clearance,
		const std::vector<content_t> &hard_avoid_nodes,
		const std::vector<content_t> &soft_avoid_nodes, float soft_avoid_cost,
		unsigned int cover_distance)
{
	const bool capture_timing = static_cast<bool>(tracestream);
	const auto snapshot_started = capture_timing
										  ? std::chrono::steady_clock::now()
										  : std::chrono::steady_clock::time_point{};
	FmMobPathSnapshot s;
	if (!ndef || targets.empty() || targets.size() > 16 ||
			!std::isfinite(soft_avoid_cost) || soft_avoid_cost < 0.0f ||
			soft_avoid_cost > 8.0f || max_jump > 4 || max_drop > FM_MOB_MAX_GROUND_DROP ||
			clearance < 1 || clearance > 16 || cover_distance > 16)
		return s;
	s64 min_x = start.X, min_y = start.Y, min_z = start.Z;
	s64 max_x = start.X, max_y = start.Y, max_z = start.Z;
	for (const v3pos_t &target : targets) {
		if (std::abs(static_cast<s64>(start.X) - target.X) > 24 ||
				std::abs(static_cast<s64>(start.Y) - target.Y) > 24 ||
				std::abs(static_cast<s64>(start.Z) - target.Z) > 24)
			return s;
		min_x = std::min<s64>(min_x, target.X);
		min_y = std::min<s64>(min_y, target.Y);
		min_z = std::min<s64>(min_z, target.Z);
		max_x = std::max<s64>(max_x, target.X);
		max_y = std::max<s64>(max_y, target.Y);
		max_z = std::max<s64>(max_z, target.Z);
	}
	const s64 low_limit = std::numeric_limits<pos_t>::min() + 25LL;
	const s64 high_limit = std::numeric_limits<pos_t>::max() - 25LL;
	for (s64 value : {min_x, min_y, min_z, max_x, max_y, max_z})
		if (value < low_limit || value > high_limit)
			return s;
	const s64 low_y = min_y - 5;
	const s64 high_y = max_y + std::max(5u, clearance + cover_distance + 2);
	const s64 size_x = max_x - min_x + 9;
	const s64 size_y = high_y - low_y + 1;
	const s64 size_z = max_z - min_z + 9;
	const s64 volume = size_x * size_y * size_z;
	if (size_x > 57 || size_y > 50 || size_z > 57 || volume > 80000)
		return s;
	s.profile = FmMobPathSnapshot::Profile::Ground;
	s.min = v3pos_t(static_cast<pos_t>(min_x - 4), static_cast<pos_t>(low_y),
			static_cast<pos_t>(min_z - 4));
	s.size = v3pos_t(static_cast<pos_t>(size_x), static_cast<pos_t>(size_y),
			static_cast<pos_t>(size_z));
	s.start = start;
	s.goal = targets.front();
	s.max_jump = max_jump;
	s.max_drop = max_drop;
	s.clearance = clearance;
	s.cover_distance = cover_distance;
	const unsigned char avoid_penalty = static_cast<unsigned char>(std::clamp(
			static_cast<int>(std::ceil(std::max(0.0f, soft_avoid_cost) * 2.0f)), 0, 16));
	const bool use_soft_avoidance = avoid_penalty > 0 && !soft_avoid_nodes.empty();
	s.nodes.reserve(static_cast<size_t>(volume));
	if (use_soft_avoidance)
		s.soft_costs.reserve(static_cast<size_t>(volume));
	for (pos_t z = 0; z < s.size.Z; ++z)
		for (pos_t y = 0; y < s.size.Y; ++y)
			for (pos_t x = 0; x < s.size.X; ++x) {
				const v3pos_t pos = s.min + v3pos_t(x, y, z);
				const MapNode node = map.getNodeTry(pos);
				const auto &def = ndef->get(node);
				const bool hard_avoided =
						node.getContent() != CONTENT_IGNORE &&
						std::binary_search(hard_avoid_nodes.begin(),
								hard_avoid_nodes.end(), node.getContent());
				const bool solid_soil = def.walkable &&
										itemgroup_get(def.groups, "soil") > 0 &&
										itemgroup_get(def.groups, "water") <= 0 &&
										itemgroup_get(def.groups, "lava") <= 0;
				s.nodes.push_back(
						node.getContent() == CONTENT_IGNORE || hard_avoided ||
										def.damage_per_second > 0 ||
										(def.liquid_type != LIQUID_NONE && !solid_soil &&
												!is_shallow_ground_water(
														map, ndef, pos, node, def)) ||
										itemgroup_get(def.groups, "lava") > 0
								? 0
						: def.walkable ? 2
									   : 1);
				if (use_soft_avoidance)
					s.soft_costs.push_back(
							node.getContent() != CONTENT_IGNORE &&
											std::binary_search(soft_avoid_nodes.begin(),
													soft_avoid_nodes.end(),
													node.getContent())
									? avoid_penalty
									: 0);
			}
	capture_terrain_revisions(map, s);
	if (capture_timing)
		s.capture_time_us = static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::microseconds>(
						std::chrono::steady_clock::now() - snapshot_started)
						.count());
	return s;
}

FmMobPathSnapshot fm_mob_snapshot_water_path(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const v3pos_t &goal, const v3pos_t &body_min,
		const v3pos_t &body_max, const std::vector<content_t> &hard_avoid_nodes,
		const std::vector<content_t> &soft_avoid_nodes, float soft_avoid_cost, bool lava)
{
	return fm_mob_snapshot_water_targets(map, ndef, start, {goal}, body_min, body_max,
			hard_avoid_nodes, soft_avoid_nodes, soft_avoid_cost, lava);
}

FmMobPathSnapshot fm_mob_snapshot_water_targets(Map &map, const NodeDefManager *ndef,
		const v3pos_t &start, const std::vector<v3pos_t> &targets,
		const v3pos_t &body_min, const v3pos_t &body_max,
		const std::vector<content_t> &hard_avoid_nodes,
		const std::vector<content_t> &soft_avoid_nodes, float soft_avoid_cost, bool lava)
{
	const bool capture_timing = static_cast<bool>(tracestream);
	const auto snapshot_started = capture_timing
										  ? std::chrono::steady_clock::now()
										  : std::chrono::steady_clock::time_point{};
	FmMobPathSnapshot s;
	if (!ndef || !std::isfinite(soft_avoid_cost) || soft_avoid_cost < 0.0f ||
			soft_avoid_cost > 8.0f || body_min.X > body_max.X ||
			body_min.Y > body_max.Y || body_min.Z > body_max.Z || body_min.X < -4 ||
			body_min.Y < -4 || body_min.Z < -4 || body_max.X > 4 || body_max.Y > 4 ||
			body_max.Z > 4 || targets.empty() || targets.size() > 16)
		return s;
	v3pos_t min = start;
	v3pos_t max = start;
	for (const v3pos_t &goal : targets) {
		if (std::abs(static_cast<s64>(start.X) - goal.X) > 24 ||
				std::abs(static_cast<s64>(start.Y) - goal.Y) > 24 ||
				std::abs(static_cast<s64>(start.Z) - goal.Z) > 24)
			return FmMobPathSnapshot{};
		min.X = std::min(min.X, goal.X);
		min.Y = std::min(min.Y, goal.Y);
		min.Z = std::min(min.Z, goal.Z);
		max.X = std::max(max.X, goal.X);
		max.Y = std::max(max.Y, goal.Y);
		max.Z = std::max(max.Z, goal.Z);
	}
	for (pos_t value : {min.X, min.Y, min.Z, max.X, max.Y, max.Z})
		if (static_cast<s64>(value) < std::numeric_limits<pos_t>::min() + 29 ||
				static_cast<s64>(value) > std::numeric_limits<pos_t>::max() - 29)
			return s;
	s.min = min - v3pos_t(4, 4, 4);
	s.size = max - s.min + v3pos_t(5, 5, 5);
	if (s.size.X > 57 || s.size.Y > 57 || s.size.Z > 57 ||
			static_cast<size_t>(s.size.X) * s.size.Y * s.size.Z > 80000)
		return FmMobPathSnapshot{};
	s.start = start;
	s.goal = targets.front();
	s.profile = FmMobPathSnapshot::Profile::Water;
	s.body_min = body_min;
	s.body_max = body_max;
	const size_t volume = static_cast<size_t>(s.size.X) * s.size.Y * s.size.Z;
	std::vector<MapNode> terrain;
	terrain.reserve(volume);
	s.nodes.reserve(volume);
	s.currents.reserve(volume);
	const unsigned char avoid_penalty = static_cast<unsigned char>(
			std::clamp(static_cast<int>(std::ceil(soft_avoid_cost * 2.0f)), 0, 16));
	const bool use_soft_avoidance = avoid_penalty > 0 && !soft_avoid_nodes.empty();
	if (use_soft_avoidance)
		s.soft_costs.reserve(volume);
	for (pos_t z = 0; z < s.size.Z; ++z)
		for (pos_t y = 0; y < s.size.Y; ++y)
			for (pos_t x = 0; x < s.size.X; ++x) {
				const MapNode node = map.getNodeTry(s.min + v3pos_t(x, y, z));
				const ContentFeatures &features = ndef->get(node);
				const bool hard_avoided =
						node.getContent() != CONTENT_IGNORE &&
						std::binary_search(hard_avoid_nodes.begin(),
								hard_avoid_nodes.end(), node.getContent());
				const bool is_lava = itemgroup_get(features.groups, "lava") > 0;
				const bool matching_liquid =
						lava ? is_lava
							 : itemgroup_get(features.groups, "water") > 0 && !is_lava;
				const bool swim_liquid =
						node.getContent() != CONTENT_IGNORE && !hard_avoided &&
						(features.damage_per_second <= 0 || (lava && is_lava)) &&
						!features.walkable && features.liquid_type != LIQUID_NONE &&
						matching_liquid;
				s.nodes.push_back(swim_liquid ? 1 : 0);
				if (use_soft_avoidance)
					s.soft_costs.push_back(
							node.getContent() != CONTENT_IGNORE &&
											std::binary_search(soft_avoid_nodes.begin(),
													soft_avoid_nodes.end(),
													node.getContent())
									? avoid_penalty
									: 0);
				terrain.push_back(node);
			}
	auto terrain_index = [&s](pos_t x, pos_t y, pos_t z) {
		return static_cast<size_t>((z * s.size.Y + y) * s.size.X + x);
	};
	const v3pos_t flow_directions[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
	for (pos_t z = 0; z < s.size.Z; ++z)
		for (pos_t y = 0; y < s.size.Y; ++y)
			for (pos_t x = 0; x < s.size.X; ++x) {
				const size_t i = terrain_index(x, y, z);
				std::array<signed char, 3> flow{};
				if (s.nodes[i] == 1) {
					const MapNode &node = terrain[i];
					const ContentFeatures &features = ndef->get(node);
					if (features.liquid_type == LIQUID_FLOWING &&
							(node.getParam2() & LIQUID_FLOW_DOWN_MASK)) {
						flow[1] = -1;
					} else if (features.liquid_type == LIQUID_FLOWING) {
						const int level = node.getLevel(ndef);
						for (const v3pos_t &direction : flow_directions) {
							const v3pos_t neighbor_pos(
									x + direction.X, y, z + direction.Z);
							if (neighbor_pos.X < 0 || neighbor_pos.X >= s.size.X ||
									neighbor_pos.Z < 0 || neighbor_pos.Z >= s.size.Z)
								continue;
							const size_t neighbor_i = terrain_index(
									neighbor_pos.X, neighbor_pos.Y, neighbor_pos.Z);
							if (s.nodes[neighbor_i] != 1)
								continue;
							const int neighbor_level = terrain[neighbor_i].getLevel(ndef);
							if (neighbor_level == level)
								continue;
							const int sign = neighbor_level < level ? 1 : -1;
							flow[0] += static_cast<signed char>(direction.X * sign);
							flow[2] += static_cast<signed char>(direction.Z * sign);
						}
						flow[0] = std::clamp<signed char>(flow[0], -1, 1);
						flow[2] = std::clamp<signed char>(flow[2], -1, 1);
					}
				}
				s.currents.push_back(flow);
			}
	capture_terrain_revisions(map, s);
	if (capture_timing)
		s.capture_time_us = static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::microseconds>(
						std::chrono::steady_clock::now() - snapshot_started)
						.count());
	return s;
}

bool fm_mob_path_terrain_is_current(
		Map &map, const std::vector<FmMobPathBlockRevision> &revisions)
{
	for (const FmMobPathBlockRevision &stamp : revisions) {
		MapBlock *block = map.getBlockNoCreateNoEx(stamp.sample_position);
		const std::uint64_t identity = block ? block->getFmMobTerrainIdentity() : 0;
		const std::uint64_t revision = block ? block->getFmMobTerrainRevision() : 0;
		if (identity != stamp.identity || revision != stamp.revision)
			return false;
	}
	return true;
}

std::vector<v3pos_t> fm_mob_find_ground_path(const FmMobPathSnapshot &s,
		const std::atomic_bool *cancel, size_t max_expansions, size_t *expansions_out)
{
	if (expansions_out)
		*expansions_out = 0;
	if (cancel && cancel->load(std::memory_order_relaxed))
		return {};
	if (s.size.X < 1 || s.size.X > 41 || s.size.Y < 1 || s.size.Y > 50 || s.size.Z < 1 ||
			s.size.Z > 41 || s.max_jump > 4 || s.max_drop > FM_MOB_MAX_GROUND_DROP ||
			s.clearance < 1 || s.clearance > 16 || s.cover_distance > 16 ||
			s.nodes.size() != static_cast<size_t>(s.size.X) * s.size.Y * s.size.Z ||
			s.nodes.size() > 80000 ||
			(!s.soft_costs.empty() && s.soft_costs.size() != s.nodes.size()) ||
			std::any_of(s.soft_costs.begin(), s.soft_costs.end(),
					[](unsigned char cost) { return cost > 16; }))
		return {};
	if (std::any_of(s.nodes.begin(), s.nodes.end(),
				[](unsigned char node) { return node > 2; }))
		return {};
	for (int axis = 0; axis < 3; ++axis) {
		const s64 minimum = axis == 0 ? s.min.X : axis == 1 ? s.min.Y : s.min.Z;
		const s64 extent = axis == 0 ? s.size.X : axis == 1 ? s.size.Y : s.size.Z;
		if (minimum < static_cast<s64>(std::numeric_limits<pos_t>::min()) + 22 ||
				minimum + extent >
						static_cast<s64>(std::numeric_limits<pos_t>::max()) - 22)
			return {};
	}
	auto index = [&s](const v3pos_t &p) -> int {
		const s64 x = static_cast<s64>(p.X) - s.min.X;
		const s64 y = static_cast<s64>(p.Y) - s.min.Y;
		const s64 z = static_cast<s64>(p.Z) - s.min.Z;
		if (x < 0 || y < 0 || z < 0 || x >= s.size.X || y >= s.size.Y || z >= s.size.Z)
			return -1;
		return static_cast<int>((z * s.size.Y + y) * s.size.X + x);
	};
	auto node = [&](const v3pos_t &p) -> unsigned char {
		const int i = index(p);
		return i < 0 ? 0 : s.nodes[i];
	};
	auto soft_cost = [&s, &index](const v3pos_t &p) -> int {
		if (s.soft_costs.empty())
			return 0;
		const int i = index(p);
		return i < 0 ? 0 : s.soft_costs[i];
	};
	if (s.profile == FmMobPathSnapshot::Profile::Water) {
		auto water_clear = [&](const v3pos_t &p) {
			for (pos_t z = s.body_min.Z; z <= s.body_max.Z; ++z)
				for (pos_t y = s.body_min.Y; y <= s.body_max.Y; ++y)
					for (pos_t x = s.body_min.X; x <= s.body_max.X; ++x)
						if (node(p + v3pos_t(x, y, z)) != 1)
							return false;
			return true;
		};
		if (index(s.start) < 0 || index(s.goal) < 0 || !water_clear(s.start) ||
				!water_clear(s.goal) ||
				(!s.currents.empty() && s.currents.size() != s.nodes.size()))
			return {};
		if (std::any_of(s.currents.begin(), s.currents.end(), [](const auto &flow) {
				return std::any_of(flow.begin(), flow.end(), [](signed char component) {
					return component < -1 || component > 1;
				});
			}))
			return {};
		struct Entry
		{
			int cost;
			int priority;
			v3pos_t pos;
		};
		auto compare = [](const Entry &a, const Entry &b) {
			return a.priority > b.priority;
		};
		const auto heuristic = [&s](const v3pos_t &p) {
			return 7 * static_cast<int>(std::abs(static_cast<s64>(p.X) - s.goal.X) +
										std::abs(static_cast<s64>(p.Y) - s.goal.Y) +
										std::abs(static_cast<s64>(p.Z) - s.goal.Z));
		};
		std::priority_queue<Entry, std::vector<Entry>, decltype(compare)> queue(compare);
		std::vector<int> distance(s.nodes.size(), std::numeric_limits<int>::max());
		std::vector<int> parent(s.nodes.size(), -1);
		const int source = index(s.start), target = index(s.goal);
		distance[source] = 0;
		queue.push({0, heuristic(s.start), s.start});
		const v3pos_t directions[] = {
				{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
		size_t expansions = 0;
		while (!queue.empty()) {
			if (cancel && cancel->load(std::memory_order_relaxed))
				return {};
			const Entry current = queue.top();
			queue.pop();
			const int ci = index(current.pos);
			if (current.cost != distance[ci])
				continue;
			if (ci == target)
				break;
			if (expansions >= max_expansions)
				throw FmMobPathBudgetExceeded(expansions);
			++expansions;
			if (expansions_out)
				*expansions_out = expansions;
			for (const v3pos_t &dir : directions) {
				const v3pos_t next = current.pos + dir;
				const int ni = index(next);
				if (ni < 0 || !water_clear(next))
					continue;
				int step_cost = 8;
				if (!s.currents.empty()) {
					const auto &flow = s.currents[ci];
					const int alignment =
							flow[0] * dir.X + flow[1] * dir.Y + flow[2] * dir.Z;
					step_cost -= alignment;
				}
				int avoidance_penalty = 0;
				for (pos_t z = s.body_min.Z; z <= s.body_max.Z; ++z)
					for (pos_t y = s.body_min.Y; y <= s.body_max.Y; ++y)
						for (pos_t x = s.body_min.X; x <= s.body_max.X; ++x)
							avoidance_penalty += soft_cost(next + v3pos_t(x, y, z));
				avoidance_penalty = std::min(32, avoidance_penalty);
				const int next_cost = current.cost + step_cost + avoidance_penalty;
				if (next_cost >= distance[ni])
					continue;
				distance[ni] = next_cost;
				parent[ni] = ci;
				queue.push({distance[ni], distance[ni] + heuristic(next), next});
			}
		}
		if (distance[target] == std::numeric_limits<int>::max())
			return {};
		std::vector<v3pos_t> result;
		for (int i = target; i != -1; i = parent[i]) {
			const int x = i % s.size.X;
			const int y = (i / s.size.X) % s.size.Y;
			const int z = i / (s.size.X * s.size.Y);
			result.push_back(s.min + v3pos_t(x, y, z));
		}
		std::reverse(result.begin(), result.end());
		return result;
	}
	auto clear = [&](const v3pos_t &p) {
		for (unsigned int y = 0; y < s.clearance; ++y)
			if (node(p + v3pos_t(0, y, 0)) != 1)
				return false;
		bool covered = s.cover_distance == 0;
		for (unsigned int y = s.clearance;
				!covered && y <= s.clearance + s.cover_distance; ++y)
			covered = node(p + v3pos_t(0, y, 0)) == 2;
		if (!covered)
			return false;
		return true;
	};
	const v3pos_t pit_directions[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
	auto enclosed_one_node_pit = [&node, &clear, &pit_directions](const v3pos_t &p) {
		for (const v3pos_t &direction : pit_directions) {
			const v3pos_t rim = p + direction;
			if (node(rim) != 2 || !clear(rim + v3pos_t(0, 1, 0)))
				return false;
		}
		return true;
	};
	if (index(s.start) < 0 || index(s.goal) < 0 || !clear(s.goal) ||
			(!s.allow_unsupported_start &&
					(!clear(s.start) || node(s.start + v3pos_t(0, -1, 0)) != 2)) ||
			node(s.goal + v3pos_t(0, -1, 0)) != 2 || enclosed_one_node_pit(s.goal))
		return {};
	struct Entry
	{
		int cost;
		int priority;
		v3pos_t pos;
	};
	auto compare = [](const Entry &a, const Entry &b) { return a.priority > b.priority; };
	const auto heuristic = [&s](const v3pos_t &p) {
		return 2 * static_cast<int>(std::abs(static_cast<s64>(p.X) - s.goal.X) +
									std::abs(static_cast<s64>(p.Z) - s.goal.Z));
	};
	std::priority_queue<Entry, std::vector<Entry>, decltype(compare)> queue(compare);
	std::vector<int> distance(s.nodes.size(), std::numeric_limits<int>::max());
	std::vector<int> parent(s.nodes.size(), -1);
	const int source = index(s.start), target = index(s.goal);
	distance[source] = 0;
	queue.push({0, heuristic(s.start), s.start});
	const v3pos_t directions[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
	size_t expansions = 0;
	while (!queue.empty()) {
		if (cancel && cancel->load(std::memory_order_relaxed))
			return {};
		const Entry current = queue.top();
		queue.pop();
		const int ci = index(current.pos);
		if (current.cost != distance[ci])
			continue;
		if (ci == target)
			break;
		if (expansions >= max_expansions)
			throw FmMobPathBudgetExceeded(expansions);
		++expansions;
		if (expansions_out)
			*expansions_out = expansions;
		for (const v3pos_t &dir : directions) {
			v3pos_t next = current.pos + dir;
			if (node(next) == 0)
				continue;
			if (node(next) == 2) {
				unsigned int height = 0;
				while (node(next) == 2 && height < s.max_jump) {
					++next.Y;
					++height;
					if (!clear(current.pos + v3pos_t(0, height, 0)))
						break;
				}
				if (node(next) != 1 || !clear(current.pos + v3pos_t(0, height, 0)))
					continue;
			} else {
				unsigned int drop = 0;
				bool clear_drop = clear(next);
				while (node(next + v3pos_t(0, -1, 0)) == 1 && drop < s.max_drop) {
					--next.Y;
					++drop;
					clear_drop = clear_drop && clear(next);
				}
				if (!clear_drop || node(next + v3pos_t(0, -1, 0)) != 2)
					continue;
			}
			if (!clear(next) || (next.Y < current.pos.Y && enclosed_one_node_pit(next)))
				continue;
			const int ni = index(next);
			int penalty = soft_cost(next) + soft_cost(next + v3pos_t(0, -1, 0));
			for (unsigned int y = 1; y < s.clearance; ++y)
				penalty += soft_cost(next + v3pos_t(0, y, 0));
			penalty = std::min(penalty, 32);
			const int next_cost = current.cost + 2 + penalty;
			if (ni < 0 || next_cost >= distance[ni])
				continue;
			distance[ni] = next_cost;
			parent[ni] = ci;
			queue.push({distance[ni], distance[ni] + heuristic(next), next});
		}
	}
	if (distance[target] == std::numeric_limits<int>::max())
		return {};
	std::vector<v3pos_t> result;
	for (int i = target; i != -1; i = parent[i]) {
		const int x = i % s.size.X;
		const int y = (i / s.size.X) % s.size.Y;
		const int z = i / (s.size.X * s.size.Y);
		result.push_back(s.min + v3pos_t(x, y, z));
	}
	std::reverse(result.begin(), result.end());
	return result;
}

FmMobPathCostResult fm_mob_find_ground_path_costs(const FmMobPathSnapshot &s,
		const std::vector<v3pos_t> &targets, const std::atomic_bool *cancel,
		size_t max_expansions)
{
	FmMobPathCostResult result;
	if (cancel && cancel->load(std::memory_order_relaxed))
		return result;
	if (s.profile != FmMobPathSnapshot::Profile::Ground || targets.empty() ||
			targets.size() > 16 || s.size.X < 1 || s.size.X > 57 || s.size.Y < 1 ||
			s.size.Y > 50 || s.size.Z < 1 || s.size.Z > 57 || s.max_jump > 4 ||
			s.max_drop > FM_MOB_MAX_GROUND_DROP || s.clearance < 1 || s.clearance > 16 ||
			s.cover_distance > 16 ||
			s.nodes.size() != static_cast<size_t>(s.size.X) * s.size.Y * s.size.Z ||
			s.nodes.size() > 80000 ||
			(!s.soft_costs.empty() && s.soft_costs.size() != s.nodes.size()) ||
			std::any_of(s.soft_costs.begin(), s.soft_costs.end(),
					[](unsigned char cost) { return cost > 16; }) ||
			std::any_of(s.nodes.begin(), s.nodes.end(),
					[](unsigned char node) { return node > 2; }))
		return result;
	for (int axis = 0; axis < 3; ++axis) {
		const s64 minimum = axis == 0 ? s.min.X : axis == 1 ? s.min.Y : s.min.Z;
		const s64 extent = axis == 0 ? s.size.X : axis == 1 ? s.size.Y : s.size.Z;
		if (minimum < static_cast<s64>(std::numeric_limits<pos_t>::min()) + 22 ||
				minimum + extent >
						static_cast<s64>(std::numeric_limits<pos_t>::max()) - 22)
			return result;
	}
	auto index = [&s](const v3pos_t &p) -> int {
		const s64 x = static_cast<s64>(p.X) - s.min.X;
		const s64 y = static_cast<s64>(p.Y) - s.min.Y;
		const s64 z = static_cast<s64>(p.Z) - s.min.Z;
		if (x < 0 || y < 0 || z < 0 || x >= s.size.X || y >= s.size.Y || z >= s.size.Z)
			return -1;
		return static_cast<int>((z * s.size.Y + y) * s.size.X + x);
	};
	auto node = [&s, &index](const v3pos_t &p) -> unsigned char {
		const int i = index(p);
		return i < 0 ? 0 : s.nodes[i];
	};
	auto soft_cost = [&s, &index](const v3pos_t &p) -> int {
		if (s.soft_costs.empty())
			return 0;
		const int i = index(p);
		return i < 0 ? 0 : s.soft_costs[i];
	};
	auto clear = [&s, &node](const v3pos_t &p) {
		for (unsigned int y = 0; y < s.clearance; ++y)
			if (node(p + v3pos_t(0, y, 0)) != 1)
				return false;
		bool covered = s.cover_distance == 0;
		for (unsigned int y = s.clearance;
				!covered && y <= s.clearance + s.cover_distance; ++y)
			covered = node(p + v3pos_t(0, y, 0)) == 2;
		if (!covered)
			return false;
		return true;
	};
	const v3pos_t pit_directions[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
	auto enclosed_one_node_pit = [&node, &clear, &pit_directions](const v3pos_t &p) {
		for (const v3pos_t &direction : pit_directions) {
			const v3pos_t rim = p + direction;
			if (node(rim) != 2 || !clear(rim + v3pos_t(0, 1, 0)))
				return false;
		}
		return true;
	};
	if (index(s.start) < 0 ||
			(!s.allow_unsupported_start &&
					(!clear(s.start) || node(s.start + v3pos_t(0, -1, 0)) != 2)))
		return result;
	std::vector<std::pair<int, v3pos_t>> remaining_targets;
	for (const v3pos_t &target : targets) {
		const int target_index = index(target);
		if (target_index < 0 || !clear(target) || node(target + v3pos_t(0, -1, 0)) != 2 ||
				enclosed_one_node_pit(target) ||
				std::any_of(remaining_targets.begin(), remaining_targets.end(),
						[&](const auto &entry) { return entry.first == target_index; }))
			continue;
		remaining_targets.emplace_back(target_index, target);
	}
	if (remaining_targets.empty()) {
		result.complete = true;
		return result;
	}
	struct Entry
	{
		int cost;
		v3pos_t pos;
	};
	auto compare = [](const Entry &a, const Entry &b) { return a.cost > b.cost; };
	std::priority_queue<Entry, std::vector<Entry>, decltype(compare)> queue(compare);
	std::vector<int> distance(s.nodes.size(), std::numeric_limits<int>::max());
	const int source = index(s.start);
	distance[source] = 0;
	queue.push({0, s.start});
	const v3pos_t directions[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
	size_t expansions = 0;
	while (!queue.empty()) {
		if (cancel && cancel->load(std::memory_order_relaxed))
			return result;
		const Entry current = queue.top();
		queue.pop();
		const int current_index = index(current.pos);
		if (current.cost != distance[current_index])
			continue;
		for (auto target = remaining_targets.begin();
				target != remaining_targets.end();) {
			if (target->first == current_index) {
				result.costs.push_back(
						{target->second, static_cast<unsigned int>(current.cost)});
				target = remaining_targets.erase(target);
			} else {
				++target;
			}
		}
		if (remaining_targets.empty()) {
			result.complete = true;
			return result;
		}
		if (expansions++ >= max_expansions) {
			result.budget_exceeded = true;
			return result;
		}
		for (const v3pos_t &direction : directions) {
			v3pos_t next = current.pos + direction;
			if (node(next) == 0)
				continue;
			if (node(next) == 2) {
				unsigned int height = 0;
				while (node(next) == 2 && height < s.max_jump) {
					++next.Y;
					++height;
					if (!clear(current.pos + v3pos_t(0, height, 0)))
						break;
				}
				if (node(next) != 1 || !clear(current.pos + v3pos_t(0, height, 0)))
					continue;
			} else {
				unsigned int drop = 0;
				bool clear_drop = clear(next);
				while (node(next + v3pos_t(0, -1, 0)) == 1 && drop < s.max_drop) {
					--next.Y;
					++drop;
					clear_drop = clear_drop && clear(next);
				}
				if (!clear_drop || node(next + v3pos_t(0, -1, 0)) != 2)
					continue;
			}
			if (!clear(next) || (next.Y < current.pos.Y && enclosed_one_node_pit(next)))
				continue;
			const int next_index = index(next);
			int penalty = soft_cost(next) + soft_cost(next + v3pos_t(0, -1, 0));
			for (unsigned int y = 1; y < s.clearance; ++y)
				penalty += soft_cost(next + v3pos_t(0, y, 0));
			penalty = std::min(penalty, 32);
			const int next_cost = current.cost + 2 + penalty;
			if (next_index < 0 || next_cost >= distance[next_index])
				continue;
			distance[next_index] = next_cost;
			queue.push({next_cost, next});
		}
	}
	result.complete = true;
	return result;
}

FmMobPathCostResult fm_mob_find_water_path_costs(const FmMobPathSnapshot &s,
		const std::vector<v3pos_t> &targets, const std::atomic_bool *cancel,
		size_t max_expansions)
{
	FmMobPathCostResult result;
	if ((cancel && cancel->load(std::memory_order_relaxed)) ||
			s.profile != FmMobPathSnapshot::Profile::Water || targets.empty() ||
			targets.size() > 16 || s.size.X < 1 || s.size.X > 57 || s.size.Y < 1 ||
			s.size.Y > 57 || s.size.Z < 1 || s.size.Z > 57 ||
			s.body_min.X > s.body_max.X || s.body_min.Y > s.body_max.Y ||
			s.body_min.Z > s.body_max.Z || s.body_min.X < -4 || s.body_min.Y < -4 ||
			s.body_min.Z < -4 || s.body_max.X > 4 || s.body_max.Y > 4 ||
			s.body_max.Z > 4 ||
			s.nodes.size() != static_cast<size_t>(s.size.X) * s.size.Y * s.size.Z ||
			s.nodes.size() > 80000 ||
			(!s.soft_costs.empty() && s.soft_costs.size() != s.nodes.size()) ||
			(!s.currents.empty() && s.currents.size() != s.nodes.size()) ||
			std::any_of(s.nodes.begin(), s.nodes.end(),
					[](unsigned char node) { return node > 1; }) ||
			std::any_of(s.soft_costs.begin(), s.soft_costs.end(),
					[](unsigned char cost) { return cost > 16; }) ||
			std::any_of(s.currents.begin(), s.currents.end(), [](const auto &flow) {
				return std::any_of(flow.begin(), flow.end(), [](signed char component) {
					return component < -1 || component > 1;
				});
			}))
		return result;
	for (int axis = 0; axis < 3; ++axis) {
		const s64 minimum = axis == 0 ? s.min.X : axis == 1 ? s.min.Y : s.min.Z;
		const s64 extent = axis == 0 ? s.size.X : axis == 1 ? s.size.Y : s.size.Z;
		if (minimum < static_cast<s64>(std::numeric_limits<pos_t>::min()) + 29 ||
				minimum + extent >
						static_cast<s64>(std::numeric_limits<pos_t>::max()) - 29)
			return result;
	}
	auto index = [&s](const v3pos_t &p) -> int {
		const s64 x = static_cast<s64>(p.X) - s.min.X;
		const s64 y = static_cast<s64>(p.Y) - s.min.Y;
		const s64 z = static_cast<s64>(p.Z) - s.min.Z;
		if (x < 0 || y < 0 || z < 0 || x >= s.size.X || y >= s.size.Y || z >= s.size.Z)
			return -1;
		return static_cast<int>((z * s.size.Y + y) * s.size.X + x);
	};
	auto water_clear = [&s, &index](const v3pos_t &p) {
		for (pos_t z = s.body_min.Z; z <= s.body_max.Z; ++z)
			for (pos_t y = s.body_min.Y; y <= s.body_max.Y; ++y)
				for (pos_t x = s.body_min.X; x <= s.body_max.X; ++x) {
					const v3pos_t sample = p + v3pos_t(x, y, z);
					const int i = index(sample);
					if (i < 0 || s.nodes[i] != 1)
						return false;
				}
		return true;
	};
	auto soft_cost = [&s, &index](const v3pos_t &p) {
		if (s.soft_costs.empty())
			return 0;
		const int i = index(p);
		return i < 0 ? 0 : static_cast<int>(s.soft_costs[i]);
	};
	if (index(s.start) < 0 || !water_clear(s.start))
		return result;
	std::vector<std::pair<int, v3pos_t>> remaining_targets;
	for (const v3pos_t &target : targets) {
		const int target_index = index(target);
		if (target_index < 0 || !water_clear(target) ||
				std::any_of(remaining_targets.begin(), remaining_targets.end(),
						[&](const auto &entry) { return entry.first == target_index; }))
			continue;
		remaining_targets.emplace_back(target_index, target);
	}
	if (remaining_targets.empty()) {
		result.complete = true;
		return result;
	}
	struct Entry
	{
		int cost;
		v3pos_t pos;
	};
	auto compare = [](const Entry &a, const Entry &b) { return a.cost > b.cost; };
	std::priority_queue<Entry, std::vector<Entry>, decltype(compare)> queue(compare);
	std::vector<int> distance(s.nodes.size(), std::numeric_limits<int>::max());
	const int source = index(s.start);
	distance[source] = 0;
	queue.push({0, s.start});
	const v3pos_t directions[] = {
			{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
	size_t expansions = 0;
	while (!queue.empty()) {
		if (cancel && cancel->load(std::memory_order_relaxed))
			return result;
		const Entry current = queue.top();
		queue.pop();
		const int current_index = index(current.pos);
		if (current.cost != distance[current_index])
			continue;
		for (auto target = remaining_targets.begin();
				target != remaining_targets.end();) {
			if (target->first == current_index) {
				result.costs.push_back(
						{target->second, static_cast<unsigned int>(current.cost)});
				target = remaining_targets.erase(target);
			} else {
				++target;
			}
		}
		if (remaining_targets.empty()) {
			result.complete = true;
			return result;
		}
		if (expansions++ >= max_expansions) {
			result.budget_exceeded = true;
			return result;
		}
		for (const v3pos_t &direction : directions) {
			const v3pos_t next = current.pos + direction;
			const int next_index = index(next);
			if (next_index < 0 || !water_clear(next))
				continue;
			int step_cost = 8;
			if (!s.currents.empty()) {
				const auto &flow = s.currents[current_index];
				step_cost -= flow[0] * direction.X + flow[1] * direction.Y +
							 flow[2] * direction.Z;
			}
			int avoidance_penalty = 0;
			for (pos_t z = s.body_min.Z; z <= s.body_max.Z; ++z)
				for (pos_t y = s.body_min.Y; y <= s.body_max.Y; ++y)
					for (pos_t x = s.body_min.X; x <= s.body_max.X; ++x)
						avoidance_penalty += soft_cost(next + v3pos_t(x, y, z));
			avoidance_penalty = std::min(32, avoidance_penalty);
			const int next_cost = current.cost + step_cost + avoidance_penalty;
			if (next_cost >= distance[next_index])
				continue;
			distance[next_index] = next_cost;
			queue.push({next_cost, next});
		}
	}
	result.complete = true;
	return result;
}
