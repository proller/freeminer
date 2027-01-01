#include "test.h"

#include "mapgen/earth/arnis-cpp/src/element_processing/cars.h"
#include "mapgen/earth/arnis-cpp/src/element_processing/fm_driving.h"
#include "mapgen/earth/arnis-cpp/src/element_processing/fm_police.h"
#include "mapgen/earth/arnis-cpp/src/element_processing/fm_skylights.h"
#include "mapgen/earth/arnis-cpp/src/floodfill_cache.h"

#include <algorithm>
#include <string_view>
#include <utility>
#include <tuple>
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
		TEST(testSkylightCoveredByBuildingIsSettledBeforeTaking);
		TEST(testOvertureBuildingSettlesGroundSkylight);
		TEST(testModeExcludedBuildingStillSettlesSkylight);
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

	void testSkylightCoveredByBuildingIsSettledBeforeTaking()
	{
		std::vector<arnis::ProcessedElement> elements;
		elements.push_back(skylight(1, 20, 20, 40, 36));
		auto building = skylight(2, 30, 20, 50, 36);
		building.as_way().tags.clear();
		building.as_way().tags.emplace("building", "yes");
		elements.push_back(std::move(building));
		arnis::element_processing::fm_skylights::mark_open(elements, {}, {});
		arnis::element_processing::fm_skylights::settle(elements, {});

		const XZBBox clip(0, 0, 60, 60);
		const auto ground =
				arnis::element_processing::fm_skylights::take(elements, {}, clip);

		UASSERT(ground.empty());
		UASSERT(elements.size() == 2);
		UASSERT(!elements.front().tags().contains(
				std::string(arnis::element_processing::fm_skylights::TAG)));
	}

	void testOvertureBuildingSettlesGroundSkylight()
	{
		std::vector<arnis::ProcessedElement> elements;
		elements.push_back(skylight(1, 20, 20, 40, 36));
		arnis::element_processing::fm_skylights::mark_open(elements, {}, {});
		const std::vector<arnis::ProcessedElement> overture{skylight(2, 30, 20, 50, 36)};
		auto building = overture.front();
		building.as_way().tags.clear();
		building.as_way().tags.emplace("building", "yes");
		const std::vector<arnis::ProcessedElement> added{std::move(building)};
		arnis::element_processing::fm_skylights::settle(elements, added);
		UASSERT(!elements.front().tags().contains(
				std::string(arnis::element_processing::fm_skylights::TAG)));
	}

	void testModeExcludedBuildingStillSettlesSkylight()
	{
		std::vector<arnis::ProcessedElement> elements;
		elements.push_back(skylight(1, 20, 20, 40, 36));
		arnis::element_processing::fm_skylights::mark_open(elements, {}, {});

		// The mode-filtered vector has the skylight but not its enclosing building.
		std::vector<arnis::ProcessedElement> all_sources = elements;
		auto building = skylight(2, 30, 20, 50, 36);
		building.as_way().tags.clear();
		building.as_way().tags.emplace("building", "yes");
		all_sources.push_back(std::move(building));
		arnis::element_processing::fm_skylights::settle(elements, all_sources);

		UASSERT(!elements.front().tags().contains(
				std::string(arnis::element_processing::fm_skylights::TAG)));
	}
};

static TestFmArnisSkylights g_test_fm_arnis_skylights;

namespace
{
arnis::ProcessedElement police_refuge_node(
		std::uint64_t id, int x, int z, const char *amenity)
{
	arnis::ProcessedNode node{};
	node.id = id;
	node.x = x;
	node.z = z;
	node.tags.emplace("amenity", amenity);
	return arnis::ProcessedElement(std::move(node));
}

arnis::ProcessedElement police_refuge_way(
		std::uint64_t id, int x0, int z0, int x1, int z1, const char *amenity)
{
	arnis::ProcessedWay way{};
	way.id = id;
	way.tags.emplace("amenity", amenity);
	for (const auto &[index, x, z] : {std::tuple{0, x0, z0}, std::tuple{1, x1, z0},
				 std::tuple{2, x1, z1}, std::tuple{3, x0, z1}, std::tuple{4, x0, z0}}) {
		arnis::ProcessedNode node{};
		node.id = id * 10 + index;
		node.x = x;
		node.z = z;
		way.nodes.push_back(std::move(node));
	}
	return arnis::ProcessedElement(std::move(way));
}
} // namespace

class TestFmArnisPolice : public TestBase
{
public:
	TestFmArnisPolice() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmArnisPolice"; }
	void runTests(IGameDef *) override
	{
		TEST(testMapRefugesAreCentredAndDeduplicated);
		TEST(testStationsTakePriorityOverTownHallsAndSpawn);
		TEST(testSpawnIsTheLastResort);
		TEST(testPoliceLooksIncludeTheCarAndThreeBars);
		TEST(testPoliceRoadsPackIntoBoundedStorageBatches);
		TEST(testJavaPoliceRefugeFunctionMatchesRust);
		TEST(testJavaPoliceHudAndSpeedometerMatchRust);
		TEST(testJavaPoliceBodyMatchesRustDisplayParts);
		TEST(testJavaPolicePlayerStateFunctionsMatchRust);
		TEST(testJavaPoliceCaptureAndSpawnFunctionsMatchRust);
		TEST(testCarNetworkExportsReversibleRoadLanes);
		TEST(testCarRuntimeBlockTagsMatchRust);
		TEST(testBedrockPoliceRulesMatchRustShape);
		TEST(testJavaPoliceGeometryMatchesRust);
		TEST(testCarNetworkBuildsBackendNeutralPoliceSetup);
		TEST(testBedrockPoliceBodyIncludesLightBarParts);
		TEST(testBedrockPoliceAddonInstallsItsRuntimeAndResources);
		TEST(testJavaPoliceSoundFilesMatchRustPackPaths);
	}

	void testMapRefugesAreCentredAndDeduplicated()
	{
		const std::vector<arnis::ProcessedElement> elements{
				police_refuge_way(1, 0, 0, 20, 20, "police"),
				police_refuge_node(2, 10, 10, "police"),
				police_refuge_node(3, 100, 100, "townhall")};
		const auto refuges =
				arnis::element_processing::fm_police::refuges_on_map(elements);
		UASSERT(refuges.size() == 2);
		UASSERT(std::get<2>(refuges[0]) ==
				arnis::element_processing::fm_police::Refuge::Station);
		UASSERT(std::get<0>(refuges[0]) == 8.0);
		UASSERT(std::get<1>(refuges[0]) == 8.0);
	}

	void testStationsTakePriorityOverTownHallsAndSpawn()
	{
		using namespace arnis::element_processing::fm_police;
		const std::vector<MapRefuge> map{{5.0, 5.0, Refuge::TownHall},
				{100.0, 0.0, Refuge::Station}, {5000.0, 0.0, Refuge::Station}};
		const auto picked = pick_refuges(map, std::pair{0.0, 0.0},
				[](double x, double z) -> std::optional<std::array<double, 3>> {
					return std::array{x, 64.0, z};
				});
		UASSERT(picked.size() == 2);
		UASSERT(picked[0].second == Refuge::Station);
		UASSERT(picked[1].first[0] == 5000.0);
	}

	void testSpawnIsTheLastResort()
	{
		using namespace arnis::element_processing::fm_police;
		const auto picked = pick_refuges({}, std::pair{7.0, 3.0},
				[](double x, double z) -> std::optional<std::array<double, 3>> {
					return std::array{x, 70.0, z};
				});
		UASSERT(picked.size() == 1);
		UASSERT(picked.front().second == Refuge::Spawn);
		UASSERT(picked.front().first == (std::array<double, 3>{7.0, 70.0, 3.0}));
	}

	void testPoliceLooksIncludeTheCarAndThreeBars()
	{
		const auto looks = arnis::element_processing::fm_police::looks();
		UASSERT(looks.size() == 4);
		UASSERT(looks.front().model == "car_police");
		UASSERT(looks.front().colours[2] == "minecraft:blue_concrete");
		UASSERT(looks[1].model == "police_bar_off");
		UASSERT(looks[2].model == "police_bar_a");
		UASSERT(looks[3].model == "police_bar_b");
	}

	void testPoliceRoadsPackIntoBoundedStorageBatches()
	{
		using namespace arnis::element_processing::fm_police;
		Roads roads;
		roads.len = {12, 0};
		roads.pre = {{1}, {0, 1}};
		roads.rev = {1, std::nullopt};
		UASSERT(roads_load(roads) ==
				"data modify storage arnis:police g set value "
				"{len:[I;12,0],rev:[I;1,-1],none:[I;1000000,1000000],pre:[]}\n"
				"data modify storage arnis:police gb set value [[I;1],[I;0,1]]\n"
				"data modify storage arnis:police g.pre append from storage arnis:police gb[]\n"
				"data remove storage arnis:police gb\n");
	}

	void testJavaPoliceRefugeFunctionMatchesRust()
	{
		using namespace arnis::element_processing::fm_police;
		const auto empty = refuge_function({});
		UASSERT(empty.find("# Nowhere to bring the player") == 0);
		UASSERT(empty.find("Pursuit ended") != std::string::npos);
		const std::vector<RoadRefuge> refuges{{{12.0, 65.0, -8.0}, Refuge::Station},
				{{-1.25, 70.0, 4.5}, Refuge::Spawn}};
		const auto text = refuge_function(refuges);
		UASSERT(text.find(
						"execute positioned 12.00 65.00 -8.00 if entity @s[distance=..64] run return run function arnis:cars/police/brought {x:12.00,y:65.00,z:-8.00,said:\"Brought to the police station\"}") !=
				std::string::npos);
		UASSERT(text.find(
						"execute positioned -1.25 70.00 4.50 if entity @s[distance=..30000000]") !=
				std::string::npos);
	}

	void testJavaPoliceHudAndSpeedometerMatchRust()
	{
		using namespace arnis::element_processing::fm_police;
		UASSERT(java_stars_json(2, std::nullopt, true) ==
				"[{\"text\":\"★★\",\"color\":\"gold\"},"
				"{\"text\":\"★★★\",\"color\":\"dark_gray\"},"
				"{\"text\":\"   Stop, police!\",\"color\":\"red\"}]");
		UASSERT(java_stars_json(1, true, false).find("R  ") != std::string::npos);
		const auto walking_hud = java_hud(std::nullopt);
		UASSERT(walking_hud.find(
						"execute if score @s arnis.wanted matches 1 if score @s arnis.bust matches 1.. run return run title @s actionbar") ==
				0);
		UASSERT(static_cast<std::size_t>(
						std::count(walking_hud.begin(), walking_hud.end(), '\n')) == 10);
		const auto speedometer = java_speedometer();
		UASSERT(speedometer.find(
						"matches 65.. unless score @s arnis.wcool matches 1.. run scoreboard players add @s arnis.heat 1") !=
				std::string::npos);
		UASSERT(speedometer.find(
						"matches 85.. unless score @s arnis.wcool matches 1.. run scoreboard players add @s arnis.heat 2") !=
				std::string::npos);
		UASSERT(speedometer.ends_with(java_hud(false)));
	}

	void testJavaPoliceBodyMatchesRustDisplayParts()
	{
		using namespace arnis::element_processing::fm_police;
		const auto body = java_body(1.0);
		UASSERT(static_cast<std::size_t>(std::count(body.begin(), body.end(), '\n')) ==
				3);
		UASSERT(body.find(
						"$summon item_display $(x) $(y1) $(z) {Tags:[\"arnis.car.part\",\"arnis.car.lift\"]") !=
				std::string::npos);
		UASSERT(body.find("\"arnis.police.bar\"") != std::string::npos);
		UASSERT(body.find(
						"\"minecraft:item_model\":\"arnis:vehicle/car_police_brake\"") !=
				std::string::npos);
		UASSERT(body.find(",brightness:{sky:7,block:7}}") != std::string::npos);
	}

	void testJavaPolicePlayerStateFunctionsMatchRust()
	{
		using namespace arnis::element_processing::fm_police;
		const auto functions = java_player_functions();
		UASSERT(functions.size() == 12);
		UASSERT(functions[0].first == "stars");
		UASSERT(functions[0].second.find(
						"execute if score @s arnis.heat matches 1500.. run scoreboard players set @s arnis.wanted 5") !=
				std::string::npos);
		UASSERT(functions[1].first == "calm");
		UASSERT(functions[1].second ==
				"scoreboard players set @s arnis.wanted 0\n"
				"scoreboard players set @s arnis.lost 0\n"
				"scoreboard players set @s arnis.bust 0\n"
				"execute if score @s arnis.pid matches 1.. run function arnis:cars/police/way_drop\n");
		UASSERT(functions[2].first == "clear");
		UASSERT(functions[3].first == "more");
		UASSERT(functions[4].second.find("You lost the police") != std::string::npos);
		UASSERT(functions[5].second ==
				"$tp @s $(x) $(y) $(z)\n"
				"$title @s subtitle {\"text\":\"$(said)\",\"color\":\"gray\"}\n");
		UASSERT(functions[6].first == "foot");
		UASSERT(functions[6].second.find("#dx arnis.car matches 3000..") !=
				std::string::npos);
		UASSERT(functions[7].first == "my_speed");
		UASSERT(functions[8].second.find("arnis.heat 60") != std::string::npos);
		UASSERT(functions[9].second.find("arnis.heat 150") != std::string::npos);
		UASSERT(functions[10].second.find("scoreboard players set #heat arnis.car 50") !=
				std::string::npos);
		UASSERT(functions[11].first == "rammed");
	}

	void testJavaPoliceCaptureAndSpawnFunctionsMatchRust()
	{
		using namespace arnis::element_processing::fm_police;
		JavaSetup setup;
		setup.size = 1.25;
		setup.scale = 1.0;
		setup.geometry = "{identifier:\"arnis:police\"}";
		const auto functions = java_capture_spawn_functions(setup);
		const auto find = [&](std::string_view name) -> const std::string * {
			const auto it = std::find_if(functions.begin(), functions.end(),
					[&](const auto &entry) { return entry.first == name; });
			return it == functions.end() ? nullptr : &it->second;
		};
		UASSERT(functions.size() == 12);
		const auto caught = find("caught");
		UASSERT(caught);
		UASSERT(caught->find("unless score #pview arnis.car matches 2..") !=
				std::string::npos);
		UASSERT(caught->find("if score #pview arnis.car matches 3") != std::string::npos);
		UASSERT(caught->find("distance=..16") == std::string::npos);
		UASSERT(caught->find("arnis.bust matches 6..") != std::string::npos);
		const auto busted = find("busted");
		UASSERT(busted && busted->find("arnis.wcool 20") != std::string::npos);
		const auto spawn_lane = find("spawn_lane");
		UASSERT(spawn_lane &&
				spawn_lane->find("spawn_way with storage") != std::string::npos);
		UASSERT(spawn_lane->find("spawn_at with storage") != std::string::npos);
		const auto spawn_way = find("spawn_way");
		UASSERT(spawn_way && spawn_way->find("matches ..160") != std::string::npos);
		const auto spawn_at = find("spawn_at");
		UASSERT(spawn_at);
		UASSERT(spawn_at->find("wg:{identifier:\"arnis:police\"}") != std::string::npos);
		const auto fit = find("fit");
		UASSERT(fit && fit->find("scoreboard players set @s arnis.wv 5000") !=
							   std::string::npos);
		const auto unit = find("unit");
		UASSERT(unit && unit->find("arnis.pi matches 60..") != std::string::npos);
	}

	void testCarNetworkExportsReversibleRoadLanes()
	{
		arnis::ProcessedWay road{};
		road.id = 1;
		road.tags.emplace("highway", "residential");
		road.tags.emplace("lanes", "2");
		for (const auto &[id, x] : {std::pair{1U, 20}, std::pair{2U, 80}}) {
			arnis::ProcessedNode node{};
			node.id = id;
			node.x = x;
			node.z = 50;
			road.nodes.push_back(std::move(node));
		}
		const XZBBox world(0, 0, 100, 100);
		const auto network = arnis::highways::cars::CarNetwork::build(
				{arnis::ProcessedElement(std::move(road))}, 1.0, false, false, world,
				[](const arnis::ProcessedWay &, int, int) { return 64; },
				[](int, int) { return false; });
		const auto roads = network.police_roads();
		UASSERT(network.segments().size() == 2);
		UASSERT(roads.len.size() == network.segments().size());
		UASSERT(roads.rev.size() == 2);
		UASSERT(roads.rev[0] == std::optional<std::size_t>(1));
		UASSERT(roads.rev[1] == std::optional<std::size_t>(0));
		UASSERT(roads.len[0] > 0);
	}

	void testCarRuntimeBlockTagsMatchRust()
	{
		const auto files = arnis::element_processing::fm_driving::block_tags();
		UASSERT(files.size() == 2);
		UASSERT(files[0].first == "data/arnis/tags/block/car_pass.json");
		UASSERT(files[0].second.find("#minecraft:replaceable") != std::string::npos);
		UASSERT(files[0].second.find("minecraft:lily_pad") != std::string::npos);
		UASSERT(files[0].second.find("\"required\":false") != std::string::npos);
		UASSERT(files[1].first == "data/arnis/tags/block/car_wall.json");
		UASSERT(files[1].second.find("#minecraft:fences") != std::string::npos);
		UASSERT(files[1].second.find("minecraft:lightning_rod") != std::string::npos);
	}

	void testBedrockPoliceRulesMatchRustShape()
	{
		using namespace arnis::element_processing::fm_police;
		Roads roads;
		roads.len = {10, 7};
		roads.pre = {{1}, {0}};
		roads.rev = {1, 0};
		const std::vector<RoadRefuge> refuges{{{12.0, 65.0, -8.0}, Refuge::Station}};
		const auto rules = bedrock_rules(
				1.0, nlohmann::json::array({1.98, 0.45, 1.32, 5.28}), refuges, roads);
		UASSERT(rules["kind"][0] == 1.98);
		UASSERT(rules["heat"]["stars"] ==
				nlohmann::json::array({100, 300, 600, 1000, 1500}));
		UASSERT(rules["speeds"]["top"] == 31.0 / 20.0);
		UASSERT(rules["way"]["len"] == nlohmann::json::array({10, 7}));
		UASSERT(rules["way"]["rev"] == nlohmann::json::array({1, 0}));
		UASSERT(rules["way"]["pre"] == nlohmann::json::array({1, 1, 1, 0}));
		UASSERT(rules["refuges"][0][3] == "Brought to the police station");
	}

	void testJavaPoliceGeometryMatchesRust()
	{
		UASSERT(arnis::element_processing::fm_police::java_geometry(1.0) ==
				"{l:1.980d,w:0.450d,a:1.320d,b:2640,t:1085}");
		UASSERT(arnis::element_processing::fm_police::java_geometry(2.0) ==
				"{l:3.960d,w:0.900d,a:2.640d,b:5280,t:543}");
	}

	void testCarNetworkBuildsBackendNeutralPoliceSetup()
	{
		using namespace arnis::element_processing::fm_police;
		arnis::ProcessedWay road{};
		road.id = 1;
		road.tags.emplace("highway", "residential");
		road.tags.emplace("lanes", "2");
		for (const auto &[id, x] : {std::pair{1U, 20}, std::pair{2U, 80}}) {
			arnis::ProcessedNode node{};
			node.id = id;
			node.x = x;
			node.z = 50;
			road.nodes.push_back(std::move(node));
		}
		const XZBBox world(0, 0, 100, 100);
		const auto network = arnis::highways::cars::CarNetwork::build(
				{arnis::ProcessedElement(std::move(road))}, 1.0, false, false, world,
				[](const arnis::ProcessedWay &, int, int) { return 64; },
				[](int, int) { return false; });
		const Chase chase{{{50.0, 50.0, Refuge::Station}}, std::pair{10.0, 10.0}};
		const auto setup = network.police_setup(chase);
		UASSERT(setup.size == network.size());
		UASSERT(setup.scale == network.scale());
		UASSERT(setup.geometry == java_geometry(network.size()));
		// This isolated two-way segment has no onward junction, so it is not a
		// driveable police lane and cannot host a refuge (matching Rust's filter).
		UASSERT(setup.refuges.empty());
		UASSERT(setup.roads.len.size() == network.segments().size());
		UASSERT(setup.roads.rev.size() == network.segments().size());
	}

	void testBedrockPoliceBodyIncludesLightBarParts()
	{
		arnis::ProcessedWay road{};
		road.id = 1;
		road.tags.emplace("highway", "residential");
		for (const auto &[id, x] : {std::pair{1U, 20}, std::pair{2U, 80}}) {
			arnis::ProcessedNode node{};
			node.id = id;
			node.x = x;
			node.z = 50;
			road.nodes.push_back(std::move(node));
		}
		const XZBBox world(0, 0, 100, 100);
		const auto network = arnis::highways::cars::CarNetwork::build(
				{arnis::ProcessedElement(std::move(road))}, 1.0, false, false, world,
				[](const arnis::ProcessedWay &, int, int) { return 64; },
				[](int, int) { return false; });
		const auto bodies = network.bedrock_bodies(true);
		const auto police = std::find_if(
				bodies.begin(), bodies.end(), [](const arnis::bedrock_addon::Body &body) {
					return body.name == "car_police";
				});
		UASSERT(police != bodies.end());
		UASSERT(police->parts.size() == 3);
		UASSERT(police->parts[0].look.model == "police_bar_off");
		UASSERT(police->parts[1].look.model == "police_bar_a");
		UASSERT(police->parts[2].look.model == "police_bar_b");
		const auto data =
				network.bedrock_drive(arnis::element_processing::fm_police::Chase{
						{{50.0, 50.0,
								arnis::element_processing::fm_police::Refuge::Station}},
						std::pair{10.0, 10.0}});
		UASSERT(data["police"].is_object());
		UASSERT(data["police"]["refuges"].is_array());
		UASSERT(data["police"]["way"]["len"].size() == network.segments().size());
	}

	void testBedrockPoliceAddonInstallsItsRuntimeAndResources()
	{
		arnis::ProcessedWay road{};
		road.id = 1;
		road.tags.emplace("highway", "residential");
		for (const auto &[id, x] : {std::pair{1U, 20}, std::pair{2U, 1980}}) {
			arnis::ProcessedNode node{};
			node.id = id;
			node.x = x;
			node.z = 50;
			road.nodes.push_back(std::move(node));
		}
		const XZBBox world(0, 0, 2000, 100);
		const auto network = arnis::highways::cars::CarNetwork::build(
				{arnis::ProcessedElement(std::move(road))}, 1.0, false, false, world,
				[](const arnis::ProcessedWay &, int, int) { return 64; },
				[](int, int) { return false; });
		UASSERT(network.car_count() > 0);
		const auto addon = arnis::bedrock_addon::vehicles(&network, nullptr, {},
				arnis::element_processing::fm_police::Chase{
						{{50.0, 50.0,
								arnis::element_processing::fm_police::Refuge::Station}},
						std::pair{10.0, 10.0}});
		UASSERT(addon.has_value());
		const auto has = [](const auto &pack, std::string_view path) {
			return std::any_of(pack.files.begin(), pack.files.end(),
					[&](const auto &file) { return file.first == path; });
		};
		UASSERT(has(addon->behavior, "scripts/police.js"));
		UASSERT(has(addon->behavior, "entities/car_police.json"));
		UASSERT(has(addon->resources, "entity/car_police.entity.json"));
		UASSERT(has(addon->resources, "sounds/sound_definitions.json"));
		UASSERT(has(addon->resources, "sounds/arnis/police_siren.ogg"));
	}

	void testJavaPoliceSoundFilesMatchRustPackPaths()
	{
		const auto looks = arnis::element_processing::fm_police::looks();
		const auto model_files = arnis::vehicle_models::java_pack(looks, {});
		const auto has_model = [&](std::string_view path) {
			return std::any_of(model_files.begin(), model_files.end(),
					[&](const auto &file) { return file.path == path; });
		};
		UASSERT(has_model("assets/arnis/models/item/vehicle/car_police.json"));
		UASSERT(has_model("assets/arnis/models/item/vehicle/police_bar_a.json"));

		const auto files = arnis::element_processing::fm_police::sound_files();
		UASSERT(files.size() == 2);
		UASSERT(files[0].first == "assets/arnis/sounds.json");
		const std::string definitions(files[0].second.begin(), files[0].second.end());
		UASSERT(definitions.find("arnis:police_siren") != std::string::npos);
		UASSERT(files[1].first == "assets/arnis/sounds/police_siren.ogg");
		UASSERT(!files[1].second.empty());
	}
};

static TestFmArnisPolice g_test_fm_arnis_police;
