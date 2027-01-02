// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "dummymap.h"
#include "gamedef.h"
#include "nodedef.h"
#include "server/fm_mob_path.h"
#include "server/fm_mob_sao_common.h"
#include "server/fm_mob_worker.h"

#include <algorithm>
#include <cmath>
#include <limits>

class TestFmMobPath : public TestBase
{
public:
	TestFmMobPath() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMobPath"; }
	void runTests(IGameDef *gamedef) override
	{
		TEST(testDetourAndBounds, gamedef);
		TEST(testGroundPathBatch, gamedef);
		TEST(testGroundPathCosts);
		TEST(testGroundPathAvoidsEnclosedPits);
		TEST(testWaterPathCosts);
		TEST(testWaterSnapshot, gamedef);
		TEST(testShallowGroundWaterSupport, gamedef);
		TEST(testGroundSegmentProjection);
	}

	void testGroundPathCosts()
	{
		FmMobPathSnapshot snapshot;
		snapshot.min = {0, 0, 0};
		snapshot.size = {7, 3, 5};
		snapshot.start = {0, 1, 2};
		snapshot.goal = {6, 1, 2};
		snapshot.nodes.assign(7 * 3 * 5, 1);
		for (pos_t z = 0; z < snapshot.size.Z; ++z)
			for (pos_t x = 0; x < snapshot.size.X; ++x)
				snapshot.nodes[(z * snapshot.size.Y) * snapshot.size.X + x] = 2;

		const std::vector<v3pos_t> targets{
				snapshot.goal, snapshot.start, snapshot.goal, {20, 1, 2}};
		const auto baseline = fm_mob_find_ground_path_costs(snapshot, targets);
		UASSERT(baseline.complete);
		UASSERT(baseline.costs.size() == 2);
		const auto baseline_goal =
				std::find_if(baseline.costs.begin(), baseline.costs.end(),
						[&](const auto &entry) { return entry.target == snapshot.goal; });
		UASSERT(baseline_goal != baseline.costs.end());
		UASSERT(baseline_goal->cost == 12);

		auto avoided = snapshot;
		avoided.soft_costs.assign(avoided.nodes.size(), 0);
		const auto index = [&avoided](const v3pos_t &pos) {
			return static_cast<size_t>(
					((pos.Z - avoided.min.Z) * avoided.size.Y + (pos.Y - avoided.min.Y)) *
							avoided.size.X +
					(pos.X - avoided.min.X));
		};
		for (pos_t x = 1; x < 6; ++x)
			avoided.soft_costs[index({x, 1, 2})] = 16;

		const auto route = fm_mob_find_ground_path(avoided);
		UASSERT(!route.empty());
		UASSERT(route.front() == avoided.start && route.back() == avoided.goal);
		for (const v3pos_t &point : route)
			UASSERT(point.X < 1 || point.X >= 6 || point.Z != 2);

		const auto weighted = fm_mob_find_ground_path_costs(avoided, targets);
		UASSERT(weighted.complete);
		UASSERT(weighted.costs.size() == 2);
		const auto weighted_goal =
				std::find_if(weighted.costs.begin(), weighted.costs.end(),
						[&](const auto &entry) { return entry.target == avoided.goal; });
		UASSERT(weighted_goal != weighted.costs.end());
		UASSERT(weighted_goal->cost > baseline_goal->cost);

		auto invalid = avoided;
		invalid.soft_costs[index({1, 1, 2})] = 17;
		const auto rejected = fm_mob_find_ground_path_costs(invalid, targets);
		UASSERT(!rejected.complete && rejected.costs.empty());
	}

	void testGroundPathAvoidsEnclosedPits()
	{
		FmMobPathSnapshot snapshot;
		snapshot.min = {0, 0, 0};
		snapshot.size = {5, 5, 5};
		snapshot.start = {0, 2, 2};
		snapshot.goal = {4, 2, 2};
		snapshot.max_jump = 1;
		snapshot.max_drop = 1;
		snapshot.nodes.assign(5 * 5 * 5, 1);
		const auto index = [&snapshot](const v3pos_t &pos) {
			return static_cast<size_t>(((pos.Z - snapshot.min.Z) * snapshot.size.Y +
											   (pos.Y - snapshot.min.Y)) *
											   snapshot.size.X +
									   (pos.X - snapshot.min.X));
		};
		for (pos_t z = 0; z < snapshot.size.Z; ++z)
			for (pos_t x = 0; x < snapshot.size.X; ++x)
				snapshot.nodes[index({x, 1, z})] = 2;
		// A one-node-deep depression with walkable rim on all four sides.
		snapshot.nodes[index({2, 1, 2})] = 1;
		snapshot.nodes[index({2, 0, 2})] = 2;

		const auto route = fm_mob_find_ground_path(snapshot);
		UASSERT(!route.empty() && route.front() == snapshot.start &&
				route.back() == snapshot.goal);
		UASSERT(std::find(route.begin(), route.end(), v3pos_t(2, 1, 2)) == route.end());

		const auto costs = fm_mob_find_ground_path_costs(snapshot, {snapshot.goal});
		UASSERT(costs.complete && costs.costs.size() == 1);
		UASSERT(costs.costs.front().cost > 8);
	}

	void testGroundPathBatch(IGameDef *gamedef)
	{
		DummyMap map(gamedef, {-2, -1, -2}, {2, 1, 2});
		map.fill({-2, -1, -2}, {2, 1, 2}, MapNode(CONTENT_AIR));
		for (pos_t z = -32; z <= 32; ++z)
			for (pos_t x = -32; x <= 32; ++x)
				map.setNode({x, 0, z}, MapNode(t_CONTENT_STONE));
		for (pos_t z = -4; z <= 4; ++z)
			for (pos_t y = 1; y <= 3; ++y)
				map.setNode({2, y, z}, MapNode(t_CONTENT_STONE));

		const v3pos_t start{0, 1, 0};
		const std::vector<v3pos_t> targets{{1, 1, 0}, {4, 1, 0}, {0, 1, 4}, {-4, 1, 0}};
		const auto batch =
				fm_mob_find_ground_paths(map, gamedef->ndef(), start, targets, 1, 2);
		UASSERT(batch && batch->size() == targets.size());
		for (std::size_t i = 0; i < targets.size(); ++i) {
			const auto single = fm_mob_find_ground_path(
					map, gamedef->ndef(), start, targets[i], 1, 2);
			UASSERT((*batch)[i] == !single.empty());
		}
		UASSERT((*batch)[0]);
		UASSERT(!(*batch)[1]);

		// A one-node ceiling is valid for a one-node body, but not a resident.
		map.setNode({1, 2, 0}, MapNode(t_CONTENT_STONE));
		const auto short_body = fm_mob_find_ground_path(
				map, gamedef->ndef(), start, {1, 1, 0}, 1, 2, {}, {}, 0.0f, {}, 1);
		const auto resident_body = fm_mob_find_ground_path(
				map, gamedef->ndef(), start, {1, 1, 0}, 1, 2, {}, {}, 0.0f, {}, 2);
		UASSERT(!short_body.empty());
		UASSERT(resident_body.empty());
		map.setNode({1, 2, 0}, MapNode(CONTENT_AIR));

		const auto first_reachable = fm_mob_find_ground_paths(
				map, gamedef->ndef(), start, targets, 1, 2, true);
		UASSERT(first_reachable && first_reachable->size() == 1 && (*first_reachable)[0]);
		const auto later_reachable = fm_mob_find_ground_paths(
				map, gamedef->ndef(), start, {targets[1], targets[0]}, 1, 2, true);
		UASSERT(later_reachable && later_reachable->size() == 2 &&
				!(*later_reachable)[0] && (*later_reachable)[1]);
		const auto toward_start = fm_mob_find_ground_paths_to(
				map, gamedef->ndef(), {targets[1], targets[0]}, start, 1, 2, true);
		UASSERT(toward_start && toward_start->size() == 2 && !(*toward_start)[0] &&
				(*toward_start)[1]);
		for (std::size_t i = 0; i < targets.size(); ++i) {
			const auto single = fm_mob_find_ground_path(
					map, gamedef->ndef(), targets[i], start, 1, 2);
			const auto batch = fm_mob_find_ground_paths_to(
					map, gamedef->ndef(), {targets[i]}, start, 1, 2);
			UASSERT(batch && batch->size() == 1 && (*batch)[0] == !single.empty());
		}
		UASSERT(!fm_mob_find_ground_paths(
				map, gamedef->ndef(), start, {{25, 1, 0}}, 1, 2));
		UASSERT(!fm_mob_find_ground_paths_to(
				map, gamedef->ndef(), {{25, 1, 0}}, start, 1, 2));
	}

	void testWaterPathCosts()
	{
		FmMobPathSnapshot snapshot;
		snapshot.min = {0, 0, 0};
		snapshot.size = {7, 3, 3};
		snapshot.profile = FmMobPathSnapshot::Profile::Water;
		snapshot.start = {3, 1, 1};
		snapshot.body_min = {0, 0, 0};
		snapshot.body_max = {0, 0, 0};
		snapshot.nodes.assign(7 * 3 * 3, 1);
		snapshot.currents.assign(snapshot.nodes.size(), {1, 0, 0});
		const auto forward = v3pos_t(6, 1, 1);
		const auto backward = v3pos_t(0, 1, 1);
		const auto current_costs =
				fm_mob_find_water_path_costs(snapshot, {forward, backward});
		UASSERT(current_costs.complete && current_costs.costs.size() == 2);
		const auto find_cost = [](const FmMobPathCostResult &result,
									   const v3pos_t &target) {
			return std::find_if(result.costs.begin(), result.costs.end(),
					[&](const auto &entry) { return entry.target == target; });
		};
		const auto forward_cost = find_cost(current_costs, forward);
		const auto backward_cost = find_cost(current_costs, backward);
		UASSERT(forward_cost != current_costs.costs.end());
		UASSERT(backward_cost != current_costs.costs.end());
		UASSERT(forward_cost->cost == 21 && backward_cost->cost == 27);

		snapshot.start = {0, 1, 1};
		snapshot.currents.clear();
		const auto goal = v3pos_t(6, 1, 1);
		const auto baseline = fm_mob_find_water_path_costs(snapshot, {goal});
		UASSERT(baseline.complete && baseline.costs.size() == 1);
		UASSERT(baseline.costs.front().cost == 48);
		snapshot.soft_costs.assign(snapshot.nodes.size(), 0);
		const auto index = [&snapshot](const v3pos_t &pos) {
			return static_cast<size_t>(((pos.Z - snapshot.min.Z) * snapshot.size.Y +
											   (pos.Y - snapshot.min.Y)) *
											   snapshot.size.X +
									   (pos.X - snapshot.min.X));
		};
		for (pos_t x = 1; x < 6; ++x)
			snapshot.soft_costs[index({x, 1, 1})] = 16;
		const auto avoided = fm_mob_find_water_path_costs(snapshot, {goal});
		UASSERT(avoided.complete && avoided.costs.size() == 1);
		UASSERT(avoided.costs.front().cost == 64);

		const auto exhausted = fm_mob_find_water_path_costs(snapshot, {goal}, nullptr, 0);
		UASSERT(!exhausted.complete && exhausted.costs.empty());
		auto invalid = snapshot;
		invalid.currents.assign(invalid.nodes.size(), {2, 0, 0});
		const auto rejected_current = fm_mob_find_water_path_costs(invalid, {goal});
		UASSERT(!rejected_current.complete && rejected_current.costs.empty());
		invalid = snapshot;
		invalid.soft_costs[index({1, 1, 1})] = 17;
		const auto rejected_cost = fm_mob_find_water_path_costs(invalid, {goal});
		UASSERT(!rejected_cost.complete && rejected_cost.costs.empty());
	}

	void testWaterSnapshot(IGameDef *gamedef)
	{
		auto *ndef = const_cast<NodeDefManager *>(gamedef->ndef());
		ContentFeatures flowing;
		flowing.name = "test:fm_mob_flowing_water";
		flowing.walkable = false;
		flowing.liquid_type = LIQUID_FLOWING;
		flowing.param_type_2 = CPT2_FLOWINGLIQUID;
		flowing.groups["water"] = 1;
		const content_t flowing_id = ndef->set(flowing.name, std::move(flowing));

		ContentFeatures avoided_water;
		avoided_water.name = "test:fm_mob_avoided_water";
		avoided_water.walkable = false;
		avoided_water.liquid_type = LIQUID_FLOWING;
		avoided_water.param_type_2 = CPT2_FLOWINGLIQUID;
		avoided_water.groups["water"] = 1;
		const content_t avoided_id =
				ndef->set(avoided_water.name, std::move(avoided_water));

		DummyMap map(gamedef, {-1, -1, -1}, {1, 1, 1});
		map.fill({-1, -1, -1}, {1, 1, 1}, MapNode(flowing_id, 0, 4));
		const v3pos_t start(0, 2, 0), forward(1, 2, 0), backward(-1, 2, 0);
		map.setNode(forward, MapNode(flowing_id, 0, 2));
		map.setNode({0, 2, 1}, MapNode(avoided_id, 0, 4));
		const auto snapshot = fm_mob_snapshot_water_targets(map, gamedef->ndef(), start,
				{forward, backward}, {0, 0, 0}, {0, 0, 0}, {}, {avoided_id}, 2.0f);
		UASSERT(snapshot.profile == FmMobPathSnapshot::Profile::Water);
		const auto index = [&snapshot](const v3pos_t &pos) {
			return static_cast<size_t>(((pos.Z - snapshot.min.Z) * snapshot.size.Y +
											   (pos.Y - snapshot.min.Y)) *
											   snapshot.size.X +
									   (pos.X - snapshot.min.X));
		};
		UASSERT(snapshot.nodes[index(start)] == 1);
		const std::array<signed char, 3> expected_current{1, 0, 0};
		UASSERT(snapshot.currents[index(start)] == expected_current);
		UASSERT(snapshot.soft_costs[index({0, 2, 1})] == 4);
		const auto costs = fm_mob_find_water_path_costs(snapshot, {forward, backward});
		UASSERT(costs.complete && costs.costs.size() == 2);
		const auto forward_cost = std::find_if(costs.costs.begin(), costs.costs.end(),
				[&](const auto &entry) { return entry.target == forward; });
		const auto backward_cost = std::find_if(costs.costs.begin(), costs.costs.end(),
				[&](const auto &entry) { return entry.target == backward; });
		UASSERT(forward_cost != costs.costs.end() && forward_cost->cost == 7);
		UASSERT(backward_cost != costs.costs.end() && backward_cost->cost == 9);

		// A target is rejected if the full mob footprint includes air, even
		// when its center node is water and a centerline route exists.
		map.setNode({2, 2, 0}, MapNode(CONTENT_AIR));
		const auto blocked_footprint = fm_mob_snapshot_water_path(
				map, gamedef->ndef(), start, forward, {0, 0, 0}, {1, 0, 0});
		const auto footprint_cost =
				fm_mob_find_water_path_costs(blocked_footprint, {forward});
		UASSERT(footprint_cost.complete && footprint_cost.costs.empty());
	}

	void testShallowGroundWaterSupport(IGameDef *gamedef)
	{
		auto *ndef = const_cast<NodeDefManager *>(gamedef->ndef());
		ContentFeatures floor;
		floor.name = "test:fm_mob_water_floor";
		floor.walkable = true;
		floor.liquid_type = LIQUID_NONE;
		const content_t floor_id = ndef->set(floor.name, std::move(floor));

		ContentFeatures water;
		water.name = "test:fm_mob_shallow_flowing_water";
		water.walkable = false;
		water.liquid_type = LIQUID_FLOWING;
		water.param_type_2 = CPT2_LEVELED;
		water.groups["water"] = 1;
		const content_t water_id = ndef->set(water.name, std::move(water));

		DummyMap map(gamedef, {-1, 0, 0}, {1, 2, 0});
		map.fill({-1, 0, 0}, {1, 2, 0}, MapNode(CONTENT_AIR));
		for (pos_t x = -1; x <= 1; ++x)
			map.setNode({x, 0, 0}, MapNode(floor_id));
		const v3pos_t water_pos(0, 1, 0);
		const MapNode shallow(water_id, 0, 8);
		map.setNode(water_pos, shallow);
		const ContentFeatures &shallow_def = ndef->get(shallow);
		UASSERT(fm_mob_sao_detail::mobIsShallowGroundWater(
				map, water_pos, shallow, shallow_def));
		const auto shallow_path = fm_mob_snapshot_ground_path(
				map, ndef, v3pos_t(-1, 1, 0), v3pos_t(1, 1, 0), 0, 0);
		const auto shallow_route = fm_mob_find_ground_path(shallow_path);
		UASSERT(!shallow_route.empty());
		UASSERT(std::find(shallow_route.begin(), shallow_route.end(), water_pos) !=
				shallow_route.end());

		ContentFeatures source;
		source.name = "test:fm_mob_shallow_source_water";
		source.walkable = false;
		source.liquid_type = LIQUID_SOURCE;
		source.param_type_2 = CPT2_FLOWINGLIQUID;
		source.groups["water"] = 1;
		source.liquid_alternative_flowing_id = water_id;
		const content_t source_id = ndef->set(source.name, std::move(source));
		const MapNode source_water(source_id);
		UASSERT(source_water.getLevel(ndef) == 8);
		map.setNode(water_pos, source_water);
		UASSERT(fm_mob_sao_detail::mobIsShallowGroundWater(
				map, water_pos, source_water, ndef->get(source_water)));
		const auto source_path = fm_mob_snapshot_ground_path(
				map, ndef, v3pos_t(-1, 1, 0), v3pos_t(1, 1, 0), 0, 0);
		const auto source_route = fm_mob_find_ground_path(source_path);
		UASSERT(std::find(source_route.begin(), source_route.end(), water_pos) !=
				source_route.end());
		map.setNode(water_pos, shallow);

		const MapNode zero_param2(water_id, 0, 0);
		UASSERT(zero_param2.getLevel(ndef) == 1);
		UASSERT(fm_mob_sao_detail::mobIsShallowGroundWater(
				map, water_pos, zero_param2, ndef->get(zero_param2)));
		map.setNode(water_pos, zero_param2);
		const auto zero_param2_path = fm_mob_snapshot_ground_path(
				map, ndef, v3pos_t(-1, 1, 0), v3pos_t(1, 1, 0), 0, 0);
		UASSERT(!fm_mob_find_ground_path(zero_param2_path).empty());

		const MapNode deep(water_id, 0, 9);
		UASSERT(!fm_mob_sao_detail::mobIsShallowGroundWater(
				map, water_pos, deep, ndef->get(deep)));
		map.setNode(water_pos, deep);
		const auto deep_path = fm_mob_snapshot_ground_path(
				map, ndef, v3pos_t(-1, 1, 0), v3pos_t(1, 1, 0), 0, 0);
		UASSERT(fm_mob_find_ground_path(deep_path).empty());
		map.setNode(water_pos, shallow);
		map.setNode({0, 0, 0}, MapNode(CONTENT_AIR));
		UASSERT(!fm_mob_sao_detail::mobIsShallowGroundWater(
				map, water_pos, shallow, shallow_def));
	}

	void testGroundSegmentProjection()
	{
		const auto check = [](const v3pos_t &start, const v3pos_t &goal) {
			v3pos_t segment;
			UASSERT(fm_mob_project_ground_segment(start, goal, segment));
			const auto max_axis_distance = [](const v3pos_t &a, const v3pos_t &b) {
				return std::max({std::abs(static_cast<s64>(a.X) - b.X),
						std::abs(static_cast<s64>(a.Y) - b.Y),
						std::abs(static_cast<s64>(a.Z) - b.Z)});
			};
			UASSERT(max_axis_distance(start, segment) <= FM_MOB_GROUND_SEGMENT_AXIS);
			UASSERT(max_axis_distance(segment, goal) < max_axis_distance(start, goal));
			v3pos_t repeated;
			UASSERT(fm_mob_project_ground_segment(start, goal, repeated));
			UASSERT(repeated == segment);
		};

		check({0, 0, 0}, {100, 20, -50});
		check({-100, 40, 75}, {-20, 5, -10});
		check({std::numeric_limits<pos_t>::min() + 1, 0, 0},
				{std::numeric_limits<pos_t>::max() - 1, 0, 0});
		v3pos_t segment;
		UASSERT(!fm_mob_project_ground_segment(
				{0, 0, 0}, {FM_MOB_GROUND_SEGMENT_AXIS, 0, 0}, segment));
	}

	void testDetourAndBounds(IGameDef *gamedef)
	{
		auto *ndef = const_cast<NodeDefManager *>(gamedef->ndef());
		ContentFeatures lava_marker;
		lava_marker.name = "test:fm_mob_nondamaging_lava";
		lava_marker.walkable = false;
		lava_marker.groups["lava"] = 1;
		const content_t lava_marker_id =
				ndef->set(lava_marker.name, std::move(lava_marker));
		DummyMap map(gamedef, {-1, -1, -1}, {1, 1, 1});
		map.fill({-1, -1, -1}, {1, 1, 1}, MapNode(CONTENT_AIR));
		for (pos_t x = -10; x <= 10; ++x)
			for (pos_t z = -10; z <= 10; ++z)
				map.setNode({x, 0, z}, MapNode(t_CONTENT_STONE));
		for (pos_t z = -2; z <= 2; ++z)
			map.setNode({0, 1, z}, MapNode(t_CONTENT_STONE));
		const v3pos_t start(-4, 1, 0), goal(4, 1, 0);
		const auto path = fm_mob_find_ground_path(map, gamedef->ndef(), start, goal);
		UASSERT(!path.empty());
		UASSERT(path.front() == start && path.back() == goal);
		bool detoured = false;
		for (const v3pos_t &point : path) {
			UASSERT(map.getNodeTry(point).getContent() != t_CONTENT_STONE);
			detoured |= point.Z < -2 || point.Z > 2;
		}
		UASSERT(detoured);
		const auto snapshot =
				fm_mob_snapshot_ground_path(map, gamedef->ndef(), start, goal, 0, 0);
		map.setNode({-3, 1, 0}, MapNode(lava_marker_id));
		const auto hazard_snapshot =
				fm_mob_snapshot_ground_path(map, gamedef->ndef(), start, goal, 0, 0);
		const v3pos_t hazard_offset = v3pos_t(-3, 1, 0) - hazard_snapshot.min;
		const size_t hazard_index =
				(hazard_offset.Z * hazard_snapshot.size.Y + hazard_offset.Y) *
						hazard_snapshot.size.X +
				hazard_offset.X;
		UASSERT(hazard_snapshot.nodes[hazard_index] == 0);
		map.setNode({-3, 1, 0}, MapNode(CONTENT_AIR));
		FmMobWorkerPool inline_pool(0), worker_pool(2);
		const auto inline_path = inline_pool.findPath(snapshot).get();
		UASSERT(!inline_path.empty());
		UASSERT(inline_path.front() == start && inline_path.back() == goal);
		UASSERT(worker_pool.findPath(snapshot).get() == inline_path);
		auto low_ceiling = snapshot;
		low_ceiling.clearance = 2;
		for (pos_t z = 0; z < low_ceiling.size.Z; ++z)
			for (pos_t x = 0; x < low_ceiling.size.X; ++x) {
				const pos_t y = 2 - low_ceiling.min.Y;
				low_ceiling.nodes[(z * low_ceiling.size.Y + y) * low_ceiling.size.X + x] =
						2;
			}
		UASSERT(worker_pool.findPath(low_ceiling).get().empty());
		bool budget_exceeded = false;
		try {
			fm_mob_find_ground_path(snapshot, nullptr, 1);
		} catch (const FmMobPathBudgetExceeded &) {
			budget_exceeded = true;
		}
		UASSERT(budget_exceeded);
		auto cancelled = std::make_shared<std::atomic_bool>(true);
		UASSERT(inline_pool.findPath(snapshot, cancelled).get().empty());
		UASSERT(worker_pool.findPath(snapshot, cancelled).get().empty());
		cancelled->store(false);
		UASSERT(worker_pool.findPath(snapshot, cancelled).get() == inline_path);
		map.setNode(start, MapNode(t_CONTENT_WATER));
		UASSERT(worker_pool
						.findPath(fm_mob_snapshot_ground_path(
								map, gamedef->ndef(), start, goal, 0, 0))
						.get()
						.empty());
		map.setNode(start, MapNode(t_CONTENT_LAVA));
		UASSERT(inline_pool
						.findPath(fm_mob_snapshot_ground_path(
								map, gamedef->ndef(), start, goal, 0, 0))
						.get()
						.empty());
		auto invalid = snapshot;
		invalid.nodes.pop_back();
		UASSERT(inline_pool.findPath(invalid).get().empty());
		invalid = snapshot;
		invalid.size.X = -1;
		UASSERT(worker_pool.findPath(invalid).get().empty());
		invalid = snapshot;
		invalid.max_jump = 5;
		UASSERT(worker_pool.findPath(invalid).get().empty());
		invalid = snapshot;
		invalid.nodes[0] = 3;
		UASSERT(worker_pool.findPath(invalid).get().empty());
		invalid = snapshot;
		invalid.min.X = std::numeric_limits<pos_t>::max();
		UASSERT(inline_pool.findPath(invalid).get().empty());
		map.setNode(start, MapNode(t_CONTENT_STONE));
		UASSERT(worker_pool.findPath(snapshot).get() == inline_path);
		UASSERT(fm_mob_find_ground_path(
				fm_mob_snapshot_ground_path(map, gamedef->ndef(), start, goal, 0, 0))
						.empty());
		map.setNode(start, MapNode(CONTENT_AIR));
		UASSERT(fm_mob_find_ground_path(map, gamedef->ndef(), start, {40, 1, 0}).empty());
		UASSERT(fm_mob_find_ground_path(map, gamedef->ndef(), start, {4, 2, 0}).empty());
		const pos_t edge = std::numeric_limits<s16>::max();
		UASSERT(fm_mob_find_ground_path(map, gamedef->ndef(), {edge, 1, 0}, goal)
						.empty());
		UASSERT(fm_mob_find_ground_path(map, gamedef->ndef(), start, {4, 1, 30}).empty());

		// A raised platform is reachable only when one-node jumps are enabled.
		for (pos_t x = -10; x <= 10; ++x)
			for (pos_t z = -10; z <= 10; ++z)
				map.setNode({x, 1, z}, MapNode(x >= 0 ? t_CONTENT_STONE : CONTENT_AIR));
		const v3pos_t lower(-2, 1, 0), upper(2, 2, 0);
		UASSERT(fm_mob_find_ground_path(map, gamedef->ndef(), lower, upper).empty());
		const auto climbing =
				fm_mob_find_ground_path(map, gamedef->ndef(), lower, upper, 1);
		UASSERT(!climbing.empty());
		UASSERT(climbing.front() == lower && climbing.back() == upper);
		UASSERT(!worker_pool
						 .findPath(fm_mob_snapshot_ground_path(
								 map, gamedef->ndef(), lower, upper, 1, 0))
						 .get()
						 .empty());
		UASSERT(fm_mob_find_ground_path(map, gamedef->ndef(), lower, upper, 5).empty());
		UASSERT(fm_mob_find_ground_path(map, gamedef->ndef(), upper, lower, 1).empty());
		const auto descending =
				fm_mob_find_ground_path(map, gamedef->ndef(), upper, lower, 0, 1);
		UASSERT(!descending.empty());
		UASSERT(descending.front() == upper && descending.back() == lower);
		UASSERT(!worker_pool
						 .findPath(fm_mob_snapshot_ground_path(
								 map, gamedef->ndef(), upper, lower, 0, 1))
						 .get()
						 .empty());
		const auto higher_drop_limit =
				fm_mob_find_ground_path(map, gamedef->ndef(), upper, lower, 0, 5);
		UASSERT(!higher_drop_limit.empty());
		UASSERT(higher_drop_limit.front() == upper && higher_drop_limit.back() == lower);

		// The endpoints fit, but the overhead block prevents the transition.
		FmMobPathSnapshot transition;
		transition.min = {0, 0, 0};
		transition.size = {2, 6, 1};
		transition.nodes.assign(12, 1);
		transition.nodes[0] = 2;
		transition.nodes[3] = 2;
		transition.nodes[6] = 2;
		transition.start = {0, 1, 0};
		transition.goal = {1, 2, 0};
		transition.max_jump = 1;
		transition.clearance = 2;
		UASSERT(worker_pool.findPath(transition).get().empty());
		std::swap(transition.start, transition.goal);
		transition.max_jump = 0;
		transition.max_drop = 1;
		UASSERT(worker_pool.findPath(transition).get().empty());
		transition.nodes[6] = 1;
		UASSERT(!worker_pool.findPath(transition).get().empty());
	}
};

static TestFmMobPath g_test_instance;
