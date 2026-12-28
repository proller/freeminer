#include "test.h"

#include "mapgen/earth/arnis-cpp/src/block_definitions.h"
#include "mapgen/earth/arnis-cpp/src/element_processing/bridges.h"
#include "mapgen/earth/arnis-cpp/src/element_processing/power.h"
#include "mapgen/earth/arnis_world_editor.h"

class TestFmArnisPower : public TestBase
{
public:
	TestFmArnisPower() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmArnisPower"; }
	void runTests(IGameDef *) override { TEST(testWireSagsOverFlatGround); }

	void testWireSagsOverFlatGround()
	{
		using namespace arnis;
		const Block previous = block_definitions::CHAIN_X;
		struct Restore
		{
			Block previous;
			~Restore() { block_definitions::CHAIN_X = previous; }
		} restore{previous};
		block_definitions::CHAIN_X = Block(320);
		WorldEditor editor;
		editor.enable_standalone_storage();
		ProcessedNode first{}, last{};
		first.x = 0;
		last.x = 60;
		first.tags.emplace("power", "pole");
		last.tags.emplace("power", "pole");
		ProcessedWay way{};
		way.nodes = {first, last};
		bridges::BridgeSurfaceMap bridges;
		power::generate_power_line(editor, way, bridges);
		const auto wire = editor.get_block_absolute(30, 6, 0);
		UASSERT(wire && wire->id() == block_definitions::CHAIN_X.id());
		UASSERT(!editor.get_block_absolute(30, 16, 0));
	}
};

static TestFmArnisPower g_test_instance;
