#include "test.h"

#include "mapgen/earth/arnis-cpp/src/cache_root.h"
#include "mapgen/earth/arnis-cpp/src/models_3d/pipeline.h"
#include "mapgen/earth/arnis-cpp/src/models_3d/wikidata/prescan.h"
#include "mapgen/earth/fm_model_footprint.h"

#include <algorithm>
#include <array>
#include <filesystem>

class TestFmArnisModelCache : public TestBase
{
public:
	TestFmArnisModelCache() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmArnisModelCache"; }
	void runTests(IGameDef *) override
	{
		TEST(testModelCacheRootsMatchTheConfiguredArnisBase);
		TEST(testUnconvertibleWikidataModelDoesNotKeepItsSuppressionClaim);
		TEST(testModelOwnerFootprintIncludesItsCourtyard);
		TEST(testPointModelDoesNotSuppressBuildingAtAnchor);
	}

	void testModelCacheRootsMatchTheConfiguredArnisBase()
	{
		const auto original = arnis::cache::base_directory();
		const std::filesystem::path base = "fm-model-cache-test";
		arnis::cache::set_base_directory(base);

		const auto roots = arnis::models_3d::model_cache_roots();
		const std::array expected{base / "wikidata_models", base / "model_catalogue",
				base / "building_entries", base / "custom_models"};
		UASSERT(roots.size() == expected.size());
		for (std::size_t i = 0; i < expected.size(); ++i)
			UASSERT(roots[i] == expected[i]);

		arnis::cache::set_base_directory(original);
	}

	void testUnconvertibleWikidataModelDoesNotKeepItsSuppressionClaim()
	{
		arnis::models_3d::wikidata::PrescanResult result;
		arnis::models_3d::wikidata::Placement placement;
		placement.osm_id = 77;
		placement.osm_kind = "way";
		placement.qid = "Q77";
		result.placements.push_back(std::move(placement));
		const auto key = std::pair<std::string, std::uint64_t>{"way", 77};
		result.suppressed.push_back(key);
		result.suppression_claims.push_back({key, key});

		arnis::models_3d::wikidata::retain_convertible(
				result, [](arnis::models_3d::wikidata::Placement &) { return false; });
		UASSERT(result.placements.empty());
		UASSERT(result.suppressed.empty());
		UASSERT(result.suppression_claims.empty());
	}

	void testModelOwnerFootprintIncludesItsCourtyard()
	{
		const auto square = [](std::uint64_t id, int lo, int hi) {
			arnis::ProcessedWay way{};
			way.id = id;
			for (const auto &[x, z] : std::array<std::pair<int, int>, 5>{
						 {{lo, lo}, {hi, lo}, {hi, hi}, {lo, hi}, {lo, lo}}}) {
				arnis::ProcessedNode node{};
				node.id = id * 10 + way.nodes.size();
				node.x = x;
				node.z = z;
				way.nodes.push_back(std::move(node));
			}
			return way;
		};
		arnis::ProcessedRelation relation{};
		relation.id = 1;
		relation.members.emplace_back(
				square(2, 0, 100), arnis::ProcessedMemberRole::Outer);
		relation.members.emplace_back(
				square(3, 40, 60), arnis::ProcessedMemberRole::Inner);
		const arnis::ProcessedElement element(relation);

		const auto actual_ground = arnis::model_footprint::element_area(element);
		const auto model_ground = arnis::model_footprint::element_outer_area(element);
		UASSERT(actual_ground && !actual_ground->holds(50.5, 50));
		UASSERT(model_ground && model_ground->holds(50.5, 50));
	}

	void testPointModelDoesNotSuppressBuildingAtAnchor()
	{
		arnis::ProcessedNode model{};
		model.id = 1;
		model.x = 0;
		model.z = 0;
		model.tags.emplace("wikidata", "Q35525");

		arnis::ProcessedWay building{};
		building.id = 2;
		building.tags.emplace("building", "yes");
		for (const auto &[x, z] : std::array<std::pair<int, int>, 5>{
					 {{-4, -4}, {4, -4}, {4, 4}, {-4, 4}, {-4, -4}}}) {
			arnis::ProcessedNode node{};
			node.id = 10 + building.nodes.size();
			node.x = x;
			node.z = z;
			building.nodes.push_back(std::move(node));
		}

		const std::vector<arnis::ProcessedElement> elements{
				arnis::ProcessedElement(model), arnis::ProcessedElement(building)};
		const auto result = arnis::models_3d::wikidata::prescan(elements, 0.0, 1.0);
		UASSERT(!result.placements.empty());
		UASSERT(std::find(result.suppressed.begin(), result.suppressed.end(),
						std::pair<std::string, std::uint64_t>{"way", building.id}) ==
				result.suppressed.end());
	}
};

static TestFmArnisModelCache g_test_fm_arnis_model_cache;
