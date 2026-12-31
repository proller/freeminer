#include "test.h"

#include "mapgen/earth/arnis-cpp/src/block_definitions.h"
#include "mapgen/earth/arnis-cpp/src/fm_bridge_supports.h"
#include "mapgen/earth/arnis_world_editor.h"

#include <initializer_list>
#include <utility>

namespace
{
arnis::tags_t tags(std::initializer_list<std::pair<const char *, const char *>> values)
{
	arnis::tags_t out;
	for (const auto &[key, value] : values)
		out.emplace(key, value);
	return out;
}
} // namespace

class TestFmArnisBridgeSupports : public TestBase
{
public:
	TestFmArnisBridgeSupports() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmArnisBridgeSupports"; }
	void runTests(IGameDef *) override
	{
		TEST(testEmptyBuildingColourDoesNotFallBackToColour);
	}

	void testEmptyBuildingColourDoesNotFallBackToColour()
	{
		arnis::WorldEditor editor;
		editor.enable_standalone_storage();
		const std::vector<std::pair<int, int>> cells{{10, 10}};
		arnis::fm_bridge_supports::generate(editor,
				tags({{"bridge:support", "pier"}, {"building:colour", ""},
						{"colour", "#ffffff"}}),
				cells, -2, 3, false, true, nullptr, nullptr);

		UASSERT(editor.get_block_absolute(10, -1, 10) ==
				arnis::block_definitions::LIGHT_GRAY_CONCRETE);
		UASSERT(editor.get_block_absolute(10, 0, 10) ==
				arnis::block_definitions::POLISHED_ANDESITE);
		UASSERT(editor.get_block_absolute(10, 1, 10) ==
				arnis::block_definitions::SMOOTH_STONE);
	}
};

static TestFmArnisBridgeSupports g_test_fm_arnis_bridge_supports;
