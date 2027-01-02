// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "test.h"
#include "server/fm_village_layout.h"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

using namespace fm_village_layout;

class TestFmVillageLayout : public TestBase
{
public:
	TestFmVillageLayout() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmVillageLayout"; }
	void runTests(IGameDef *) override
	{
		TEST(testAsymmetricFourTurns);
		TEST(testOriginShiftIndexAndOrder);
		TEST(testMaximumCandidateCount);
		TEST(testNoReflection);
		TEST(testInvalidInputsAndRotations);
		TEST(testVariantSingletonEquivalence);
		TEST(testVariantGeometryOrderAndIdenticalOrigins);
		TEST(testVariantCandidateLimit);
		TEST(testInvalidVariants);
	}

private:
	static LayoutInput valid_input()
	{
		LayoutInput input;
		input.origins = {{0, 0, 0}};
		input.positions = {{2, 0, 1}};
		input.entrance = {3, 0, 2};
		return input;
	}

	static LayoutVariantsInput valid_variants_input()
	{
		LayoutVariantsInput input;
		input.origins = {{0, 0, 0}};
		input.variants.push_back({"house-1_a", {{2, 0, 1}}, {3, 0, 2}});
		return input;
	}

	static void check_bounds(const LayoutBounds &actual, const LayoutBounds &expected)
	{
		UASSERT(actual.min_x == expected.min_x);
		UASSERT(actual.min_y == expected.min_y);
		UASSERT(actual.min_z == expected.min_z);
		UASSERT(actual.max_x == expected.max_x);
		UASSERT(actual.max_y == expected.max_y);
		UASSERT(actual.max_z == expected.max_z);
	}

	static void check_geometry(const LayoutCandidate &candidate, int rotation,
			const LayoutBounds &bounds, const std::vector<v3pos_t> &floor,
			const v3pos_t &entrance)
	{
		UASSERT(candidate.rotation == rotation);
		check_bounds(candidate.bounds, bounds);
		UASSERT(candidate.floor == floor);
		UASSERT(candidate.entrance == entrance);
	}

	static void check_same_layout(const LayoutCandidate &a, const LayoutCandidate &b)
	{
		UASSERT(a.origin == b.origin);
		UASSERT(a.origin_index == b.origin_index);
		UASSERT(a.rotation == b.rotation);
		check_bounds(a.bounds, b.bounds);
		UASSERT(a.floor == b.floor);
		UASSERT(a.entrance == b.entrance);
	}

	void testAsymmetricFourTurns()
	{
		LayoutInput input;
		input.origins = {{9, 7, -5}};
		input.positions = {{1, 0, 2}, {-2, 0, 1}, {1, 0, 2}, {3, 1, -1}, {0, 0, 0}};
		input.entrance = {4, 0, -2};
		const auto candidates = compile_layout(input);
		UASSERT(candidates);
		UASSERT(candidates->size() == 4);

		check_geometry((*candidates)[0], 0, {-2, 0, -1, 3, 1, 2},
				{{-2, 0, 1}, {0, 0, 0}, {1, 0, 2}}, {4, 0, -2});
		check_geometry((*candidates)[1], 90, {-2, 0, -2, 1, 1, 3},
				{{-2, 0, 1}, {-1, 0, -2}, {0, 0, 0}}, {2, 0, 4});
		check_geometry((*candidates)[2], 180, {-3, 0, -2, 2, 1, 1},
				{{-1, 0, -2}, {0, 0, 0}, {2, 0, -1}}, {-4, 0, 2});
		check_geometry((*candidates)[3], 270, {-1, 0, -3, 2, 1, 2},
				{{0, 0, 0}, {1, 0, 2}, {2, 0, -1}}, {-2, 0, -4});
		for (const auto &candidate : *candidates) {
			UASSERT(candidate.origin == input.origins[0]);
			UASSERT(candidate.origin_index == 1);
			// The duplicate step contributes only one floor offset per rotation.
			UASSERT(candidate.floor.size() == 3);
		}
	}

	void testOriginShiftIndexAndOrder()
	{
		LayoutInput input;
		input.origins = {{100, 20, -40}, {-7, 64, 9}, {100, 20, -40}};
		input.positions = {{2, -64, 1}, {-3, 64, -2}};
		input.entrance = {4, 0, -2};
		input.rotations = {270, 0};
		const auto candidates = compile_layout(input);
		UASSERT(candidates);
		UASSERT(candidates->size() == 6);
		const std::array<int, 2> rotations{{270, 0}};
		for (std::size_t origin = 0; origin < input.origins.size(); ++origin) {
			for (std::size_t rotation = 0; rotation < rotations.size(); ++rotation) {
				const auto &candidate =
						(*candidates)[origin * rotations.size() + rotation];
				UASSERT(candidate.origin == input.origins[origin]);
				UASSERT(candidate.origin_index == origin + 1);
				UASSERT(candidate.rotation == rotations[rotation]);
				const auto &first_origin = (*candidates)[rotation];
				check_bounds(candidate.bounds, first_origin.bounds);
				UASSERT(candidate.floor == first_origin.floor);
				UASSERT(candidate.entrance == first_origin.entrance);
			}
		}
	}

	void testMaximumCandidateCount()
	{
		LayoutInput input = valid_input();
		input.origins.clear();
		for (std::size_t i = 0; i < MAX_ORIGINS; ++i)
			input.origins.emplace_back(static_cast<pos_t>(i), -static_cast<pos_t>(i),
					static_cast<pos_t>(2 * i));
		input.positions = {{64, 64, 64}, {-64, -64, -64}};
		input.entrance = {-64, 64, -64};
		const auto candidates = compile_layout(input);
		UASSERT(candidates);
		UASSERT(candidates->size() == MAX_ORIGINS * MAX_ROTATIONS);
		const std::array<int, 4> rotations{{0, 90, 180, 270}};
		for (std::size_t i = 0; i < candidates->size(); ++i) {
			const auto &candidate = (*candidates)[i];
			UASSERT(candidate.origin == input.origins[i / rotations.size()]);
			UASSERT(candidate.origin_index == i / rotations.size() + 1);
			UASSERT(candidate.rotation == rotations[i % rotations.size()]);
			UASSERT(candidate.floor.empty());
		}
	}

	void testNoReflection()
	{
		const auto candidates = compile_layout(valid_input());
		UASSERT(candidates);
		UASSERT(candidates->size() == 4);
		const std::array<v3pos_t, 4> floors{{
				{2, 0, 1},
				{-1, 0, 2},
				{-2, 0, -1},
				{1, 0, -2},
		}};
		const std::array<v3pos_t, 4> entrances{{
				{3, 0, 2},
				{-2, 0, 3},
				{-3, 0, -2},
				{2, 0, -3},
		}};
		for (std::size_t i = 0; i < candidates->size(); ++i) {
			UASSERT((*candidates)[i].floor == std::vector<v3pos_t>{floors[i]});
			UASSERT((*candidates)[i].entrance == entrances[i]);
		}
	}

	void testInvalidInputsAndRotations()
	{
		LayoutInput input = valid_input();
		input.origins.clear();
		UASSERT(!compile_layout(input));
		input = valid_input();
		input.origins.resize(MAX_ORIGINS + 1);
		UASSERT(!compile_layout(input));
		input = valid_input();
		input.positions.clear();
		UASSERT(!compile_layout(input));
		input = valid_input();
		input.positions.resize(MAX_POSITIONS + 1);
		UASSERT(!compile_layout(input));
		input = valid_input();
		input.positions[0].Y = -LOCAL_LIMIT - 1;
		UASSERT(!compile_layout(input));
		input = valid_input();
		input.entrance.X = LOCAL_LIMIT + 1;
		UASSERT(!compile_layout(input));
		input = valid_input();
		input.rotations.clear();
		UASSERT(!compile_layout(input));
		input = valid_input();
		input.rotations.resize(MAX_ROTATIONS + 1, 0);
		UASSERT(!compile_layout(input));
		for (const int rotation : {45, -90, 360}) {
			input = valid_input();
			input.rotations = {rotation};
			UASSERT(!compile_layout(input));
		}
		input = valid_input();
		input.rotations = {0, 90, 90};
		UASSERT(!compile_layout(input));
	}

	void testVariantSingletonEquivalence()
	{
		LayoutInput single = valid_input();
		single.origins = {{8, 2, -3}, {-4, 9, 6}};
		single.rotations = {270, 0};
		const auto original = compile_layout(single);
		UASSERT(original);

		LayoutVariantsInput variants;
		variants.origins = single.origins;
		variants.variants.push_back({"single_house", single.positions, single.entrance});
		variants.rotations = single.rotations;
		const auto compiled = compile_layout_variants(variants);
		UASSERT(compiled);
		UASSERT(compiled->size() == original->size());
		for (std::size_t i = 0; i < original->size(); ++i) {
			check_same_layout((*original)[i], (*compiled)[i]);
			UASSERT((*compiled)[i].variant_id == "single_house");
		}
	}

	void testVariantGeometryOrderAndIdenticalOrigins()
	{
		LayoutVariantsInput input;
		input.origins = {{8, 4, -3}, {8, 4, -3}};
		input.rotations = {90, 0};
		input.variants.push_back({"ordinary_house", {{0, 0, 0}, {3, 0, 3}}, {3, 0, 0}});
		input.variants.push_back(
				{"stair-house-2", {{0, 0, 0}, {1, 0, 0}, {-1, -1, 1}}, {-1, -1, 1}});
		const auto candidates = compile_layout_variants(input);
		UASSERT(candidates);
		UASSERT(candidates->size() == 8);

		for (std::size_t origin = 0; origin < input.origins.size(); ++origin) {
			const std::size_t base = origin * 4;
			for (std::size_t i = 0; i < 4; ++i) {
				const auto &candidate = (*candidates)[base + i];
				UASSERT(candidate.origin == input.origins[origin]);
				UASSERT(candidate.origin_index == origin + 1);
			}
			check_geometry((*candidates)[base], 90, {-3, 0, 0, 0, 0, 3},
					{{-3, 0, 3}, {0, 0, 0}}, {0, 0, 3});
			UASSERT((*candidates)[base].variant_id == "ordinary_house");
			check_geometry((*candidates)[base + 1], 0, {0, 0, 0, 3, 0, 3},
					{{0, 0, 0}, {3, 0, 3}}, {3, 0, 0});
			UASSERT((*candidates)[base + 1].variant_id == "ordinary_house");
			check_geometry((*candidates)[base + 2], 90, {-1, -1, -1, 0, 0, 1},
					{{0, 0, 0}, {0, 0, 1}}, {-1, -1, -1});
			UASSERT((*candidates)[base + 2].variant_id == "stair-house-2");
			check_geometry((*candidates)[base + 3], 0, {-1, -1, 0, 1, 0, 1},
					{{0, 0, 0}, {1, 0, 0}}, {-1, -1, 1});
			UASSERT((*candidates)[base + 3].variant_id == "stair-house-2");
		}
		UASSERT((*candidates)[0].origin == (*candidates)[2].origin);
		UASSERT((*candidates)[0].origin == (*candidates)[4].origin);
		UASSERT((*candidates)[0].floor != (*candidates)[2].floor);
	}

	void testVariantCandidateLimit()
	{
		LayoutVariantsInput input = valid_variants_input();
		input.origins.clear();
		for (std::size_t i = 0; i < MAX_ORIGINS; ++i)
			input.origins.emplace_back(static_cast<pos_t>(i), 0, 0);
		input.variants.push_back({"house-2_b", {{0, 0, 0}}, {0, 0, 0}});
		input.rotations = {0, 90};
		const auto candidates = compile_layout_variants(input);
		UASSERT(candidates);
		UASSERT(candidates->size() == MAX_CANDIDATES);
		const std::array<int, 4> rotations{{0, 90, 0, 90}};
		const std::array<const char *, 4> ids{{
				"house-1_a",
				"house-1_a",
				"house-2_b",
				"house-2_b",
		}};
		for (std::size_t i = 0; i < candidates->size(); ++i) {
			UASSERT((*candidates)[i].origin_index == i / 4 + 1);
			UASSERT((*candidates)[i].rotation == rotations[i % 4]);
			UASSERT((*candidates)[i].variant_id == ids[i % 4]);
		}

		input.rotations = {0, 90, 180, 270};
		UASSERT(!compile_layout_variants(input));
	}

	void testInvalidVariants()
	{
		LayoutVariantsInput input = valid_variants_input();
		input.variants.clear();
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.variants.resize(MAX_VARIANTS + 1, input.variants.front());
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.variants.push_back(input.variants.front());
		UASSERT(!compile_layout_variants(input));

		for (const std::string &id : {std::string(), std::string(65, 'a'),
					 std::string("bad id"), std::string("bad.id"), std::string("bad/id"),
					 std::string("bad:id"), std::string("\x80", 1),
					 std::string("bad\0id", 6)}) {
			input = valid_variants_input();
			input.variants.front().id = id;
			UASSERT(!compile_layout_variants(input));
		}
		input = valid_variants_input();
		input.variants.front().id = std::string(64, 'Z');
		UASSERT(compile_layout_variants(input));
		input.variants.front().id = "Az09_-";
		UASSERT(compile_layout_variants(input));

		input = valid_variants_input();
		input.variants.front().positions.clear();
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.variants.front().positions.resize(MAX_POSITIONS + 1);
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.variants.front().positions.front().X = LOCAL_LIMIT + 1;
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.variants.front().entrance.Z = -LOCAL_LIMIT - 1;
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.origins.clear();
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.origins.resize(MAX_ORIGINS + 1);
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.rotations.clear();
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.rotations = {0, 90, 90};
		UASSERT(!compile_layout_variants(input));
		input = valid_variants_input();
		input.rotations = {45};
		UASSERT(!compile_layout_variants(input));
	}
};

static TestFmVillageLayout g_test_instance;
