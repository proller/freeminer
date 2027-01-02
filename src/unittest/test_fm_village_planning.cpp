// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "test.h"
#include "server/fm_village_planning.h"

#include <limits>

using namespace fm_village_planning;

class TestFmVillagePlanning : public TestBase
{
public:
	TestFmVillagePlanning() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmVillagePlanning"; }
	void runTests(IGameDef *) override
	{
		TEST(testUniformSubstitute);
		TEST(testMixedStockAndSharedBudget);
		TEST(testFixedStepsStayDistinct);
		TEST(testPadFallback);
		TEST(testPadSafetyAndBounds);
	}

private:
	void testUniformSubstitute()
	{
		const std::vector<MaterialStep> steps(3, {"wall", "game:cobble"});
		const auto plan =
				select_materials(steps, {{"wall", {"game:cobble", "game:stonebrick"}}},
						{{"game:cobble", 1}, {"game:stonebrick", 3}});
		UASSERT(plan.complete);
		UASSERT(plan.items.size() == 3);
		UASSERT(plan.bill.at("game:stonebrick") == 3);
		UASSERT(plan.bill.find("game:cobble") == plan.bill.end());
	}

	void testMixedStockAndSharedBudget()
	{
		std::vector<MaterialStep> steps(3, {"wall", "game:cobble"});
		steps.push_back({"roof", "game:cobble"});
		const auto plan = select_materials(steps,
				{{"wall", {"game:cobble", "game:stonebrick", "game:wood"}},
						{"roof", {"game:cobble", "game:stonebrick"}}},
				{{"game:cobble", 2}, {"game:stonebrick", 1}, {"game:wood", 2}});
		UASSERT(plan.complete);
		UASSERT(plan.items.size() == steps.size());
		UASSERT(plan.bill.at("game:cobble") == 2);
		UASSERT(plan.bill.at("game:stonebrick") == 1);
		UASSERT(plan.bill.at("game:wood") == 1);
		const auto missing = select_materials(steps,
				{{"wall", {"game:cobble"}}, {"roof", {"game:cobble"}}},
				{{"game:cobble", 2}});
		UASSERT(!missing.complete);
		UASSERT(missing.items.empty());
		UASSERT(missing.bill.empty());
	}

	void testFixedStepsStayDistinct()
	{
		const auto plan = select_materials({{"", "game:door"}, {"", "game:bed"}}, {},
				{{"game:door", 1}, {"game:bed", 1}});
		UASSERT(plan.complete);
		UASSERT(plan.items.size() == 2);
		UASSERT(plan.items[0] == "game:door");
		UASSERT(plan.items[1] == "game:bed");
	}

	void testPadFallback()
	{
		std::vector<PadColumn> columns;
		for (pos_t x = 0; x < 4; ++x) {
			columns.push_back({{x, 0, 0}, static_cast<pos_t>(x == 0 ? 1 : -1), true, true,
					true, "game:soil", 0});
		}
		const auto plan = select_pad({10, 3, 5}, columns, {4, 3, 16});
		UASSERT(plan);
		UASSERT(plan->grade == 0);
		UASSERT(plan->cuts.size() == 1);
		UASSERT(plan->cuts[0].pos == v3pos_t(10, 1, 5));
		UASSERT(plan->fills.size() == 3);
		UASSERT(plan->fills.front() == v3pos_t(11, 0, 5));
		UASSERT(plan->fills.back() == v3pos_t(13, 0, 5));
		UASSERT(plan->origin == v3pos_t(10, 1, 5));
	}

	void testPadSafetyAndBounds()
	{
		PadColumn column{{0, 0, 0}, -1, true, true, true, "game:soil", 0};
		UASSERT(!select_pad({0, 1, 0}, {column}, {0, 0, 1}));
		column.top = 8;
		UASSERT(!select_pad({0, 1, 0}, {column}, {4, 3, 16}));
		column.top = -2;
		const auto deep = select_pad({0, 1, 0}, {column}, {0, 1, 1});
		UASSERT(!deep);
		const auto filled = select_pad({0, 1, 0}, {column}, {0, 3, 4});
		UASSERT(filled);
		UASSERT(filled->fills.size() == 2);
		UASSERT(filled->fills.front().Y == -1);
		UASSERT(filled->fills.back().Y == 0);
		column.valid = false;
		UASSERT(!select_pad({0, 1, 0}, {column}, {4, 3, 16}));
	}
};

static TestFmVillagePlanning g_test_instance;
