// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "mock_server.h"
#include "mock_serveractiveobject.h"
#include "mapgen/earth/fm_earth_mob_anchors.h"
#include "mapgen/earth/fm_earth_area_anchors.h"
#include "server/fm_mob_brain.h"
#include "server/fm_mob_genome.h"
#include "serverenvironment.h"
#include "servermap.h"

#include <fstream>
#include <sstream>
#include <thread>

class TestFmMobScript : public TestBase
{
public:
	TestFmMobScript() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMobScript"; }
	void runTests(IGameDef *) override
	{
		TEST(testInstanceCallbacks);
		TEST(testActiveObjectLookupLifetime);
		TEST(testBrainInference);
		TEST(testGenomeInheritance);
		TEST(testEarthAnchorOwnership);
		TEST(testEarthAreaGeometry);
		TEST(testEarthRouteLayers);
		TEST(testEarthAnchorSerialization);
	}

	void testActiveObjectLookupLifetime()
	{
		server::ActiveObjectMgr manager;
		auto original = std::make_shared<MockServerActiveObject>();
		original->setId(1);
		std::weak_ptr<MockServerActiveObject> weak = original;
		UASSERT(manager.registerObject(original));
		original.reset();
		auto held = manager.getActiveObject(1);
		manager.removeObject(1);
		UASSERT(held && !weak.expired());
		UASSERT(held->getType() == ACTIVEOBJECT_TYPE_TEST);
		held.reset();
		UASSERT(weak.expired());

		std::atomic<bool> done{false};
		std::atomic<bool> valid{true};
		std::thread reader([&] {
			while (!done.load()) {
				auto object = manager.getActiveObject(1);
				if (object && object->getType() != ACTIVEOBJECT_TYPE_TEST)
					valid = false;
			}
		});
		for (int i = 0; i < 5000; ++i) {
			auto object = std::make_shared<MockServerActiveObject>();
			object->setId(1);
			if (!manager.registerObject(object))
				valid = false;
			manager.removeObject(1);
		}
		done = true;
		reader.join();
		UASSERT(valid.load());
	}

	void testGenomeInheritance()
	{
		using namespace fm_mob_genome;
		FmMobGenomeDefinition definition;
		auto &size = definition.traits[static_cast<std::size_t>(FmMobGenomeTrait::Size)];
		size.enabled = true;
		size.minimum = -100;
		size.maximum = 100;
		size.founder_minimum = -50;
		size.founder_maximum = 50;
		FmMobGenome first;
		first.present = true;
		first.alleles[static_cast<std::size_t>(FmMobGenomeTrait::Size)] = {{-30, 10}};
		FmMobGenome second;
		second.present = true;
		second.alleles[static_cast<std::size_t>(FmMobGenomeTrait::Size)] = {{20, 60}};
		const FmMobGenome original_first = first;
		const FmMobGenome original_second = second;
		FmMobGenome child;
		FmMobGenome reordered_child;
		UASSERT(inherit(
				definition, first, second, 123, 456, "parent-a", "parent-b", &child));
		UASSERT(inherit(definition, second, first, 123, 456, "parent-b", "parent-a",
				&reordered_child));
		UASSERT(child.alleles == reordered_child.alleles);
		UASSERT(valid(child));
		const auto &inherited =
				child.alleles[static_cast<std::size_t>(FmMobGenomeTrait::Size)];
		// Golden vector for genome schema 1 and its versioned seed/draw order.
		UASSERT(inherited[0] == 10);
		UASSERT(inherited[1] == 60);
		UASSERT(first.alleles == original_first.alleles);
		UASSERT(second.alleles == original_second.alleles);

		FmMobGenome founder_a;
		FmMobGenome founder_b;
		UASSERT(founder(definition, 123, "founder-guid", &founder_a));
		UASSERT(founder(definition, 123, "founder-guid", &founder_b));
		UASSERT(founder_a.alleles == founder_b.alleles);
		const auto &founder_size =
				founder_a.alleles[static_cast<std::size_t>(FmMobGenomeTrait::Size)];
		UASSERT(founder_size[0] == -1);
		UASSERT(founder_size[1] == -2);
		UASSERT(!inherit(
				definition, first, second, 123, 0, "parent-a", "parent-b", &child));

		size.mutation_chance = 1000;
		size.mutation_step_minimum = 1;
		size.mutation_step_maximum = 1;
		FmMobGenome mutated;
		UASSERT(inherit(
				definition, first, second, 123, 789, "parent-a", "parent-b", &mutated));
		const auto &mutated_alleles =
				mutated.alleles[static_cast<std::size_t>(FmMobGenomeTrait::Size)];
		UASSERT(mutated_alleles[0] >= -100 && mutated_alleles[0] <= 100);
		UASSERT(mutated_alleles[1] >= -100 && mutated_alleles[1] <= 100);
		UASSERT(mutated_alleles[0] != -30 && mutated_alleles[0] != 10);
		UASSERT(mutated_alleles[1] != 20 && mutated_alleles[1] != 60);
		UASSERT(first.alleles == original_first.alleles);
		UASSERT(second.alleles == original_second.alleles);
	}

	void testEarthAnchorOwnership()
	{
		using fm_earth_mobs::ownsTerrainAnchor;
		UASSERT(ownsTerrainAnchor(0, 79, -1));
		UASSERT(ownsTerrainAnchor(0, 79, 78));
		UASSERT(!ownsTerrainAnchor(0, 79, 79));
		UASSERT(ownsTerrainAnchor(80, 159, 79));
		UASSERT(ownsTerrainAnchor(-80, -1, -81));
		UASSERT(!ownsTerrainAnchor(-80, -1, -1));
	}

	void testEarthAreaGeometry()
	{
		struct Point
		{
			int x;
			int z;
		};
		const std::vector<Point> square{{0, 0}, {10, 0}, {10, 10}, {0, 10}, {0, 0}};
		const auto center = fm_earth_mobs::areaCentroid(square);
		UASSERT(center);
		UASSERT(std::abs(center->first - 5.0) < 1e-9);
		UASSERT(std::abs(center->second - 5.0) < 1e-9);
		UASSERT(fm_earth_mobs::areaContains(square, 5, 5));
		UASSERT(!fm_earth_mobs::areaContains(square, 11, 5));
		const std::vector<Point> indented{
				{0, 0}, {10, 0}, {10, 4}, {4, 4}, {4, 10}, {0, 10}, {0, 0}};
		UASSERT(fm_earth_mobs::areaContains(indented, 2, 8));
		UASSERT(!fm_earth_mobs::areaContains(indented, 8, 8));
		const std::vector<Point> degenerate{{0, 0}, {1, 0}, {2, 0}, {0, 0}};
		UASSERT(!fm_earth_mobs::areaCentroid(degenerate));
	}

	void testEarthRouteLayers()
	{
		using fm_earth_mobs::pedestrianRouteLayer;
		UASSERT(pedestrianRouteLayer("", false, false) == 0);
		UASSERT(pedestrianRouteLayer("", true, false) == 1);
		UASSERT(pedestrianRouteLayer("", false, true) == -1);
		UASSERT(pedestrianRouteLayer("2", true, false) == 2);
		UASSERT(pedestrianRouteLayer("-3", false, true) == -3);
		UASSERT(pedestrianRouteLayer("6", false, false) == 0);
		UASSERT(pedestrianRouteLayer("1x", true, false) == 1);
	}

	void testEarthAnchorSerialization()
	{
		using fm_earth_mobs::Anchor;
		using fm_earth_mobs::AnchorKind;
		std::vector<Anchor> anchors;
		Anchor wetland{AnchorKind::Wetland, 'w', 10, v3pos_t(1, 2, 3)};
		Anchor coast{AnchorKind::Coast, 'n', 11, v3pos_t(4, 5, 6)};
		coast.latitude = 51.5;
		coast.longitude = -0.25;
		anchors.push_back(wetland);
		anchors.push_back(coast);
		Anchor transit{AnchorKind::Workplace, 'n', 12, v3pos_t(7, 8, 9)};
		transit.workplace_kind = fm_earth_mobs::WorkplaceKind::Transit;
		anchors.push_back(transit);
		Anchor farm{AnchorKind::Workplace, 'w', 13, v3pos_t(10, 11, 12)};
		farm.workplace_kind = fm_earth_mobs::WorkplaceKind::Farm;
		anchors.push_back(farm);
		anchors.push_back(Anchor{static_cast<AnchorKind>(10), 'w', 12, v3pos_t(0, 0, 0)});
		const std::string serialized = fm_earth_mobs::serializeAnchors(anchors);
		UASSERT(serialized.find("return {version=5") == 0);
		UASSERT(serialized.find("kind=8") != std::string::npos);
		UASSERT(serialized.find("kind=9") != std::string::npos);
		UASSERT(serialized.find("kind=7,source_type='n',source_id='12'") !=
				std::string::npos);
		UASSERT(serialized.find("workplace_kind=8") != std::string::npos);
		UASSERT(serialized.find("workplace_kind=9") != std::string::npos);
		UASSERT(serialized.find("latitude=51.500000") != std::string::npos);
		UASSERT(serialized.find("longitude=-0.250000") != std::string::npos);
		UASSERT(serialized.find("kind=10") == std::string::npos);
	}

	void testBrainInference()
	{
		using namespace fm_mob_brain;
		static_assert(PARAMETERS == 310);
		Parameters parameters{};
		Inputs inputs{};
		std::array<float, INPUTS> normalized{};
		normalized[0] = 2.0f;
		normalized[2] = -0.5f / SCALE;
		UASSERT(quantize(normalized, inputs));
		UASSERTEQ(int, inputs[0], 4096);
		UASSERTEQ(int, inputs[2], -1);
		normalized[1] = std::numeric_limits<float>::quiet_NaN();
		UASSERT(!quantize(normalized, inputs));
		UASSERTEQ(int, inputs[0], 4096);
		inputs = {};
		Outputs outputs{};
		parameters[0] = 4096;
		parameters[INPUTS * HIDDEN + HIDDEN] = 4096;
		inputs[0] = 4096;
		UASSERT(evaluate(parameters, inputs, outputs));
		UASSERTEQ(int, outputs[0], 4096);
		UASSERTEQ(int, outputs[1], 0);
		UASSERTEQ(std::int64_t, roundScaled(-2048), -1);
		Model model;
		model.id = 42;
		model.parameters = parameters;
		model.parameters[1] = -8192;
		std::string bytes;
		UASSERT(encode(model, bytes));
		Model restored;
		UASSERT(decode(bytes, restored));
		UASSERTEQ(u32, restored.id, 42);
		UASSERT(restored.parameters == model.parameters);
		std::istringstream valid_stream(bytes);
		UASSERT(load(valid_stream, restored));
		std::istringstream long_stream(bytes + "x");
		UASSERT(!load(long_stream, restored));
		std::istringstream short_stream(bytes.substr(1));
		UASSERT(!load(short_stream, restored));
		UASSERT(restored.parameters == model.parameters);
		UASSERT(!decode(bytes.substr(1), restored));
		bytes[8] = 2;
		UASSERT(!decode(bytes, restored));
		UASSERT(restored.parameters == model.parameters);
		Snapshot snapshot;
		snapshot.eligible = (1u << 0) | (1u << 1);
		snapshot.base_scores[0] = 1000;
		snapshot.base_scores[1] = 1100;
		int selected = -1;
		Parameters zero{};
		UASSERT(select(zero, snapshot, 0, 200, selected));
		UASSERTEQ(int, selected, 0);
		UASSERT(select(zero, snapshot, 0, 50, selected));
		UASSERTEQ(int, selected, 1);
		Outputs precomputed{};
		UASSERT(evaluate(zero, snapshot.inputs, precomputed));
		UASSERT(select(zero, snapshot, 0, 50, selected, &precomputed));
		UASSERTEQ(int, selected, 1);
		precomputed[0] = SCALE + 1;
		UASSERT(!select(zero, snapshot, 0, 50, selected, &precomputed));
		snapshot.eligible = 0;
		UASSERT(!select(zero, snapshot, 0, 0, selected));
		parameters[0] = 8193;
		UASSERT(!evaluate(parameters, inputs, outputs));
	}

	void testInstanceCallbacks()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"(
assert(type(core.get_native_mob_identity) == "function")
assert(type(core.native_mob_report_village_threat) == "function")
assert(type(core.native_mob_worker_interrupt) == "function")
assert(type(core.get_native_mob_summary) == "function")
assert(type(core.set_native_mob_sleep_pose) == "function")
assert(type(core.count_native_mob_species_near) == "function")
do
    local context = core.native_mob_spawn_block_context(32, 16)
    local scheduler = core.native_mob_spawn_scheduler_context()
    local recent = core.native_mob_recent_spawn_context(4096)
    local cooldown = core.native_mob_spawn_cooldown_context()
    local bad = setmetatable({}, {__index = function() error("bad player") end})
    local block, _, _, _, _, reason = core.native_mob_select_spawn_block(
        context, {bad}, 1, recent, "test:mob", scheduler, 0,
        cooldown, {}, 1, 30, nil, function() return true end)
    assert(block == nil and reason == "native_block_scan_unavailable")
end
do
    local markers = {}
    local index = core.native_mob_spawn_marker_index(markers)
    local stored, reject = "", false
    local storage = {
        set_string = function(_, _, value)
            if reject then return false end
            stored = value
            return true
        end,
        get_string = function() return stored end,
    }
    local args = {created=10, cooldown=30, landmark=false}
    local ok = core.native_mob_spawn_marker_begin_and_save(
        storage, markers, "test:mob@0:0:0", index, args)
    assert(ok and markers["test:mob@0:0:0"].state == "pending")
    assert(not core.native_mob_spawn_marker_begin_and_save(
        storage, markers, "test:mob@0:0:0", index, args))
    reject = true
    local committed, rolled_back = core.native_mob_spawn_marker_begin_and_save(
        storage, markers, "test:mob@1:0:0", index, args)
    assert(not committed and rolled_back and not markers["test:mob@1:0:0"])
    reject = false
    assert(core.native_mob_spawn_marker_begin_and_save(
        storage, markers, "test:mob@1:0:0", index, args))
    local guardian = {created=10, cooldown=0, landmark=true}
    assert(core.native_mob_spawn_marker_begin_and_save(
        storage, markers, "test:mob@2:0:0", index, guardian))
    assert(markers["test:mob@2:0:0"].landmark == true and
        markers["test:mob@2:0:0"].cooldown == 0)
end
-- Native rankings preserve the pilot Lua scoring and deterministic ties.
local origin = {x=0, y=0, z=0}
local route = core.native_mob_rank_route_anchors({
    origin=origin,
    candidates={{pos={x=3,y=0,z=0}}, {pos={x=-1,y=0,z=0}},
        {pos={x=1,y=0,z=0}}, {pos={x=0,y="invalid",z=0}}},
})
assert(table.concat(route, ",") == "2,3,1")
local gather = core.native_village_rank_gather_sites({
    workers={{pos=origin}},
    candidates={{work=origin, standing={x=0,y=0,z=0}, demand=1},
        {work=origin, standing={x=2,y=1,z=0}, demand=2},
        {work=origin, standing={x=-4,y=0,z=0}, demand=2},
        {work=origin, standing=origin, demand=0}},
})
assert(table.concat(gather, ",") == "2,3,1")
local oversized = {}
for i=1,129 do oversized[i] = {pos=origin} end
assert(#core.native_mob_rank_route_anchors({origin=origin,candidates=oversized}) == 0)
core.register_native_mob("test:mob", {
    initial_properties = {hp_max = 23},
    behavior = "rat", walk_speed = 1.25, jump_height = 1.5, drop_height = 1,
    herd_strength = 0.65, herd_radius = 10, herd_spacing = 1.5,
    spawn_min_temperature = -10, spawn_max_temperature = 35,
    spawn_min_humidity = 25, spawn_max_humidity = 75,
    flee_lua_entities = {"test:lua_threat"}, flee_radius = 6,
    avoid_nodes = {"group:mob_hazard"},
    food_nodes = {"group:mob_forage"}, food_interval = 8, food_seek_fraction = 1,
    food_node_level_step = 16,
    hunger_max = 100, hunger_initial = 42,
    on_activate = function(self, state) self.saved = state end,
    get_staticdata = function(self) return self.saved .. ":" .. self.name end,
})
core.register_native_mob("test:deep_water_shark", {
    initial_properties = {hp_max = 20, physical = false},
    swims = true, water_depth_seek_min = 24, water_depth_seek_max = 48,
})
assert(not pcall(core.register_native_mob, "test:invalid_deep_water_shark", {
    initial_properties = {hp_max = 20, physical = false},
    swims = true, water_depth_seek_min = 24, water_depth_seek_max = 49,
}))
core.register_entity(":test:lua_threat", {initial_properties = {physical = false}})
core.register_node(":test:hazard", {walkable = false, groups = {mob_hazard = 1}})
assert(not pcall(core.register_native_mob_spawn, "test:mob", {
    nodes = {"group:soil"}, biomes = {},
}))
assert(not pcall(core.register_native_mob_spawn, "test:mob", {
    nodes = {"group:soil"}, surface_slope_min = 4, surface_slope_max = 3,
}))
assert(not pcall(core.register_native_mob_spawn, "test:mob", {
    nodes = {"group:soil"}, surface_slope_max = 9,
}))
assert(not pcall(core.register_native_mob_spawn, "test:mob", {
    nodes = {"group:soil"}, biomes = {"grassland", false},
}))
assert(not pcall(core.register_native_mob_spawn, "test:mob", {
    nodes = {"group:soil"}, allow_missing_biome = "yes",
}))
assert(not pcall(core.register_native_mob_spawn, "test:mob", {
    nodes = {"group:soil"}, progression_min_radius = 100, progression_max_radius = 50,
}))
assert(not pcall(core.register_native_mob_spawn, "test:mob", {
    nodes = {"group:soil"}, progression_max_radius = 90000,
}))
for _, bands in ipairs({{-1, 1}, {2, 1}, {0, 16}, {0.5, 1}}) do
    assert(not pcall(core.register_native_mob_spawn, "test:mob", {
        nodes = {"group:soil"}, region_min_band = bands[1], region_max_band = bands[2],
    }))
end
for _, depth in ipairs({{10, 5, 32, 0, 0}, {0, 513, 32, 0, 0}, {0, 10, 0, 0, 0},
        {0, 10, 32, 2, 0}, {0, 10, 32, 65, 0}, {0, 10, 32, 0, 25}}) do
    assert(not pcall(core.register_native_mob_spawn, "test:mob", {
        nodes = {"group:soil"}, depth_min = depth[1], depth_max = depth[2],
        surface_search = depth[3], roof_max_distance = depth[4] ~= 0 and depth[4] or nil,
        entrance_max_distance = depth[5] ~= 0 and depth[5] or nil,
    }))
end
core.register_native_mob_spawn("test:mob", {
    nodes = {"group:soil"}, biomes = {"grassland"}, allow_missing_biome = true,
    progression_min_radius = 100, progression_max_radius = 200,
    region_min_band = 1, region_max_band = 3,
    depth_min = 4, depth_max = 24, surface_search = 96, roof_max_distance = 32,
    surface_slope_min = 1, surface_slope_max = 3,
    entrance_max_distance = 20,
})
assert(core.registered_native_mob_spawns["test:mob"].surface_slope_min == 1 and
        core.registered_native_mob_spawns["test:mob"].surface_slope_max == 3)
local rule = core.registered_native_mob_spawns["test:mob"]
do
    local names = {"missing", "invalid", "disabled", "test:mob", "test:mob"}
    local rules = {
        invalid = true,
        disabled = {enabled = false},
        ["test:mob"] = rule,
    }
    for i = 1, 10 do
        local name, selected = core.native_mob_choose_spawn_rule(names, rules, 0.5)
        assert(name == "test:mob" and selected == rule)
    end
    local name, selected = core.native_mob_choose_spawn_rule(
        {"missing", "invalid", "disabled"}, rules, 0.5)
    assert(name == nil and selected == nil)
end
assert(rule.biomes[1] == "grassland" and rule.allow_missing_biome == true)
assert(rule.progression_min_radius == 100 and rule.progression_max_radius == 200)
assert(rule.region_min_band == 1 and rule.region_max_band == 3)
assert(rule.depth_min == 4 and rule.depth_max == 24 and rule.surface_search == 96 and
       rule.roof_max_distance == 32 and rule.entrance_max_distance == 20)
core.register_native_mob("test:unbounded_climate", {initial_properties = {}})
core.register_native_mob_spawn("test:unbounded_climate", {
    nodes = {"group:soil"},
})
core.register_native_mob("test:copied_unbounded_climate",
    table.copy(core.registered_native_mobs["test:unbounded_climate"]))
core.register_native_mob_spawn("test:copied_unbounded_climate", {
    nodes = {"group:soil"},
})
core.register_native_mob("test:wide_climate", {
    initial_properties = {}, spawn_min_temperature = -32768, spawn_max_temperature = 100,
})
core.register_native_mob_spawn("test:wide_climate", {nodes = {"group:soil"}})
assert(not pcall(core.validate_native_mob_definitions))
core.registered_native_mobs["test:unbounded_climate"] = nil
core.registered_native_mob_spawns["test:unbounded_climate"] = nil
core.registered_native_mobs["test:copied_unbounded_climate"] = nil
core.registered_native_mob_spawns["test:copied_unbounded_climate"] = nil
for i = #core.native_mob_spawn_order, 1, -1 do
	if core.native_mob_spawn_order[i] == "test:unbounded_climate" or
			core.native_mob_spawn_order[i] == "test:copied_unbounded_climate" then
        table.remove(core.native_mob_spawn_order, i)
    end
end
assert(rule.weight == 1 and rule.min_player_distance == 16 and
       rule.max_player_distance == 48 and rule.min_light == 0 and
       rule.max_light == 15 and rule.max_population == 64 and
       rule.max_per_block == 4 and not rule.requires_dark)
assert(not pcall(core.register_native_mob, "test:invalid_growth", {
    initial_properties = {}, growth_initial_scale = 0.5,
}))
assert(not pcall(core.register_native_mob, "test:invalid_jump", {
    initial_properties = {}, jump_height = 4.5,
}))
assert(not pcall(core.register_native_mob, "test:invalid_drop", {
    initial_properties = {}, drop_height = -0.5,
}))
core.register_native_mob("test:unlimited_drop", {
    initial_properties = {}, drop_height = -1,
})
assert(not pcall(core.register_native_mob, "test:invalid_humidity", {
    initial_properties = {}, spawn_min_humidity = 80, spawn_max_humidity = 20,
}))
assert(not pcall(core.register_native_mob, "test:invalid_herd", {
    initial_properties = {}, herd_radius = 3, herd_spacing = 4,
}))
assert(not pcall(core.register_native_mob, "test:invalid_bite", {
    initial_properties = {}, food_node_level_step = 256,
}))
core.register_native_mob("test:shadow_npc", {
    initial_properties = {}, behavior = "npc", brain_mode = "shadow",
    brain_model = "",
})
core.register_native_mob("test:shadow_grazer", {
    initial_properties = {}, behavior = "cow", brain_mode = "shadow",
    brain_model = "",
})
assert(not pcall(core.register_native_mob, "test:invalid_brain_mode", {
    initial_properties = {}, behavior = "rat", brain_mode = "autonomous",
}))
core.register_native_mob("test:shadow_rat", {
    initial_properties = {}, behavior = "rat", brain_mode = "shadow",
    brain_model = "",
})
assert(not pcall(core.register_native_mob, "test:invalid_handling", {
    initial_properties = {}, food_handle_seconds = 61,
}))
assert(not pcall(core.register_native_mob, "test:invalid_groups", {
    initial_properties = {}, groups = {"bad group"},
}))
assert(not pcall(core.register_native_mob, "test:invalid_faction", {
    initial_properties = {}, faction = 12,
}))
assert(not pcall(core.register_native_mob, "test:missing_player_policy", {
    initial_properties = {}, hunt_players = true,
}))
assert(not pcall(core.register_native_mob, "test:invalid_relation", {
    initial_properties = {}, hunt_factions = {12},
}))
assert(not pcall(core.register_native_mob, "test:invalid_retaliation", {
    initial_properties = {}, retaliation_seconds = -1,
}))
core.register_native_mob("test:slots_definition", {
    initial_properties = {},
    stats = {energy = {min = 0, max = 100, initial = 20, rate = -0.25,
        seek_food = true}},
    food_stats = {energy = 10},
})
assert(not pcall(core.register_native_mob, "test:stat_without_food", {
    initial_properties = {}, stats = {energy = {seek_food = true}},
}))
assert(not pcall(core.register_native_mob, "test:reserved_stat", {
    initial_properties = {}, stats = {hp = {initial = 5}},
}))
assert(not pcall(core.register_native_mob, "test:unknown_food_stat", {
    initial_properties = {}, food_stats = {energy = 5},
}))
-- The native spawn-storage controller owns load state, retry, recovery and saves.
local spawn_store = {value = ""}
spawn_store.get_string = function(_, key)
    if key == "spawn_markers_v1" then return spawn_store.value end
    return ""
end
spawn_store.set_string = function(_, key, value)
    if key == "spawn_markers_v1" then spawn_store.value = value end
    return true
end
local spawn_storage = core.native_mob_spawn_storage_context(spawn_store, 30000, 1875)
assert(type(spawn_storage) == "userdata")
assert(core.native_mob_spawn_storage_valid_gametime(200))
assert(not core.native_mob_spawn_storage_valid_gametime(0/0))
assert(core.native_mob_spawn_storage_key("test:mob", {x=1, y=2, z=3}) ==
    "test:mob@1:2:3")
assert(core.native_mob_spawn_storage_ensure_markers(spawn_storage, 200))
assert(core.native_mob_spawn_storage_markers_loaded(spawn_storage))
local spawn_markers = core.native_mob_spawn_storage_get_markers(spawn_storage)
assert(type(spawn_markers) == "table" and next(spawn_markers) == nil)
local scan_markers, marker_retry, marker_index, marker_save =
    core.native_mob_spawn_storage_marker_scan_state(spawn_storage)
assert(scan_markers == spawn_markers and marker_retry == 30 and
    type(marker_index) == "userdata" and type(marker_save) == "function")
assert(core.native_mob_spawn_storage_begin_marker(spawn_storage, "test:mob",
    {x=0, y=0, z=0}, 60, 200))
assert(spawn_markers["test:mob@0:0:0"] ~= nil)
assert(spawn_store.value:find("test:mob@0:0:0", 1, true))
assert(core.native_mob_spawn_storage_finish_marker(spawn_storage, "test:mob",
    {x=0, y=0, z=0}, 60, 200))
assert(not core.native_mob_spawn_storage_retire_guid(spawn_storage, "test:mob",
    "missing-guid", 1000))
assert(core.native_mob_spawn_storage_ensure_cooldowns(spawn_storage, 200))
assert(type(core.native_mob_spawn_storage_get_cooldown_context(spawn_storage)) ==
    "userdata")
core.native_mob_spawn_storage_store_cooldown(spawn_storage, "test:mob",
    {x=0, y=0, z=0}, 5, 200)
assert(core.native_mob_spawn_storage_prune_cooldowns(spawn_storage, 210))
local recovered, recovery_message =
    core.native_mob_spawn_storage_recover_cooldowns(spawn_storage, "quarantine")
assert(not recovered and type(recovery_message) == "string")
core.native_mob_spawn_storage_step(spawn_storage, 1)
core.native_mob_spawn_storage_save_all(spawn_storage)
local spawn_trace = assert(core.native_mob_spawn_trace())
assert(type(spawn_trace.enabled) == "function" and type(spawn_trace.emit) == "function")
assert(type(spawn_trace.enabled()) == "boolean")
assert(type(spawn_trace.emit({
    species = "test:mob", position = {x=0, y=0, z=0}, reason = "test",
})) == "boolean")
-- The untraced attempt loop runs natively and fails closed without live terrain.
local cycle_rules = assert(core.native_mob_spawn_rule_context(
    {"test:mob"}, core.registered_native_mob_spawns))
local cycle_scheduler = core.native_mob_spawn_scheduler_context()
local cycle_blocks = assert(core.native_mob_spawn_block_context_from_rules(
    cycle_rules, 16))
local cycle_recent = core.native_mob_recent_spawn_context(4096)
local cycle_climate = core.native_mob_spawn_climate_context()
local cycle_state = {region_blocks = 0}
local cycle_executed, cycle_evaluation_us =
    core.native_mob_spawn_scheduler_run_native_attempts(
    cycle_scheduler, 1, 8, 1, {{x=0, y=0, z=0}}, cycle_rules, cycle_blocks,
    spawn_storage, cycle_recent, cycle_climate, 200, 1, {x=0, z=0}, 10,
    cycle_state)
assert(cycle_executed == 1 and type(cycle_evaluation_us) == "number",
    tostring(cycle_executed) .. ":" .. tostring(cycle_evaluation_us))
local cycle_run_state = {
    cycle = 0, elapsed = 0, cycle_time_max_ms = 0,
    evaluation_time_max_ms = 0,
}
local cycle_recent_state = {native_context = cycle_recent}
core.native_mob_spawn_scheduler_run_cycle(
    cycle_scheduler, 10, true, cycle_rules, spawn_storage, cycle_blocks,
    {x=0, z=0}, 10, cycle_recent_state, true, cycle_run_state)
assert(cycle_run_state.cycle == 0 and cycle_run_state.elapsed == 0)
-- Exercise the registered native dispatcher and removal during a failed callback.
local original_register_globalstep = core.register_globalstep
local worker_tick
core.register_globalstep = function(callback) worker_tick = callback end
local worker_scheduler = core.native_mob_worker_scheduler_context()
local worker = {village = "scheduler-test", resident = "resident"}
assert(core.native_mob_worker_scheduler_add(worker_scheduler, worker))
local worker_calls = 0
assert(core.register_native_mob_worker_scheduler(worker_scheduler, function(current)
    worker_calls = worker_calls + 1
    assert(current == worker)
    assert(core.native_mob_worker_scheduler_remove(worker_scheduler, current))
    error("expected worker failure")
end))
core.register_globalstep = original_register_globalstep
worker_tick(0.1)
assert(worker_calls == 0)
worker_tick(0.15)
assert(worker_calls == 1)
worker_tick(0.25)
assert(worker_calls == 1)
-- Route graph construction, collection, layer transitions and bounded searches.
do
    assert(core.native_earth_mob_anchor_source_key({kind=1, source_type="n",
        source_id="42", pos={x=1,y=2,z=3}}) == "1:n:42")
    assert(core.native_earth_mob_anchor_source_key({kind=7, source_type="w",
        source_id="shop", pos={x=-1,y=2,z=3}}) == "7:w:shop:-1:2:3")
    assert(core.native_earth_mob_anchor_source_count({["1:n:42"]=2}, "1:n:42") == 2)
    local source_counts = {["1:n:42"] = 1}
    assert(core.native_earth_mob_anchor_source_count_adjust(
        source_counts, "1:n:42", 1) == 2)
    assert(core.native_earth_mob_anchor_source_count_adjust(
        source_counts, "1:n:42", -1) == 1)
    assert(core.native_earth_mob_anchor_source_count_adjust(
        source_counts, "1:n:42", -1) == 0)
    assert(source_counts["1:n:42"] == nil)
    local function street(id, routes, layer, node, y)
        return {kind=1, source_type="n", source_id=tostring(id),
            source_node_id=node, route_layer=layer,
            pos={x=id, y=y or 0, z=0}, connected_routes=routes}
    end
    local first = street(1, {"10", "11"}, 0, "first")
    local second = street(2, {"11", "12"}, 0, "second")
    local third = street(3, {"12", "13"}, 0, "third")
    local anchors = core.native_earth_mob_route_graph_collect(
        {{key="1:n:1", anchor=first}}, {["0:0:0"]={second, third}},
        {["1:n:1"]=1, ["1:n:2"]=1, ["1:n:3"]=1}, 8,
        {x=0, y=0, z=0}, 80, 128)
    assert(#anchors == 3 and anchors[1].anchor == first)
    local connected = core.native_earth_mob_route_graph_compute(anchors, "10", 10)
    assert(connected["10"] and connected["11"] and connected["12"] and connected["13"])
    local limited = core.native_earth_mob_route_graph_compute(anchors, "10", 2)
    assert(limited["10"] and limited["11"] and not limited["12"])
    local distances = core.native_earth_mob_route_graph_distances(anchors, {"13"}, 10)
    assert(distances["13"] == 0 and distances["12"] == 1 and distances["10"] == 3)
    local short = core.native_earth_mob_route_graph_distances(anchors, {"13"}, 2)
    assert(short["12"] == 1 and short["10"] == nil)
    local a = street(5, {"a", "b"}, 0, "cross", 0)
    local b = street(5, {"c", "d"}, 1, "cross", 1)
    local layers = {{anchor=a}, {anchor=b}}
    assert(core.native_earth_mob_route_graph_compute(layers, "a", 10)["d"])
    b = street(5, {"c", "d"}, 1, "cross", 2)
    layers = {{anchor=a}, {anchor=b}}
    assert(not core.native_earth_mob_route_graph_compute(layers, "a", 10)["d"])
    local conflict = {{anchor=street(1, {"x", "y"}, 0, "a")},
        {anchor=street(2, {"x", "z"}, 1, "b")}}
    assert(next(core.native_earth_mob_route_graph_compute(conflict, "x", 10)) == nil)
    local ambiguous = core.native_earth_mob_route_graph_collect(
        {{key="1:n:1", anchor=first}}, {["0:0:0"]={second, third}},
        {["1:n:1"]=1, ["1:n:2"]=2, ["1:n:3"]=1}, 8)
    assert(#ambiguous == 2)
end
local earth_anchors = {}
for i = 1, 40 do
    earth_anchors[i] = {anchor = {route_id = "route" .. (i % 4)}}
end
assert(core.native_earth_mob_population_target(earth_anchors, 12, "day") == 10)
assert(core.native_earth_mob_population_target(earth_anchors, 12, "weekend") == 8)
assert(core.native_earth_mob_population_target(earth_anchors, 12, "home") == 5)
assert(core.native_earth_mob_population_target({}, 12, "day") == 0)
assert(core.native_earth_mob_population_target(earth_anchors, 0, "day") == 0)
local aquatic_ok, aquatic_reason = core.native_earth_mob_aquatic_site(
    "missing:aquatic", {x=0, y=0, z=0})
assert(aquatic_ok == false and aquatic_reason == "aquatic_species_unavailable")
local shark_ok, shark_reason = core.native_earth_mob_aquatic_site(
    "test:deep_water_shark", {x=0, y=0, z=0})
assert(shark_ok == false and shark_reason == "unloaded")
local calendar_day, calendar_time =
    core.native_earth_mob_local_calendar(90, 10, 0.5, true, 0)
assert(calendar_day == 10 and math.abs(calendar_time - 0.75) < 1e-9)
calendar_day, calendar_time =
    core.native_earth_mob_local_calendar(90, 10, 0.9, true, 0)
assert(calendar_day == 11 and math.abs(calendar_time - 0.15) < 1e-9)
calendar_day, calendar_time =
    core.native_earth_mob_local_calendar(200, 10, 0.9, true, 0)
assert(calendar_day == 10 and calendar_time == 0.9)
calendar_day, calendar_time =
    core.native_earth_mob_local_calendar(90, 10, 0.9, false, 0)
assert(calendar_day == 10 and calendar_time == 0.9)
local failure_jobs = {{id = "a", route_failure_count = 7}, {id = "b"}}
local failure_index, failure_previous, failure_count =
    core.native_village_record_route_failure(failure_jobs, "a")
assert(failure_index == 1 and failure_previous == 7 and failure_count == 8 and
    failure_jobs[1].route_failure_count == 8)
failure_index, failure_previous, failure_count =
    core.native_village_record_route_failure(failure_jobs, "a")
assert(failure_index == 1 and failure_count == 8)
failure_index, failure_previous, failure_count =
    core.native_village_record_route_failure(failure_jobs, "b")
assert(failure_index == 2 and failure_previous == nil and failure_count == 1 and
    failure_jobs[2].route_failure_count == 1)
assert(core.native_village_record_route_failure(failure_jobs, "missing") == nil)
local harvest_jobs = {
    {id = "j1", kind = "gather", harvest_phase = "harvested",
        source_guid = "g1"},
    {id = "j2", kind = "gather", harvest_phase = "harvested",
        source_guid = "g2"},
}
assert(core.native_village_harvest_drop_owned(harvest_jobs, "g1", "j1"))
assert(not core.native_village_harvest_drop_owned(harvest_jobs, "g1", "j2"))
assert(core.native_village_harvest_drop_owned(harvest_jobs, "g2"))
assert(not core.native_village_harvest_drop_owned(harvest_jobs, "missing"))
local route_delay, route_failures = core.native_village_blocked_route_delay(nil)
assert(route_delay == 60 and route_failures == 1)
route_delay, route_failures = core.native_village_blocked_route_delay(3)
assert(route_delay == 240 and route_failures == 3)
route_delay, route_failures = core.native_village_blocked_route_delay(20)
assert(route_delay == 1800 and route_failures == 8)
route_delay, route_failures = core.native_village_blocked_route_delay("bad")
assert(route_delay == 60 and route_failures == 1)
local grade_ok, grade_reason = core.native_village_inspect_grade_change(
    {x=0, y=0, z=0}, "", "cut")
assert(grade_ok == false and grade_reason ==
    "grade cell has unsafe or missing foundation support")
local grade_invalid, grade_invalid_reason =
    core.native_village_inspect_grade_change({x=0, y=0, z=0}, "", "bad")
assert(grade_invalid == false and grade_invalid_reason ==
    "invalid grade inspection")
local postpone_job = {kind = "gather"}
local postpone_resident, postpone_job_delay =
    core.native_village_postpone_retry(postpone_job, "r", false)
assert(postpone_resident == 0 and postpone_job_delay == 15)
postpone_resident, postpone_job_delay =
    core.native_village_postpone_retry(postpone_job, "r", true)
assert(postpone_resident == 15 and postpone_job_delay == 0)
postpone_job.managed_adapter = "bootstrap_flora"
postpone_resident, postpone_job_delay =
    core.native_village_postpone_retry(postpone_job, "r", false)
assert(postpone_resident == 30 and postpone_job_delay == 0)
postpone_resident, postpone_job_delay =
    core.native_village_postpone_retry(postpone_job, nil, false)
assert(postpone_resident == 0 and postpone_job_delay == 15)
postpone_resident, postpone_job_delay =
    core.native_village_postpone_retry(postpone_job, nil, true)
assert(postpone_resident == 0 and postpone_job_delay == 0)
local index_jobs = {{id = "a"}, {id = "b"}}
assert(core.native_mob_job_index(index_jobs, "b") == 2)
assert(core.native_mob_job_index(index_jobs, "missing") == nil)
assert(core.native_mob_stable_mining_support("missing:node") == nil)
assert(core.native_mob_stable_mining_support("air") == false)
local pickup_jobs = {{id = "j1", kind = "gather", harvest_phase = "harvested",
    source_guid = "g1", pickup_failures = 2}}
local pickup_index, pickup_previous, pickup_count =
    core.native_village_record_pickup_failure(pickup_jobs, "j1", "g1")
assert(pickup_index == 1 and pickup_previous == 2 and pickup_count == 3 and
    pickup_jobs[1].pickup_failures == 3)
pickup_index, pickup_previous, pickup_count =
    core.native_village_record_pickup_failure(pickup_jobs, "j1", "g1")
assert(pickup_index == 1 and pickup_count == 3)
assert(core.native_village_record_pickup_failure(pickup_jobs, "j1", "other") == nil)
local copy_jobs = {{id = "j1", kind = "gather", x = 1}, {id = "j2",
    kind = "build"}}
local copied_job = core.native_village_copy_job(copy_jobs, "j1", "gather")
assert(copied_job and copied_job.id == "j1" and copied_job.x == 1)
copied_job.x = 2
assert(copy_jobs[1].x == 1)
assert(core.native_village_copy_job(copy_jobs, "j1", "build") == nil)
local field_jobs = {{id = "a", value = 1}, {id = "b", value = 2}}
assert(core.native_village_job_field(field_jobs, "b", "value") == 2)
assert(core.native_village_job_field(field_jobs, "missing", "value") == nil)
assert(core.native_village_job_field(field_jobs, "a", "missing") == nil)
assert(core.native_village_select_resident_role(
    {residents = {}, jobs = {}}, 12, nil) == "farmer")
assert(core.native_village_select_resident_role(
    {residents = {}, jobs = {}, alarm = true}, 12, nil) == "guard")
assert(core.native_village_select_resident_role(
    {residents = {}, jobs = {}}, 12, {reliable = true, meals = 0}) == "farmer")
local stock_village = {
    residents = {r1 = {transfer = {index = 2}}, r2 = {}},
    jobs = {
        {id = "j1", kind = "process", processing_phase = "prepared",
            slots = {[3] = true}, output_slot = {index = 4}},
        {id = "j2", kind = "gather",
            sapling_reservation = {index = 5, name = "a:b", count = 2}},
    },
    operations = {{phase = "prepared", kind = "shop_purchase",
        stock_changes = {[6] = true}}},
}
local stock_locked, stock_saplings, stock_hard =
    core.native_village_stock_pending_slots(stock_village, "r2", "j2")
assert(stock_locked[2] and stock_hard[2])
assert(stock_locked[3] and stock_hard[3])
assert(stock_locked[4] and stock_hard[4])
assert(not stock_locked[5] and not stock_saplings[5])
assert(stock_locked[6] and stock_hard[6])
local stock_locked2 = core.native_village_stock_pending_slots(
    stock_village, "r1", nil)
assert(not stock_locked2[2])
local _, stock_saplings_all = core.native_village_stock_pending_slots(
    stock_village, nil, nil)
assert(stock_saplings_all[5] == 2)
local food_stacks = {"a:meal 2", "b:wood 5", ""}
local food_village = {residents = {
    r1 = {transfer = {kind = "wield"}},
    r2 = {transfer = {index = 1, kind = "meal"}},
}}
local food_reservations = {j1 = {slots = {[2] = true}}}
local food = core.native_village_food_reserve(food_stacks,
    food_village.residents, food_reservations, {}, {["a:meal"] = 1}, 3)
assert(food.meals == 0 and food.residents == 2 and food.daily_budget == 6 and
    food.pending_transfers == 1 and food.reliable == false)
local food2 = core.native_village_food_reserve({"a:meal 2"}, {r1 = {}}, {},
    {}, {["a:meal"] = 2}, 3)
assert(food2.meals == 4 and food2.residents == 1 and food2.daily_budget == 3 and
    food2.pending_transfers == 0 and food2.reliable == true)
local input_village = {residents = {
    r1 = {inventory = {"a:wood 2"}, transfer = {kind = "wield"}},
    r2 = {inventory = {}, transfer = {kind = "meal", before = "b:food 1",
        after = "b:food 1"}},
    r3 = {carried = "a:wood 1"},
}}
local input_stacks = {"a:wood 5", "b:stone 4", ""}
local input_reservations = {j1 = {slots = {[2] = {name = "b:stone", count = 3}}}}
local stock_inputs = core.native_village_stock_inputs(input_village,
    input_stacks, input_reservations, {[1] = true})
assert(stock_inputs.counts["a:wood"] == 5 and stock_inputs.counts["b:stone"] == 4)
assert(stock_inputs.locked["a:wood"] == 5 and stock_inputs.locked["b:stone"] == 4)
assert(stock_inputs.reserved["b:stone"] == 3)
assert(stock_inputs.carried["a:wood"] == 3)
assert(stock_inputs.pending_by_item["b:food"] == 1)
assert(stock_inputs.pending_transfer_count == 2)
assert(stock_inputs.unknown_pending_count == 0)
assert(stock_inputs.residents == 3)
local shortage_village = {
    residents = {},
    stock_targets = {["a:wood"] = {base = 1, per_resident = 2}},
    job_stock_targets = {["b:stone"] = 1},
}
local shortage_inputs = {
    counts = {["a:wood"] = 1}, locked = {}, reserved = {}, carried = {},
    pending_by_item = {}, residents = 2, pending_transfer_count = 0,
    unknown_pending_count = 0,
}
local shortages = core.native_village_stock_shortages(shortage_village,
    shortage_inputs, {["c:food"] = 3}, {["b:stone"] = 2})
assert(#shortages == 3)
assert(shortages[1].name == "a:wood" and shortages[1].desired == 5 and
    shortages[1].shortage == 4 and shortages[1].unmet == 4)
assert(shortages[2].name == "b:stone" and shortages[2].desired == 3)
assert(shortages[3].name == "c:food" and shortages[3].desired == 3)
local stow_inventory = {"a:wood 10", ""}
local stowed = core.native_village_apply_stow_plan(stow_inventory, "a:wood 5", 8,
    false)
assert(stowed and stowed[1] == "a:wood 15" and stow_inventory[1] == "a:wood 10")
local appended = core.native_village_apply_stow_plan({"a:wood 1", ""},
    "b:stone 2", 8, false)
assert(appended and appended[2] == "b:stone 2")
local take_inventory = {"a:wood 10"}
local take_plan = core.native_village_apply_take_plan(take_inventory, "a:wood", 3)
assert(take_plan and take_plan.inventory[1] == "a:wood 7" and
    take_plan.taken == "a:wood 3")
assert(take_inventory[1] == "a:wood 10")
assert(core.native_village_apply_take_plan(take_inventory, "a:wood", 99) == false)
local select_stacks = {"a:wood 5", "b:stone 3", "a:wood 2"}
local selected_slots = core.native_village_select_reservation_slots(
    select_stacks, {"a:wood"}, {["a:wood"] = 6}, {})
assert(selected_slots[1].count == 5 and selected_slots[3].count == 1 and
    selected_slots[1].locked == 5)
local used_slots = core.native_village_select_reservation_slots(
    select_stacks, {"a:wood"}, {["a:wood"] = 2}, {[1] = true})
assert(used_slots[3].count == 2 and not used_slots[1])
assert(core.native_village_select_reservation_slots(select_stacks, {"a:wood"},
    {["a:wood"] = 99}, {}) == false)
local sapling_ok = core.native_village_validate_sapling_reservation(
    {"a:sapling 5"}, {index = 1, name = "a:sapling", count = 3}, {[1] = 1}, {})
assert(sapling_ok)
local sapling_bad, sapling_reason =
    core.native_village_validate_sapling_reservation(
    {"a:sapling 5"}, {index = 1, name = "a:sapling", count = 5}, {[1] = 1}, {})
assert(sapling_bad == false and sapling_reason == "reserved sapling stock changed")
local slot_index, slot_stack = core.native_village_find_unreserved_slot(
    {"a:wood 1", "b:stone 2"}, "b:stone", {}, {}, {}, {})
assert(slot_index == 2 and slot_stack == "b:stone 2")
local scanned_drops = core.native_village_collect_harvest_drops(
    {["village:v1"] = true, ["other"] = true},
    function(id)
        return {jobs = {{id = "j1", kind = "gather",
            harvest_phase = "harvested", source_guid = "g1"}}}
    end)
assert(#scanned_drops == 1 and scanned_drops[1].village == "v1" and
    scanned_drops[1].job == "j1" and scanned_drops[1].guid == "g1")
assert(core.native_village_stockpile_target_in_range(
    {x = 0, y = 0, z = 0}, {x = 2, y = 0, z = 0}))
assert(not core.native_village_stockpile_target_in_range(
    {x = 0, y = 0, z = 0}, {x = 3, y = 0, z = 0}))
assert(core.native_village_unmet_stock_count({unmet = 4}) == 4)
assert(core.native_village_unmet_stock_count(
    {shortage = 10, locked = 2, carried = 3}) == 5)
local carry_village = {residents = {r1 = {carried = "a:wood 1",
    transfer = {index = 2, kind = "meal"}}}}
local carry = core.native_village_resident_carry(carry_village, "r1")
assert(carry.stack == "a:wood 1" and carry.transfer.index == 2 and
    carry.transfer.kind == "meal")
carry.transfer.index = 3
assert(carry_village.residents.r1.transfer.index == 2)
do
    local old_store_resident = core.native_village_store_resident
    local resident = {
        carried = "default:wood",
        transfer = {kind = "transfer", phase = "committed", index = 1,
            before = "default:wood 64", after = "default:wood 63",
            carried_before = "", carried_after = "default:wood"},
    }
    local source = "default:wood 64"
    core.native_village_store_resident = function(village_id, resident_id)
        assert(village_id == "v" and resident_id == "r")
        return resident
    end
    local inventory_api = {
        get_stockpile = function(village_id, force)
            assert(village_id == "v" and force == true)
            return {source}, nil
        end,
    }
    core.native_village_register_resident_inventory_api(inventory_api)
    local reconciled, reason = inventory_api.reconcile_carry_transfer(
        "v", "r", true)
    assert(reconciled == nil and reason == "transfer conflict" and
        source == "default:wood 64" and resident.transfer ~= nil)
    source = "default:wood 62"
    reconciled, reason = inventory_api.reconcile_carry_transfer(
        "v", "r", true)
    assert(reconciled == nil and reason == "transfer conflict" and
        source == "default:wood 62" and resident.transfer ~= nil)
    core.native_village_store_resident = old_store_resident
end
local batch_items = core.native_village_build_batch_items(
    {{item = "a:wood"}, {item = "b:stone"}, {item = "a:wood"}}, 2)
assert(batch_items["b:stone"] and batch_items["a:wood"] and
    not batch_items["missing"])
assert(core.native_village_store_load("bad id") == nil)
assert(core.native_village_store_save({version = 1, id = "bad id"}) == false)
assert(core.native_village_store_exists("bad id") == false)
assert(core.native_mob_sync_claim_leases("release_test", {}, 1))
local lease_token = core.native_mob_acquire_lease(
	"release_test", {}, "worker", 7, 30, nil, nil, 1)
assert(type(lease_token) == "number")
local lease_mirror = {
	[7] = {resident="worker", token=lease_token, expires=31}}
local execution = core.native_mob_execution_step(
    "release_test", "worker", 7, lease_token, 1.1, "moving")
assert(execution == "travel")
assert(core.native_mob_release_lease(
	"release_test", lease_mirror, "worker", 7, lease_token, 1.2))
assert(not core.native_mob_execution_forget(
    "release_test", "worker", 7, lease_token),
    "lease release must clear its execution session")
do
    local function item(encoded)
        local name, count = (encoded or ""):match("^(%S+)%s*(%d*)$")
        local value = {name = name or "", count = tonumber(count) or (name and 1 or 0)}
        function value:get_name() return self.name end
        function value:get_count() return self.count end
        function value:is_empty() return self.count <= 0 end
        function value:equals(other) return self:to_string() == other:to_string() end
        function value:take_item(amount) self.count = math.max(0, self.count - amount) end
        function value:set_count(amount) self.count = math.max(0, math.floor(amount or 0)) end
        function value:to_string()
            if self.count <= 0 or self.name == "" then return "" end
            return self.name .. " " .. self.count
        end
        return value
    end
    local old_item_stack = ItemStack
    local old_get_craft_result = core.get_craft_result
    local old_get_job_fields = core.native_village_store_job_fields
    local old_set_job = core.native_village_store_set_job_fields
    local old_set_resident = core.native_village_store_set_resident_fields
    local old_clear_job = core.native_village_store_clear_job_fields
    ItemStack = item
    local resident = {carried = ""}
    local job = {
        id = "process1", actor = "v", output = "default:wood 1", cook_time = 3,
        processing_phase = "prepared",
        slots = {[1] = {before = "default:tree 2", after = "default:tree 1"}},
        output_slot = {index = 2, before = "", after = "default:wood 1"},
    }
    core.native_village_store_clear_job_fields = function(id, job_id, fields)
        assert(id == "v" and job_id == job.id and #fields == 3)
        for _, field in ipairs(fields) do job[field] = nil end
        return true
    end
    core.native_village_store_set_job_fields = function(id, job_id, fields)
        assert(id == "v" and job_id == job.id)
        for field, value in pairs(fields) do job[field] = value ~= false and value or nil end
        return true
    end
    core.native_village_store_job_fields = function(id, job_id, fields)
        assert(id == "v" and job_id == job.id and type(fields) == "table")
        return job
    end
    core.native_village_store_set_resident_fields = function(id, resident_id, fields)
        assert(id == "v" and resident_id == "r1")
        for field, value in pairs(fields) do resident[field] = value end
        return true
    end
    local crafted_output, crafted_time, replacements, leftover =
        "default:wood 1", 3, {}, ""
    core.get_craft_result = function(recipe)
        assert(recipe.method == "cooking" and recipe.width == 1 and
            recipe.items[1]:get_name() == "default:tree")
        return {item = item(crafted_output), time = crafted_time,
            replacements = replacements}, {items = {item(leftover)}}
    end
    assert(core.native_mob_validate_cooking_recipe(job, "default:tree 1"))
    crafted_time = 4
    assert(not core.native_mob_validate_cooking_recipe(job, "default:tree 1"))
    crafted_time, replacements = 3, {item("default:stick 1")}
    assert(not core.native_mob_validate_cooking_recipe(job, "default:tree 1"))
    crafted_output, replacements = "default:charcoal 1", {}
    assert(not core.native_mob_validate_cooking_recipe(job, "default:tree 1"))
    crafted_output, leftover = "default:wood 1", "default:ash 1"
    assert(not core.native_mob_validate_cooking_recipe(job, "default:tree 1"))
    leftover = ""
    local unchanged_slots = {"default:tree 2", ""}
    assert(core.native_mob_reconcile_processing_prepare(
        "v", job, resident, unchanged_slots) == nil)
    assert(job.slots == nil and job.output_slot == nil and job.processing_phase == nil)
    job.slots = {[1] = {before = "default:tree 2", after = "default:tree 1"}}
    job.output_slot = {index = 2, before = "", after = "default:wood 1"}
    job.processing_phase = "prepared"
    local inventory_slots = {"default:tree 2", ""}
    local inventory = {
        get_stack = function(_, _, index) return item(inventory_slots[index]) end,
        set_stack = function(_, _, index, value) inventory_slots[index] = value:to_string() end,
    }
    assert(core.native_mob_commit_processing_inventory(
        "v", job, resident, "r1", job.slots, inventory) == "wait")
    assert(inventory_slots[1] == "default:tree 1" and inventory_slots[2] == "")
    assert(job.processing_phase == "committed" and job.processed == "default:wood 1" and
        resident.carried == "default:wood 1")
    local furnace_slots = {
        src = {"farming:flour 1"}, fuel = {"default:coal_lump 1"},
        dst = {"", "", "", ""},
    }
    local furnace_inventory = {
        get_stack = function(_, list, index) return item(furnace_slots[list][index]) end,
        set_stack = function(_, list, index, value)
            furnace_slots[list][index] = value:to_string()
        end,
    }
    local furnace_state = core.native_mob_furnace_inventory_state(furnace_inventory)
    assert(furnace_state.src[1] == "farming:flour 1" and
        furnace_state.fuel[1] == "default:coal_lump 1" and
        #furnace_state.dst == 4 and
        core.native_mob_furnace_state_matches(furnace_inventory, furnace_state))
    assert(core.native_mob_furnace_outputs_empty(furnace_inventory))
    assert(not core.native_mob_furnace_single_output(
        furnace_inventory, "farming:bread 1"))
    furnace_slots.dst[1] = "farming:bread 1"
    assert(core.native_mob_furnace_single_output(
        furnace_inventory, "farming:bread 1"))
    furnace_slots.dst[2] = "default:stone 1"
    assert(not core.native_mob_furnace_single_output(
        furnace_inventory, "farming:bread 1"))
    furnace_slots.dst[1], furnace_slots.dst[2] = "", ""
    furnace_slots.fuel[1] = "default:wood 1"
    assert(not core.native_mob_furnace_state_matches(furnace_inventory, furnace_state))
    furnace_slots.src[1], furnace_slots.fuel[1] = "", ""
    resident.carried = "farming:flour 1"
    local cook_village = {id = "v"}
    assert(core.native_mob_furnace_prepare_load(
        cook_village, job, resident, furnace_inventory, "src"))
    assert(core.native_mob_furnace_recover_pending(
        cook_village, job, resident, furnace_inventory) == "aborted")
    assert(job.pending == nil and resident.carried == "farming:flour 1")
    assert(core.native_mob_furnace_prepare_load(
        cook_village, job, resident, furnace_inventory, "src"))
    furnace_slots.src[1] = "farming:flour 1"
    assert(core.native_mob_furnace_recover_pending(
        cook_village, job, resident, furnace_inventory) == "committed")
    assert(job.pending == nil and resident.carried == "")
    furnace_slots.src[1] = ""
    resident.carried = "farming:flour 1"
    assert(core.native_mob_furnace_prepare_load(
        cook_village, job, resident, furnace_inventory, "src"))
    assert(core.native_mob_furnace_finish_load(
        job, resident, furnace_inventory, "src"))
    assert(furnace_slots.src[1] == "farming:flour 1" and resident.carried == "")
    furnace_slots.src[1], furnace_slots.fuel[1] = "", "default:coal_lump 1"
    furnace_slots.dst[1] = "farming:bread 1"
    assert(core.native_mob_furnace_commit_cooked_product(
        cook_village, job, resident, furnace_inventory, "r1",
        "farming:bread 1", "default:coal_lump 1"))
    assert(furnace_slots.dst[1] == "" and resident.carried == "farming:bread 1" and
        job.return_fuel == "default:coal_lump 1" and
        job.return_fuel_state.dst[1] == "")
    resident.carried, job.pending = "", nil
    local fuel_state = core.native_mob_furnace_inventory_state(furnace_inventory)
    assert(core.native_mob_furnace_transfer_to_resident(
        cook_village, job, resident, furnace_inventory, "r1", "fuel",
        "default:coal_lump 1", fuel_state))
    assert(furnace_slots.fuel[1] == "" and resident.carried == "default:coal_lump 1" and
        job.pending.list == "fuel" and job.pending.carry_after == "default:coal_lump 1")
    local completion_job = {
        id = 42, kind = "cook", actor = "v", work_pos = {x=3, y=4, z=5},
        return_fuel = "default:coal_lump 1", return_fuel_state = {dst={""}},
        cook_time = 5,
    }
    local completion_village = {id = "v", stockpile = {x=0, y=0, z=0}, jobs = {}}
    local completion_api = {
        get_default_furnace = function(id)
            assert(id == "v")
            return {actor="v", pos={x=3, y=4, z=5}, standing={x=3, y=5, z=5}}
        end,
        _choose_default_fuel = function(stacks, locks, excluded, cook_time)
            assert(stacks[1] == "default:coal_lump 1" and next(locks) == nil and
                excluded == nil and cook_time == 5)
            return 1, "default:coal_lump", 30
        end,
        _copy = function(value) return table.copy(value) end,
        find_standing = function(stockpile, actor)
            assert(stockpile == completion_village.stockpile and actor == "v")
            return {x=1, y=0, z=0}
        end,
        append_job_saved = function(village_value, queued)
            assert(village_value == completion_village and queued.kind == "return_fuel")
            table.insert(village_value.jobs, queued)
            return 43
        end,
    }
    assert(core.native_mob_cooking_job_completed(
        completion_api, completion_village, completion_job, "r1"))
    assert(#completion_village.jobs == 1 and
        completion_village.jobs[1].source_job_id == completion_job.id and
        completion_village.jobs[1].resident == "r1" and
        completion_village.jobs[1].expected.dst[1] == "")
    assert(core.native_mob_cooking_job_completed(
        completion_api, completion_village, completion_job, "r1"))
    assert(#completion_village.jobs == 1)
    completion_village.jobs = {{kind="return_fuel", resident="r1", actor="v",
        work_pos={x=3, y=4, z=5}, item=completion_job.return_fuel}}
    assert(core.native_mob_cooking_job_completed(
        completion_api, completion_village, completion_job, "r1"))
    assert(completion_village.jobs[1].source_job_id == completion_job.id)
    local reservation_reads = 0
    local pickup_api = {
        get_stockpile_reservation = function(id, worker, job_id, token, actor)
            assert(id == "v" and worker == "r1" and job_id == "process1" and
                token == 77 and actor == "v")
            reservation_reads = reservation_reads + 1
            if reservation_reads == 1 then return nil end
            return {[2] = {name="default:coal_lump", count=1,
                stack="default:coal_lump 2"}}
        end,
        reserve_stockpile = function(id, worker, job_id, token, actor, wanted)
            assert(id == "v" and worker == "r1" and job_id == "process1" and
                token == 77 and actor == "v" and wanted["default:coal_lump"] == 1)
            return true
        end,
        pickup_reserved_slot = function(id, worker, job_id, token, actor, slot)
            assert(id == "v" and worker == "r1" and job_id == "process1" and
                token == 77 and actor == "v" and slot == 2)
            return true
        end,
        release_stockpile = function(id, worker, job_id, token)
            assert(id == "v" and worker == "r1" and job_id == "process1" and token == 77)
        end,
    }
    local picked, picked_village, picked_job = core.native_mob_pick_cooking_stock_item(
        pickup_api, cook_village, job, "r1", {job_id="process1", token=77},
        "default:coal_lump", "fuel_item", {"fuel_item"})
    assert(picked == "picked" and picked_village == cook_village and
        picked_job == job and job.fuel_item == "default:coal_lump 1" and
        reservation_reads == 2)
    local queued = false
    local delivery_api = {queue_delivery = function(id, worker, actor, job_id)
        assert(id == "v" and worker == "r1" and actor == "v" and job_id == "process1")
        queued = true
    end}
    job.delivery_complete = true
    resident.carried = ""
    assert(core.native_mob_processed_processing_status(
        delivery_api, "v", "r1", job, resident) == "done" and not queued)
    job.delivery_complete = false
    assert(core.native_mob_processed_processing_status(
        delivery_api, "v", "r1", job, resident) == "retry" and queued)
    local registered_handler
    local process_api = {register_job_handler = function(kind, handler)
        assert(kind == "process")
        registered_handler = handler
    end}
    core.native_mob_register_processing_api(process_api)
    assert(type(process_api.find_processing_recipe) == "function" and
        type(process_api.queue_processing) == "function" and
        type(registered_handler) == "function")
    core.native_village_store_set_job_fields = old_set_job
    core.native_village_store_set_resident_fields = old_set_resident
    core.native_village_store_clear_job_fields = old_clear_job
    core.get_craft_result = old_get_craft_result
    core.native_village_store_job_fields = old_get_job_fields
    ItemStack = old_item_stack
end
core.validate_native_mob_definitions()
)";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		script->loadBuiltin();
		script->loadMod(filename, BUILTIN_MOD_NAME);
		MetricsBackend metrics;
		ServerEnvironment env(std::unique_ptr<ServerMap>(), &server, &metrics);
		MockServerActiveObject object(&env);
		object.setId(1);
		script->addObjectReference(&object);
		UASSERT(script->fm_mob_Add(object.getId(), "test:mob"));
		FmMobDefinition definition;
		script->fm_mob_GetDefinition(object.getId(), &definition);
		UASSERTEQ(std::string, definition.behavior, "rat");
		UASSERTEQ(float, definition.walk_speed, 1.25f);
		UASSERTEQ(float, definition.herd_strength, 0.65f);
		UASSERTEQ(float, definition.herd_radius, 10.0f);
		UASSERTEQ(float, definition.herd_spacing, 1.5f);
		UASSERTEQ(float, definition.jump_height, 1.5f);
		UASSERTEQ(float, definition.drop_height, 1.0f);
		UASSERTEQ(float, definition.food_interval, 8.0f);
		UASSERTEQ(u8, definition.food_node_level_step, 16);
		UASSERTEQ(float, definition.food_seek_fraction, 1.0f);
		UASSERTEQ(float, definition.spawn_min_humidity, 25.0f);
		UASSERTEQ(float, definition.spawn_max_humidity, 75.0f);
		UASSERTEQ(std::string, definition.flee_lua_entities.at(0), "test:lua_threat");
		UASSERTEQ(std::string, definition.avoid_nodes.at(0), "group:mob_hazard");
		UASSERTEQ(std::string, definition.food_nodes.at(0), "group:mob_forage");
		UASSERTEQ(float, definition.hunger_initial, 42.0f);
		ObjectProperties properties;
		script->fm_mob_GetProperties(object.getId(), &object, &properties);
		UASSERTEQ(u16, properties.hp_max, 23);
		script->fm_mob_Activate(object.getId(), "saved", 0);
		UASSERTEQ(std::string, script->fm_mob_GetStaticdata(object.getId()),
				"saved:test:mob");
		script->fm_mob_Remove(object.getId());
		script->removeObjectReference(&object);
	}
};

static TestFmMobScript g_test_instance;
