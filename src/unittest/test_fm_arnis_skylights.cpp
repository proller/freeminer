#include "test.h"

#include "mapgen/earth/arnis-cpp/src/element_processing/fm_skylights.h"
#include "mapgen/earth/arnis-cpp/src/floodfill_cache.h"

#include <utility>
#include <vector>

namespace
{
arnis::ProcessedElement skylight(std::uint64_t id, int x0, int z0, int x1, int z1)
{
	arnis::ProcessedWay way{};
	way.id = id;
	way.tags.emplace("building:part", "yes");
	way.tags.emplace("window", "skylight");
	const std::pair<int, int> points[]{{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}, {x0, z0}};
	for (std::size_t i = 0; i < std::size(points); ++i) {
		arnis::ProcessedNode node{};
		node.id = id * 10 + i;
		node.x = points[i].first;
		node.z = points[i].second;
		way.nodes.push_back(std::move(node));
	}
	return arnis::ProcessedElement(std::move(way));
}
} // namespace

class TestFmArnisSkylights : public TestBase
{
public:
	TestFmArnisSkylights() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmArnisSkylights"; }
	void runTests(IGameDef *) override
	{
		TEST(testKeptSkylightDoesNotSuppressNestedGroundPane);
		TEST(testMarkedSkylightOverBuildingRemainsGroundPane);
	}

	void testKeptSkylightDoesNotSuppressNestedGroundPane()
	{
		std::vector<arnis::ProcessedElement> elements;
		elements.push_back(skylight(1, 20, 20, 40, 36));
		elements.push_back(skylight(2, 24, 24, 30, 30));
		arnis::element_processing::fm_skylights::mark_open(elements, {}, {});

		const XZBBox clip(0, 0, 60, 60);
		const auto ground = arnis::element_processing::fm_skylights::take(
				elements,
				[](std::string_view kind, std::uint64_t id) {
					return kind == "way" && id == 1;
				},
				clip);

		UASSERT(ground.size() == 1);
		UASSERT(ground.front().element.id() == 2);
		UASSERT(elements.size() == 1);
		UASSERT(elements.front().id() == 1);
	}

	void testMarkedSkylightOverBuildingRemainsGroundPane()
	{
		std::vector<arnis::ProcessedElement> elements;
		elements.push_back(skylight(1, 20, 20, 40, 36));
		auto building = skylight(2, 30, 20, 50, 36);
		building.as_way().tags.clear();
		building.as_way().tags.emplace("building", "yes");
		elements.push_back(std::move(building));
		arnis::element_processing::fm_skylights::mark_open(elements, {}, {});

		const XZBBox clip(0, 0, 60, 60);
		const auto ground =
				arnis::element_processing::fm_skylights::take(elements, {}, clip);

		UASSERT(ground.size() == 1);
		UASSERT(elements.size() == 1);
		UASSERT(elements.front().id() == 2);
		UASSERT(ground.front().cells.contains({25, 25}));
		UASSERT(!ground.front().cells.contains({35, 25}));
	}
};

static TestFmArnisSkylights g_test_fm_arnis_skylights;
