#include "test.h"

#include "mapgen/earth/arnis-cpp/src/element_processing/buildings.h"

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace
{
arnis::tags_t make_tags(
		std::initializer_list<std::pair<const char *, const char *>> pairs)
{
	arnis::tags_t tags;
	for (const auto &[key, value] : pairs)
		tags.emplace(key, value);
	return tags;
}

arnis::ProcessedElement block(std::uint64_t id, int x, int z, bool mapped)
{
	arnis::ProcessedWay way;
	way.id = id;
	way.tags = mapped ? make_tags({{"building", "apartments"}, {"building:levels", "6"}})
					  : make_tags({{"building", "apartments"}});
	const auto node = [id](std::uint64_t i, int px, int pz) {
		arnis::ProcessedNode result{};
		result.id = id * 10 + i;
		result.x = px;
		result.z = pz;
		return result;
	};
	way.nodes = {node(0, x, z), node(1, x + 10, z), node(2, x + 10, z + 10),
			node(3, x, z + 10), node(0, x, z)};
	return arnis::ProcessedElement(std::move(way));
}

std::string inferred_levels(int offset_x, int offset_z)
{
	std::vector<arnis::ProcessedElement> elements;
	for (int i = 0; i < 5; ++i)
		elements.push_back(block(i + 1, offset_x + i * 14, offset_z, true));
	elements.push_back(block(20, offset_x + 28, offset_z + 12, false));
	arnis::buildings::mark_levels_around(elements, 1.0, false);
	return elements.back().tags().get("arnis:levels_around");
}
} // namespace

class TestFmArnisBuildingLevels : public TestBase
{
public:
	TestFmArnisBuildingLevels() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmArnisBuildingLevels"; }
	void runTests(IGameDef *) override
	{
		TEST(testNeighbourLevelsMatchAcrossNegativeCoordinates);
	}

	void testNeighbourLevelsMatchAcrossNegativeCoordinates()
	{
		const auto positive = inferred_levels(1200, 900);
		const auto negative = inferred_levels(-1200, -900);
		UASSERT(positive == "6");
		UASSERT(negative == positive);
	}
};

static TestFmArnisBuildingLevels g_test_fm_arnis_building_levels;
