#include "test.h"

#include "mapgen/earth/fm_entry_turn.h"

#include <set>
#include <utility>

class TestFmArnisEntryTurn : public TestBase
{
public:
	TestFmArnisEntryTurn() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmArnisEntryTurn"; }
	void runTests(IGameDef *) override
	{
		TEST(testOccupiedColumnsBeatTheNearestAnchor);
		TEST(testNearestWholeOffsetWinsWithoutOverlap);
		TEST(testEqualCostsHaveStableLexicographicTieBreak);
	}

	void testOccupiedColumnsBeatTheNearestAnchor()
	{
		const std::set<arnis::landmarks::detail::EntryColumn> taken{{0, 0}};
		const std::set<arnis::landmarks::detail::EntryColumn> columns{{0, 0}};
		UASSERT(arnis::landmarks::detail::apart_drawing_columns(
						taken, columns, {0.49, 0.0}) == std::pair(1, 0));
	}

	void testNearestWholeOffsetWinsWithoutOverlap()
	{
		const std::set<arnis::landmarks::detail::EntryColumn> taken;
		const std::set<arnis::landmarks::detail::EntryColumn> columns{{0, 0}};
		UASSERT(arnis::landmarks::detail::apart_drawing_columns(
						taken, columns, {0.61, -0.62}) == std::pair(1, -1));
	}

	void testEqualCostsHaveStableLexicographicTieBreak()
	{
		const std::set<arnis::landmarks::detail::EntryColumn> taken;
		const std::set<arnis::landmarks::detail::EntryColumn> columns{{0, 0}};
		UASSERT(arnis::landmarks::detail::apart_drawing_columns(
						taken, columns, {0.5, 0.5}) == std::pair(0, 0));
	}
};

static TestFmArnisEntryTurn g_test_fm_arnis_entry_turn;
