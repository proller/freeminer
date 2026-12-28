#include "test.h"

#include "mapgen/earth/arnis-cpp/src/block_definitions.h"
#include "mapgen/earth/arnis-cpp/src/element_processing/bridges.h"
#include "mapgen/earth/arnis-cpp/src/element_processing/sport_pitches.h"
#include "mapgen/earth/arnis-cpp/src/floodfill_cache.h"
#include "mapgen/earth/arnis_world_editor.h"

#include <optional>
#include <utility>
#include <vector>

namespace arnis::natural
{
void generate_natural(WorldEditor &, const ProcessedElement &, const Args &,
		const FloodFillCache &, const BuildingFootprintBitmap &,
		const bridges::BridgeSurfaceMap &);
}

namespace
{
bool has_block(arnis::WorldEditor &editor, int x, int y, int z, const arnis::Block &block)
{
	const auto actual = editor.get_block_absolute(x, y, z);
	return actual && actual->id() == block.id();
}

arnis::ProcessedWay natural_tree_area()
{
	arnis::ProcessedWay way{};
	way.id = 991;
	way.tags.emplace("natural", "tree");
	const std::vector<std::pair<int, int>> coordinates{
			{10, 10}, {20, 10}, {20, 20}, {10, 20}, {10, 10}};
	for (const auto &[x, z] : coordinates) {
		arnis::ProcessedNode node{};
		node.id = way.id * 10 + way.nodes.size();
		node.x = x;
		node.z = z;
		way.nodes.push_back(node);
	}
	return way;
}
} // namespace

class TestFmArnisNatural : public TestBase
{
public:
	TestFmArnisNatural() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmArnisNatural"; }
	void runTests(IGameDef *) override
	{
		TEST(testNaturalTreeWaySkipsNaturalDecoration);
		TEST(testPitchDefaultSurface);
		TEST(testTurfBoundsAndWorkerIsolation);
	}

	void testTurfBoundsAndWorkerIsolation()
	{
		arnis::WorldEditor editor;
		editor.enable_standalone_storage();
		editor.set_generation_bounds(0, 0, 20, 20);
		editor.register_turf(5, 6);
		editor.register_turf(21, 6);
		UASSERT(editor.is_turf(5, 6));
		UASSERT(!editor.is_turf(21, 6));
		auto worker = editor.make_tile_worker();
		UASSERT(!worker.is_turf(5, 6));
	}

	void testPitchDefaultSurface()
	{
		using namespace arnis;
		const auto surface = [](const char *sports) {
			tags_t tags;
			tags.emplace("sport", sports);
			return sport_pitches::default_surface(tags);
		};
		UASSERT(surface("soccer") == block_definitions::GRASS_BLOCK);
		UASSERT(surface("soccer; rugby") == block_definitions::GRASS_BLOCK);
		UASSERT(!surface("tennis"));
		UASSERT(!surface("soccer;basketball"));
		UASSERT(surface("soccer;beachvolleyball") == block_definitions::SAND);
		UASSERT(!sport_pitches::default_surface(tags_t{}));
	}

	void testNaturalTreeWaySkipsNaturalDecoration()
	{
		using namespace arnis;
		WorldEditor editor;
		const auto way = natural_tree_area();
		const std::vector<ProcessedElement> elements{ProcessedElement(way)};
		const auto fills = FloodFillCache::precompute(elements, std::nullopt);
		const BuildingFootprintBitmap footprints(XZBBox(0, 0, 31, 31));
		const bridges::BridgeSurfaceMap bridge_surface;

		natural::generate_natural(
				editor, elements.front(), Args{}, fills, footprints, bridge_surface);

		// Rust's earlier ground-fill pass owns the base surface for tree-tagged
		// ways; the natural-area renderer itself must consume and skip this way.
		UASSERT(!has_block(editor, 15, 0, 15, GRASS_BLOCK));
	}
};
