// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "server/fm_mob_environment.h"
#include "test.h"
#include "contrib/itemsao.h"
#include "emerge.h"
#include "mapgen/mg_biome.h"
#include "mock_server.h"
#include "nodedef.h"
#include "remoteplayer.h"
#include "server/fm_mob_population_index.h"
#include "server/fm_mob_sao.h"
#include "server/player_sao.h"
#include "serverenvironment.h"
#include "servermap.h"
#include "settings.h"

#include <algorithm>
#include <fstream>
#include <tuple>

namespace
{

void stepMobAndDecide(ServerEnvironment &env, FmMobSAO &mob, float dtime)
{
	mob.step(dtime, false);
	env.getMobEnvironment().refreshMobPlayerSnapshot();
	env.getMobEnvironment().refreshMobSpatialSnapshot();
	env.getMobEnvironment().runMobDecisions();
}

void stepEnvironmentAndDecide(ServerEnvironment &env, float dtime)
{
	env.step(dtime);
	env.getMobEnvironment().refreshMobPlayerSnapshot();
	env.getMobEnvironment().refreshMobSpatialSnapshot();
	env.getMobEnvironment().runMobDecisions();
}

class ScopedMobTestSettings
{
public:
	ScopedMobTestSettings() :
			m_original_gravity(g_settings->getFloat("movement_gravity")),
			m_original_workers(g_settings->get("fm_mob_workers"))
	{
		g_settings->setFloat("movement_gravity", 9.81f);
		g_settings->set("fm_mob_workers", "0");
	}
	~ScopedMobTestSettings()
	{
		g_settings->setFloat("movement_gravity", m_original_gravity);
		g_settings->set("fm_mob_workers", m_original_workers);
	}

private:
	float m_original_gravity;
	std::string m_original_workers;
};

}

class TestMobObserver : public PlayerSAO
{
public:
	using PlayerSAO::PlayerSAO;

	void removingFromEnvironment() override
	{
		if (auto *player = getPlayer())
			player->setPlayerSAO(nullptr);
		ServerActiveObject::removingFromEnvironment();
	}
};

class TestFmMobLifecycle : public TestBase
{
public:
	TestFmMobLifecycle() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMobLifecycle"; }
	void runTests(IGameDef *gamedef) override
	{
		TEST(testSaveAndRestore, gamedef);
		TEST(testPopulationRegionCounts);
		TEST(testMobTierSettingsCache);
		TEST(testNativeSpawnSupport);
		TEST(testGrowth);
		TEST(testShoreEscape);
	}

	void testPopulationRegionCounts()
	{
		FmMobPopulationIndex population;
		population.addActive(
				1, "freeminer:rat", "rat-1", true, {0, 0, 0}, false, {}, {}, 0);
		population.addActive(
				2, "freeminer:rat", "rat-2", false, {110, 0, 0}, false, {}, {}, 1);
		population.addActive(
				3, "freeminer:rat", "rat-3", true, {130, 0, 0}, false, {}, {}, 2);
		population.addActive(
				4, "freeminer:sheep", "sheep-1", true, {10, 0, 0}, false, {}, {}, 0);
		UASSERTEQ(size_t, population.activeCount(), 4);
		UASSERTEQ(size_t, population.activeWildCount(), 3);
		UASSERTEQ(size_t, population.activeManagedCount(), 1);
		UASSERTEQ(size_t, population.activeDistanceTierCounts()[0], 2);
		UASSERTEQ(size_t, population.activeDistanceTierCounts()[1], 1);
		UASSERTEQ(size_t, population.activeDistanceTierCounts()[2], 1);
		population.updateActiveDistanceTier(3, 0);
		UASSERTEQ(size_t, population.activeDistanceTierCounts()[0], 3);
		UASSERTEQ(size_t, population.activeDistanceTierCounts()[2], 0);
		const auto sparse_buckets = population.countActiveSpecies(
				"freeminer:rat", {0, 0, 0}, 120.0f, 0.0f, {0, 0, 0});
		UASSERTEQ(size_t, sparse_buckets.region, 2);
		for (u16 i = 0; i < 32; ++i)
			population.addActive(static_cast<u16>(100 + i), "test:far_mob",
					"far-" + std::to_string(i), false,
					{10000.0f + static_cast<float>(i) * 200.0f, 0, 0});
		const auto within_radius = population.countActiveSpecies(
				"freeminer:rat", {0, 0, 0}, 120.0f, 0.0f, {0, 0, 0});
		UASSERTEQ(size_t, within_radius.region, sparse_buckets.region);
		population.updateActivePosition(2, {200, 0, 0});
		population.removeActive(2);
		UASSERTEQ(size_t, population.activeCount(), 35);
		UASSERTEQ(size_t, population.activeManagedCount(), 32);
		const auto after_move = population.countActiveSpecies(
				"freeminer:rat", {0, 0, 0}, 120.0f, 0.0f, {0, 0, 0});
		UASSERTEQ(size_t, after_move.region, 1);
	}

	void testMobTierSettingsCache()
	{
		const std::string original_near = g_settings->get("fm_mob_near_distance");
		const std::string original_mid = g_settings->get("fm_mob_mid_distance");
		const std::string original_update =
				g_settings->get("fm_mob_tier_update_interval");
		float near_after_change = 0.0f;
		float mid_after_clamp = 0.0f;
		float update_after_clamp = 0.0f;
		{
			FmMobTierSettings settings;
			UASSERT(g_settings->set("fm_mob_near_distance", "23"));
			near_after_change = settings.nearDistance();
			UASSERT(g_settings->set("fm_mob_mid_distance", "17"));
			mid_after_clamp = settings.midDistance();
			UASSERT(g_settings->set("fm_mob_tier_update_interval", "0"));
			update_after_clamp = settings.updateInterval();
			UASSERT(g_settings->set("fm_mob_mid_distance", original_mid));
			UASSERT(g_settings->set("fm_mob_near_distance", original_near));
			UASSERT(g_settings->set("fm_mob_tier_update_interval", original_update));
		}
		UASSERTEQ(float, near_after_change, 23.0f);
		UASSERTEQ(float, mid_after_clamp, 23.0f);
		UASSERTEQ(float, update_after_clamp, 0.05f);
	}

	void testShoreEscape()
	{
		ScopedMobTestSettings settings;
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"(
core.register_native_mob("test:air_seeker", {
    initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
        collisionbox = {-0.2,-0.1,-0.2,0.2,0.3,0.2}, static_save = true},
    behavior = "wander", swims = true, wander = false, walk_speed = 4,
    jump_height = 1.25, drop_height = 1,
    hunger_max = 0, food_radius = 0, decision_interval = 0.25,
    breath_max = 4, breath_drain = 3, breath_recovery = 1,
    breathes_in_air = true, breathes_in_water = false,
})
shore_protection_enabled = false
core.is_protected = function(pos) return shore_protection_enabled and pos.x<=5 end
)";
			std::ofstream world(server.getWorldPath() + DIR_DELIM "world.mt");
			world << "backend = dummy\n";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		script->loadBuiltin();
		script->loadMod(filename, BUILTIN_MOD_NAME);
		MetricsBackend metrics;
		EmergeManager emerge(&server, &metrics);
		auto map = std::make_unique<ServerMap>(
				server.getWorldPath(), &server, &emerge, &metrics);
		UASSERT(map->settings_mgr.makeMapgenParams());
		ServerEnvironment env(std::move(map), &server, &metrics);
		env.loadMeta();
		script->initializeEnvironment(&env);
		const auto force_loading_file = getTestTempFile();
		{
			std::ofstream out(force_loading_file);
			out << "core.forceload_block({x=0,y=0,z=0})\n";
		}
		script->loadMod(force_loading_file, BUILTIN_MOD_NAME);
		auto *shore_block = env.getMap().emergeBlock(v3pos_t(0, 0, 0), true);
		UASSERT(shore_block);
		env.forceActivateBlock(shore_block);

		RemotePlayer observer("shore_observer", server.idef());
		auto observer_sao = std::make_shared<TestMobObserver>(&env, &observer, 1, true);
		UASSERT(env.addActiveObject(observer_sao) != 0);
		observer_sao->setBasePosition(v3f(0, 5 * BS, 8 * BS));
		observer_sao->setWantedRange(4);

		auto *node_defs = const_cast<NodeDefManager *>(server.ndef());
		ContentFeatures water;
		water.name = "test:shore_water";
		water.walkable = false;
		water.liquid_type = LIQUID_SOURCE;
		water.groups["water"] = 1;
		const content_t water_id = node_defs->set("test:shore_water", std::move(water));
		ContentFeatures bank;
		bank.name = "test:shore_bank";
		const content_t bank_id = node_defs->set("test:shore_bank", std::move(bank));
		// Dummy maps use CONTENT_IGNORE, not air, for cells that are not assigned.
		for (pos_t x = 4; x <= 11; ++x)
			for (pos_t y = 3; y <= 10; ++y)
				for (pos_t z = 6; z <= 10; ++z)
					env.getMap().setNode(v3pos_t(x, y, z), MapNode(CONTENT_AIR));
		for (pos_t x = 6; x <= 10; ++x)
			for (pos_t y = 4; y <= 7; ++y)
				for (pos_t z = 7; z <= 9; ++z)
					env.getMap().setNode(v3pos_t(x, y, z), MapNode(water_id));
		// The shoreline node is the floor; the mob needs air at its feet and
		// head, with actual support under it to leave the water.
		env.getMap().setNode(v3pos_t(5, 3, 8), MapNode(bank_id));

		auto spawn = [&] {
			auto mob = std::make_shared<FmMobSAO>(
					&env, v3opos_t(10 * BS, 5 * BS, 8 * BS), "test:air_seeker");
			UASSERT(env.addActiveObject(mob));
			mob->setAcceleration(v3f(0, 0, 0));
			return mob;
		};
		auto index_probe = spawn();
		const v3opos_t initial_index_position = index_probe->getBasePosition();
		auto query_index = [&](const v3opos_t &position) {
			std::vector<ServerActiveObjectPtr> objects;
			env.getMobEnvironment().getMobPerceptionObjects(
					position, 0.1f * BS, 8, &objects, true);
			return std::any_of(objects.begin(), objects.end(), [&](const auto &object) {
				return object && object->getId() == index_probe->getId();
			});
		};
		env.getMobEnvironment().refreshMobSpatialSnapshot();
		UASSERT(query_index(initial_index_position));
		const v3opos_t moved_index_position(80 * BS, 5 * BS, 80 * BS);
		index_probe->setBasePosition(oposToV3f(moved_index_position));
		env.getMobEnvironment().refreshMobSpatialSnapshot();
		UASSERT(!query_index(initial_index_position));
		UASSERT(query_index(moved_index_position));
		index_probe->markForRemoval();
		auto advance = [&](const std::shared_ptr<FmMobSAO> &mob) {
			mob->rightClick(nullptr);
			stepEnvironmentAndDecide(env, 0.05f);
		};

		auto air_seeker = spawn();
		bool moved_to_bank = false;
		bool reached_breathable_space = false;
		for (unsigned int i = 0; i < 240; ++i) {
			// Only normal native decisions and movement advance the swimmer.
			advance(air_seeker);
			moved_to_bank = moved_to_bank || air_seeker->getBasePosition().X < 9.0f * BS;
			reached_breathable_space = reached_breathable_space ||
									   air_seeker->getBasePosition().X < 5.6f * BS;
			if (reached_breathable_space && !air_seeker->isSeekingAir() &&
					air_seeker->getBreathRemaining() > 3.2f)
				break;
		}
		if (!reached_breathable_space)
			std::cout << "Shore test position="
					  << oposToV3f(air_seeker->getBasePosition())
					  << " goal=" << air_seeker->getCurrentGoal()
					  << " breath=" << air_seeker->getBreathRemaining() << std::endl;
		UASSERT(moved_to_bank);
		UASSERT(reached_breathable_space);
		UASSERT(!air_seeker->isSeekingAir());
		UASSERT(air_seeker->getBreathRemaining() > 3.2f);
		UASSERT(air_seeker->getHP() > 0);
		air_seeker->markForRemoval();

		{
			std::ofstream out(filename);
			out << "shore_protection_enabled = true\n";
		}
		script->loadMod(filename, BUILTIN_MOD_NAME);
		auto protected_seeker = spawn();
		for (unsigned int i = 0; i < 120; ++i) {
			advance(protected_seeker);
			// A water-surface escape is allowed; entering the protected bank is not.
			UASSERT(protected_seeker->getBasePosition().X > 5.6f * BS);
			UASSERT(protected_seeker->getHP() > 0);
		}
		protected_seeker->markForRemoval();
		{
			std::ofstream out(filename);
			out << "shore_protection_enabled = false\n";
		}
		script->loadMod(filename, BUILTIN_MOD_NAME);
		env.deactivateBlocksAndObjects();
	}

	void testNativeSpawnSupport()
	{
		MockServer server(getTestTempDirectory());
		{
			std::ofstream world(server.getWorldPath() + DIR_DELIM "world.mt");
			world << "backend = dummy\n";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		script->loadBuiltin();
		MetricsBackend metrics;
		auto *emerge = server.getEmergeManager();
		auto map = std::make_unique<ServerMap>(
				server.getWorldPath(), &server, emerge, &metrics);
		auto *mapgen_params = map->settings_mgr.makeMapgenParams();
		UASSERT(mapgen_params);
		Biome *test_biome = BiomeManager::create(BIOMETYPE_NORMAL);
		test_biome->name = "test:spawn_biome";
		test_biome->heat_point = 50.0f;
		test_biome->humidity_point = 50.0f;
		const ObjDefHandle biome_handle =
				emerge->getWritableBiomeManager()->add(test_biome);
		UASSERT(biome_handle != OBJDEF_INVALID_HANDLE);
		ServerEnvironment env(std::move(map), &server, &metrics);
		env.loadMeta();
		emerge->env = &env;
		emerge->initMapgens(mapgen_params);
		script->initializeEnvironment(&env);
		auto *first_block = env.getMap().emergeBlock(v3pos_t(0, 0, 0), true);
		auto *second_block = env.getMap().emergeBlock(v3pos_t(1, 0, 0), true);
		UASSERT(first_block);
		UASSERT(second_block);
		env.forceActivateBlock(first_block);

		auto *node_defs = const_cast<NodeDefManager *>(server.ndef());
		ContentFeatures full;
		full.name = "test:spawn_support_full";
		full.walkable = true;
		full.node_box.type = NODEBOX_FIXED;
		full.node_box.fixed.emplace_back(
				-0.5f * BS, -0.5f * BS, -0.5f * BS, 0.5f * BS, 0.5f * BS, 0.5f * BS);
		const content_t full_id = node_defs->set(full.name, std::move(full));
		ContentFeatures slab;
		slab.name = "test:spawn_support_slab";
		slab.walkable = true;
		slab.node_box.type = NODEBOX_FIXED;
		slab.node_box.fixed.emplace_back(
				-0.5f * BS, -0.5f * BS, -0.5f * BS, 0.5f * BS, 0.0f, 0.5f * BS);
		const content_t slab_id = node_defs->set(slab.name, std::move(slab));
		ContentFeatures hazard;
		hazard.name = "test:spawn_support_hazard";
		hazard.walkable = true;
		hazard.damage_per_second = 1.0f;
		hazard.node_box.type = NODEBOX_FIXED;
		hazard.node_box.fixed.emplace_back(
				-0.5f * BS, -0.5f * BS, -0.5f * BS, 0.5f * BS, 0.5f * BS, 0.5f * BS);
		const content_t hazard_id = node_defs->set(hazard.name, std::move(hazard));
		ContentFeatures warm_water;
		warm_water.name = "test:spawn_warm_water";
		warm_water.liquid_type = LIQUID_SOURCE;
		warm_water.groups["water"] = 1;
		warm_water.groups["fm_mob_liquid_heat"] = 1500;
		const content_t warm_water_id =
				node_defs->set(warm_water.name, std::move(warm_water));
		ContentFeatures cool_water;
		cool_water.name = "test:spawn_cool_water";
		cool_water.liquid_type = LIQUID_SOURCE;
		cool_water.groups["water"] = 1;
		cool_water.groups["fm_mob_liquid_heat"] = -1500;
		const content_t cool_water_id =
				node_defs->set(cool_water.name, std::move(cool_water));
		ContentFeatures lava;
		lava.name = "test:spawn_lava";
		lava.liquid_type = LIQUID_SOURCE;
		lava.groups["lava"] = 1;
		lava.groups["fm_mob_liquid_heat"] = -1200;
		const content_t lava_id = node_defs->set(lava.name, std::move(lava));
		for (pos_t x = 0; x <= 16; ++x) {
			env.getMap().setNode(v3pos_t(x, 2, 2), MapNode(full_id));
		}
		env.getMap().setNode(v3pos_t(4, 2, 2), MapNode(slab_id));
		env.getMap().setNode(v3pos_t(6, 2, 2), MapNode(hazard_id));
		env.getMap().setNode(v3pos_t(9, 2, 2), MapNode(warm_water_id));
		env.getMap().setNode(v3pos_t(10, 2, 2), MapNode(cool_water_id));
		env.getMap().setNode(v3pos_t(11, 2, 2), MapNode(lava_id));
		second_block->setNodeNoCheck(v3pos_t(0, 10, 10), MapNode(CONTENT_IGNORE));

		const auto query_file = getTestTempFile();
		{
			std::ofstream out(query_file);
			out << R"(
local box = {-0.25, 0, -0.25, 0.25, 0.8, 0.25}
local query_number = 0
core.registered_nodes["test:spawn_support_full"] = {
	walkable=true, liquidtype="none", damage_per_second=0}
core.registered_nodes["test:spawn_support_slab"] = {
	walkable=true, liquidtype="none", damage_per_second=0}
core.registered_nodes["test:spawn_support_hazard"] = {
	walkable=true, liquidtype="none", damage_per_second=1}
core.registered_nodes["test:spawn_warm_water"] = {
	walkable=false, liquidtype="source", groups={water=1, fm_mob_liquid_heat=1500}}
core.registered_nodes["test:spawn_cool_water"] = {
	walkable=false, liquidtype="source", groups={water=1, fm_mob_liquid_heat=-1500}}
core.registered_nodes["test:spawn_lava"] = {
	walkable=false, liquidtype="source", groups={lava=1, fm_mob_liquid_heat=-1200}}
local function lua_corner(position, x_offset, z_offset)
	local bottom_y = position.y + box[2]
	local x = position.x + x_offset
	local z = position.z + z_offset
	local floor = {x=math.floor(x + 0.5), y=math.floor(bottom_y + 0.5 - 0.02),
		z=math.floor(z + 0.5)}
	local node = core.get_node_or_nil(floor)
	local def = node and core.registered_nodes[node.name]
	local loaded = def ~= nil and node.name ~= "ignore" and
		core.is_native_mob_spawn_block_active(floor)
	local walkable = def ~= nil and def.walkable == true
	local hazard = def ~= nil and ((def.damage_per_second or 0) > 0 or
		(def.liquidtype or "none") ~= "none")
	local supported = false
	if loaded and walkable then
		for _, part in ipairs(core.get_node_boxes("collision_box", floor, node)) do
			local local_x, local_z = x - floor.x, z - floor.z
			local top = floor.y + part[5]
			if local_x >= part[1] and local_x <= part[4] and
				local_z >= part[3] and local_z <= part[6] and
				top >= bottom_y - 0.08 and top <= bottom_y + 0.02 then
				supported = true
				break
			end
		end
	end
	return {loaded=loaded, walkable=walkable, hazard=hazard, supported=supported}
end
local function query(position)
	query_number = query_number + 1
	local points = core.native_mob_spawn_support(position, box)
	assert(type(points) == "table" and #points == 4)
	local expected = {
		lua_corner(position, box[1] + 0.02, box[3] + 0.02),
		lua_corner(position, box[1] + 0.02, box[6] - 0.02),
		lua_corner(position, box[4] - 0.02, box[3] + 0.02),
		lua_corner(position, box[4] - 0.02, box[6] - 0.02),
	}
	for index, point in ipairs(points) do
		for _, field in ipairs({"loaded", "walkable", "hazard", "supported"}) do
			assert(point[field] == expected[index][field],
				"native support mismatch query=" .. query_number .. " corner=" .. index ..
				" field=" .. field .. " pos=" .. core.pos_to_string(point.position) ..
				" native=" .. tostring(point[field]) ..
				" lua=" .. tostring(expected[index][field]))
		end
	end
	return points
end
for _, point in ipairs(query({x=2, y=2.5, z=2})) do
	assert(point.loaded and point.walkable and not point.hazard and point.supported)
end
for _, point in ipairs(query({x=4, y=2, z=2})) do
	assert(point.loaded and point.walkable and not point.hazard and point.supported)
end
local unsupported = query({x=8, y=2.25, z=2})
assert(not unsupported[1].supported)
local hazardous = query({x=6, y=2.5, z=2})
assert(hazardous[1].loaded and hazardous[1].walkable and hazardous[1].hazard)
local boundary = query({x=15.5, y=2.5, z=2})
assert(boundary[1].loaded and not boundary[3].loaded)
local liquid_box = {-0.6, -0.2, -0.2, 1.2, 0.2, 0.2}
local function lua_liquid_sample(position, box, swims_in_lava)
	local min_x, min_y, min_z = math.floor(position.x + box[1] + 0.51),
		math.floor(position.y + box[2] + 0.51), math.floor(position.z + box[3] + 0.51)
	local max_x, max_y, max_z = math.floor(position.x + box[4] + 0.49),
		math.floor(position.y + box[5] + 0.49), math.floor(position.z + box[6] + 0.49)
	local count, heat = 0, 0
	for x = min_x, max_x do for y = min_y, max_y do for z = min_z, max_z do
		local node = core.get_node_or_nil({x=x,y=y,z=z})
		local def = node and core.registered_nodes[node.name]
		if not def or node.name == "ignore" then return nil end
		local groups = def.groups or {}
		local lava = (groups.lava or 0) > 0
		if def.liquidtype ~= "none" and
				(swims_in_lava and lava or not swims_in_lava and
					(groups.water or 0) > 0 and not lava) then
			count = count + 1
			heat = heat + math.min(math.max(groups.fm_mob_liquid_heat or 0, -1000), 1000)
		end
	end end end
	if count == 0 then return 0, 0 end
	return count, heat / count
end
local liquid_position = {x=10, y=2, z=2}
for _, swims_in_lava in ipairs({false, true}) do
	local expected_count, expected_heat = lua_liquid_sample(
		liquid_position, liquid_box, swims_in_lava)
	local count, average = core.native_mob_spawn_liquid_sample(
		liquid_position, liquid_box, swims_in_lava)
	assert(count == expected_count and average == expected_heat,
		"native liquid sample mismatch lava=" .. tostring(swims_in_lava))
end
local unknown_count = core.native_mob_spawn_liquid_sample(
	{x=16, y=10, z=10}, {0, 0, 0, 0, 0, 0}, false)
assert(unknown_count == nil, "unknown terrain must request the Lua fallback")
local biome_position = {x=2, y=2, z=2}
local biome_data = core.get_biome_data(biome_position)
local biome_name = biome_data and biome_data.biome and
	core.get_biome_name(biome_data.biome)
assert(type(biome_name) == "string" and biome_name ~= "",
	"test position must resolve a registered biome")
assert(core.native_mob_spawn_biome_matches(biome_position, {biome_name}) == true,
	"native biome match must preserve the registered name")
assert(core.native_mob_spawn_biome_matches(biome_position,
	{"test:spawn_no_such_biome"}) == false,
	"known biome must reject an unlisted rule name")
assert(core.native_mob_spawn_biome_matches({x=32768, y=0, z=0}, {}) == nil,
	"unsupported biome coordinates must request the Lua fallback")
)";
		}
		script->loadMod(query_file, BUILTIN_MOD_NAME);
	}

	void testJump()
	{
		ScopedMobTestSettings settings;
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"(
core.register_native_mob("test:jump_target", {
    initial_properties = {hp_max = 20, physical = false},
})
core.register_native_mob("test:worker", {
    initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
        collisionbox = {-0.2,-0.2,-0.2,0.2,0.2,0.2}},
    behavior = "npc", walk_speed = 1, jump_height = 1.25,
    on_activate = function(self, state) self.saved = state end,
    get_staticdata = function(self) return self.saved end,
})
local function herder(name, strength)
    core.register_native_mob(name, {
        initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
            collisionbox = {-0.2,-0.2,-0.2,0.2,0.2,0.2}},
        walk_speed = 1, wander = true, herd_strength = strength,
        herd_radius = 8, herd_spacing = 2,
        hunger_max = 100, hunger_initial = 50, food_radius = 0,
        food_nodes = {"test:herd_food"},
        flee_species = {"test:jump_target"}, flee_radius = 4,
    })
end
herder("test:herder", 1)
herder("test:independent", 0)
local function hunter(name, height, drop)
    core.register_native_mob(name, {
        initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
            collisionbox = {-0.2,-0.2,-0.2,0.2,0.2,0.2}},
        walk_speed = 1, jump_height = height, drop_height = drop or 0,
        hunger_max = 100, hunger_initial = 40,
        hunt_species = {"test:jump_target"}, hunt_radius = 8,
        hunt_reach = 0.2, hunt_damage = 1,
    })
end
hunter("test:jumper", 1.25)
hunter("test:short_jumper", 0.5)
hunter("test:dropper", 0, 1)
hunter("test:no_dropper", 0, 0)
local function big_dropper(name, box)
    core.register_native_mob(name, {
        initial_properties = {hp_max = 20, physical = true, collide_with_objects = true,
            collisionbox = box},
        walk_speed = 1, jump_height = 1.25, drop_height = 1,
        hunger_max = 100, hunger_initial = 40, hunt_species = {"test:jump_target"},
        hunt_radius = 8, hunt_reach = 0.2, hunt_damage = 1,
    })
end
big_dropper("test:cow_dropper", {-0.4,-0.01,-0.4,0.4,1.2,0.4})
big_dropper("test:sheep_dropper", {-0.5,-1,-0.5,0.5,0.3,0.5})
core.register_native_mob("test:walking_cow", {
    initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
        collisionbox = {-0.4,-0.01,-0.4,0.4,1.2,0.4}},
    walk_speed = 0.8, drop_height = 1, decision_interval = 30,
})
core.register_native_mob("test:walking_bird", {
    initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
        collisionbox = {-0.2,-0.01,-0.2,0.2,0.5,0.2}},
    walk_speed = 1, drop_height = -1, decision_interval = 30,
})
core.register_native_mob("test:avoider", {
    initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
        collisionbox = {-0.4,-0.01,-0.4,0.4,1.2,0.4}},
    walk_speed = 0.8, drop_height = 1, decision_interval = 30,
    avoid_nodes = {"group:mob_hazard"},
})
core.register_node(":test:mob_hazard", {walkable = false, groups = {mob_hazard = 1}})
)";
			std::ofstream world(server.getWorldPath() + DIR_DELIM "world.mt");
			world << "backend = dummy\n";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		script->loadBuiltin();
		script->loadMod(filename, BUILTIN_MOD_NAME);
		MetricsBackend metrics;
		EmergeManager emerge(&server, &metrics);
		auto map = std::make_unique<ServerMap>(
				server.getWorldPath(), &server, &emerge, &metrics);
		UASSERT(map->settings_mgr.makeMapgenParams());
		ServerEnvironment env(std::move(map), &server, &metrics);
		env.loadMeta();
		script->initializeEnvironment(&env);
		UASSERT(env.getMap().emergeBlock(v3pos_t(0, 0, 0), true));
		ContentFeatures wall;
		wall.name = "test:jump_wall";
		const content_t wall_id = const_cast<NodeDefManager *>(server.ndef())
										  ->set("test:jump_wall", std::move(wall));
		ContentFeatures herd_food;
		herd_food.name = "test:herd_food";
		herd_food.walkable = false;
		const content_t herd_food_id =
				const_cast<NodeDefManager *>(server.ndef())
						->set("test:herd_food", std::move(herd_food));
		ContentFeatures hazard;
		hazard.name = "test:mob_hazard";
		hazard.walkable = false;
		hazard.groups["mob_hazard"] = 1;
		const content_t mob_hazard_id =
				const_cast<NodeDefManager *>(server.ndef())
						->set("test:mob_hazard", std::move(hazard));
		ContentFeatures fire;
		fire.name = "test:mob_fire";
		fire.walkable = false;
		fire.damage_per_second = 5;
		const content_t fire_id = const_cast<NodeDefManager *>(server.ndef())
										  ->set("test:mob_fire", std::move(fire));
		for (pos_t x = 0; x <= 9; ++x)
			for (pos_t z = 0; z <= 6; ++z)
				for (pos_t y = 0; y <= 5; ++y)
					env.getMap().setNode(v3pos_t(x, y, z),
							MapNode(y == 0 || (y == 1 && x == 3) ? wall_id
																 : CONTENT_AIR));
		auto target = std::make_shared<FmMobSAO>(
				&env, v3opos_t(6 * BS, 1.7f * BS, 3 * BS), "test:jump_target");
		UASSERT(env.addActiveObject(target));
		const v3opos_t origin(2 * BS, 0.7f * BS, 3 * BS);
		auto herder = std::make_shared<FmMobSAO>(
				&env, v3opos_t(1 * BS, 0.7f * BS, 1 * BS), "test:herder");
		UASSERT(env.addActiveObject(herder));
		herder->rightClick(nullptr);
		stepMobAndDecide(env, *herder, 0.25f);
		UASSERTEQ(std::string, herder->getCurrentGoal(), "wander");
		auto peer = std::make_shared<FmMobSAO>(
				&env, v3opos_t(6 * BS, 0.7f * BS, 1 * BS), "test:herder");
		UASSERT(env.addActiveObject(peer));
		herder->rightClick(nullptr);
		stepMobAndDecide(env, *herder, 0.25f);
		UASSERTEQ(std::string, herder->getCurrentGoal(), "herd");
		peer->setPos(oposToV3f(v3opos_t(1.7f * BS, 0.7f * BS, 1 * BS)));
		herder->rightClick(nullptr);
		stepMobAndDecide(env, *herder, 0.25f);
		UASSERTEQ(std::string, herder->getCurrentGoal(), "herd_space");
		env.getMap().setNode(
				oposToPos(herder->getBasePosition(), BS), MapNode(herd_food_id));
		stepMobAndDecide(env, *herder, 0.25f);
		UASSERTEQ(std::string, herder->getCurrentGoal(), "graze");
		target->setPos(oposToV3f(v3opos_t(2 * BS, 0.7f * BS, 1 * BS)));
		stepMobAndDecide(env, *herder, 0.25f);
		UASSERTEQ(std::string, herder->getCurrentGoal(), "flee");
		target->setPos(oposToV3f(v3opos_t(6 * BS, 1.7f * BS, 3 * BS)));
		auto independent = std::make_shared<FmMobSAO>(
				&env, v3opos_t(1 * BS, 0.7f * BS, 2 * BS), "test:independent");
		UASSERT(env.addActiveObject(independent));
		independent->rightClick(nullptr);
		stepMobAndDecide(env, *independent, 0.25f);
		UASSERTEQ(std::string, independent->getCurrentGoal(), "wander");
		herder->markForRemoval();
		peer->markForRemoval();
		independent->markForRemoval();
		auto worker = std::make_shared<FmMobSAO>(
				&env, origin, "test:worker", false, "worker-state");
		UASSERT(env.addActiveObject(worker));
		UASSERTEQ(std::string, script->fm_mob_GetStaticdata(worker->getId()),
				"worker-state");
		worker->rightClick(nullptr); // Exercise the near/engaged decision tier.
		UASSERT(!worker->startTaskMovement(origin, 0.0f));
		UASSERT(worker->startTaskMovement(origin, 1.0f));
		stepMobAndDecide(env, *worker, 0.5f);
		UASSERTEQ(std::string, worker->getTaskMovementStatus(), "arrived");
		stepMobAndDecide(env, *worker, 0.5f);
		UASSERTEQ(std::string, worker->getCurrentGoal(), "task_arrived");
		worker->cancelTaskMovement();
		UASSERTEQ(std::string, worker->getTaskMovementStatus(), "idle");
		env.getMap().setNode(v3pos_t(3, 1, 3), MapNode(CONTENT_AIR));
		UASSERT(worker->startTaskMovement(v3opos_t(4 * BS, 0.7f * BS, 3 * BS), 0.5f));
		UASSERT(!worker->startTaskMovement(origin, 1.0f));
		for (unsigned int i = 0; i < 120 && worker->getTaskMovementStatus() == "moving";
				++i)
			stepMobAndDecide(env, *worker, 0.05f);
		UASSERTEQ(std::string, worker->getTaskMovementStatus(), "arrived");
		UASSERT(worker->getBasePosition().X > 3.3f * BS);
		worker->cancelTaskMovement();
		worker->markForRemoval();
		env.getMap().setNode(v3pos_t(3, 1, 3), MapNode(wall_id));
		auto short_jumper = std::make_shared<FmMobSAO>(&env, origin, "test:short_jumper");
		UASSERT(env.addActiveObject(short_jumper));
		short_jumper->rightClick(nullptr);
		for (unsigned int i = 0; i < 12; ++i)
			stepEnvironmentAndDecide(env, 0.05f);
		UASSERT(short_jumper->getBasePosition().Y < 0.9f * BS);
		short_jumper->markForRemoval();
		for (pos_t x = 1; x <= 4; ++x)
			for (pos_t z = 1; z <= 5; ++z)
				env.getMap().setNode(v3pos_t(x, 2, z), MapNode(wall_id));
		auto blocked = std::make_shared<FmMobSAO>(&env, origin, "test:jumper");
		UASSERT(env.addActiveObject(blocked));
		blocked->rightClick(nullptr);
		for (unsigned int i = 0; i < 12; ++i)
			stepEnvironmentAndDecide(env, 0.05f);
		UASSERT(blocked->getBasePosition().Y < 0.9f * BS);
		blocked->markForRemoval();
		for (pos_t x = 1; x <= 4; ++x)
			for (pos_t z = 1; z <= 5; ++z)
				env.getMap().setNode(v3pos_t(x, 2, z), MapNode(CONTENT_AIR));
		auto jumper = std::make_shared<FmMobSAO>(&env, origin, "test:worker");
		UASSERT(env.addActiveObject(jumper));
		bool landed_above = false;
		for (unsigned int i = 0; i < 100; ++i) {
			v3f velocity = jumper->getVelocity();
			if (velocity.Y <= 0.0f) {
				velocity.X = 0.8f * BS;
				velocity.Z = 0.0f;
				jumper->setVelocity(velocity);
			}
			stepEnvironmentAndDecide(env, 0.05f);
			const v3opos_t pos = jumper->getBasePosition();
			if (pos.X >= 2.7f * BS && pos.X <= 3.3f * BS &&
					std::abs(pos.Y - 1.7f * BS) < 0.02f * BS &&
					std::abs(jumper->getVelocity().Y) < 0.01f * BS) {
				landed_above = true;
				break;
			}
		}
		UASSERT(landed_above);
		jumper->markForRemoval();
		target->markForRemoval();
		auto lower_target = std::make_shared<FmMobSAO>(
				&env, v3opos_t(6 * BS, 0.7f * BS, 3 * BS), "test:jump_target");
		UASSERT(env.addActiveObject(lower_target));
		const v3opos_t upper_origin(3 * BS, 1.7f * BS, 3 * BS);
		auto no_dropper =
				std::make_shared<FmMobSAO>(&env, upper_origin, "test:no_dropper");
		UASSERT(env.addActiveObject(no_dropper));
		no_dropper->rightClick(nullptr);
		for (unsigned int i = 0; i < 20; ++i)
			stepEnvironmentAndDecide(env, 0.05f);
		UASSERT(no_dropper->getBasePosition().Y >= 1.6f * BS);
		no_dropper->markForRemoval();
		ContentFeatures hazardous;
		hazardous.name = "test:hazardous_floor";
		hazardous.damage_per_second = 5;
		const content_t hazard_id =
				const_cast<NodeDefManager *>(server.ndef())
						->set("test:hazardous_floor", std::move(hazardous));
		for (pos_t x = 4; x <= 9; ++x)
			for (pos_t z = 0; z <= 6; ++z)
				env.getMap().setNode(v3pos_t(x, 0, z), MapNode(hazard_id));
		auto cautious = std::make_shared<FmMobSAO>(&env, upper_origin, "test:dropper");
		UASSERT(env.addActiveObject(cautious));
		cautious->rightClick(nullptr);
		for (unsigned int i = 0; i < 20; ++i)
			stepEnvironmentAndDecide(env, 0.05f);
		UASSERT(cautious->getBasePosition().Y >= 1.6f * BS);
		cautious->markForRemoval();
		for (pos_t x = 4; x <= 9; ++x)
			for (pos_t z = 0; z <= 6; ++z)
				env.getMap().setNode(v3pos_t(x, 0, z), MapNode(wall_id));
		for (const auto &[name, upper_y, lower_y] :
				{std::tuple<const char *, float, float>{"test:cow_dropper", 1.51f, 0.51f},
						std::tuple<const char *, float, float>{
								"test:sheep_dropper", 2.5f, 1.5f}}) {
			auto animal = std::make_shared<FmMobSAO>(
					&env, v3opos_t(3 * BS, upper_y * BS, 3 * BS), name);
			UASSERT(env.addActiveObject(animal));
			stepEnvironmentAndDecide(env, 0.05f);
			UASSERT(animal->tryStartDrop(v3f(BS, 0.0f, 0.0f)));
			UASSERT(animal->m_is_dropping);
			UASSERT(animal->m_jump_landing.X > animal->getBasePosition().X);
			UASSERT(std::abs(animal->m_jump_landing.Y / BS - lower_y) < 0.03f);
			animal->markForRemoval();
		}
		for (pos_t x = 1; x <= 3; ++x)
			for (pos_t z = 0; z <= 6; ++z)
				env.getMap().setNode(v3pos_t(x, 1, z), MapNode(wall_id));
		env.getMap().setNode(v3pos_t(3, 2, 3), MapNode(fire_id));
		auto cautious_walker = std::make_shared<FmMobSAO>(
				&env, v3opos_t(2 * BS, 1.51f * BS, 3 * BS), "test:walking_cow");
		UASSERT(env.addActiveObject(cautious_walker));
		cautious_walker->rightClick(nullptr);
		stepEnvironmentAndDecide(env, 0.05f);
		cautious_walker->setVelocity(v3f(0.8f * BS, 0, 0));
		stepEnvironmentAndDecide(env, 0.05f);
		UASSERTEQ(float, cautious_walker->getVelocity().X, 0.0f);
		cautious_walker->markForRemoval();
		env.getMap().setNode(v3pos_t(3, 2, 3), MapNode(CONTENT_AIR));
		env.getMap().setNode(v3pos_t(3, 1, 3), MapNode(mob_hazard_id));
		auto avoider = std::make_shared<FmMobSAO>(
				&env, v3opos_t(2 * BS, 1.51f * BS, 3 * BS), "test:avoider");
		UASSERT(env.addActiveObject(avoider));
		avoider->setVelocity(v3f(0.8f * BS, 0, 0));
		stepEnvironmentAndDecide(env, 0.05f);
		UASSERT(avoider->getBasePosition().X < 2.7f * BS);
		UASSERTEQ(float, avoider->getVelocity().X, 0.0f);
		avoider->markForRemoval();
		env.getMap().setNode(v3pos_t(3, 1, 3), MapNode(wall_id));
		for (pos_t x = 6; x <= 9; ++x)
			for (pos_t z = 0; z <= 6; ++z)
				env.getMap().setNode(v3pos_t(x, 0, z), MapNode(CONTENT_AIR));
		auto narrow_landing = std::make_shared<FmMobSAO>(
				&env, v3opos_t(3 * BS, 1.51f * BS, 3 * BS), "test:walking_cow");
		UASSERT(env.addActiveObject(narrow_landing));
		stepEnvironmentAndDecide(env, 0.05f);
		UASSERT(narrow_landing->tryStartDrop(v3f(BS, 0.0f, 0.0f)));
		UASSERT(narrow_landing->m_jump_landing.X >= 4.5f * BS &&
				narrow_landing->m_jump_landing.X <= 5.5f * BS);
		UASSERT(std::abs(narrow_landing->m_jump_landing.Y - 0.51f * BS) < 0.03f * BS);
		narrow_landing->markForRemoval();
		UASSERT(env.getMap().emergeBlock(v3pos_t(0, -1, 0), true));
		for (pos_t x = 4; x <= 9; ++x)
			for (pos_t z = 1; z <= 5; ++z)
				for (pos_t y = -5; y <= 0; ++y)
					env.getMap().setNode(
							v3pos_t(x, y, z), MapNode(y == -5 ? wall_id : CONTENT_AIR));
		auto bird = std::make_shared<FmMobSAO>(
				&env, v3opos_t(3 * BS, 1.51f * BS, 3 * BS), "test:walking_bird");
		UASSERT(env.addActiveObject(bird));
		bird->rightClick(nullptr);
		stepEnvironmentAndDecide(env, 0.05f);
		bird->setVelocity(v3f(BS, 0, 0));
		bool deep_drop = false;
		for (unsigned int i = 0; i < 150; ++i) {
			stepEnvironmentAndDecide(env, 0.05f);
			if (bird->getBasePosition().Y < -3.0f * BS) {
				deep_drop = true;
				break;
			}
		}
		UASSERT(deep_drop);
		env.deactivateBlocksAndObjects();
	}

	void testGrowth()
	{
		ScopedMobTestSettings settings;
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"(
core.register_native_mob("test:juvenile", {
    initial_properties = {hp_max = 20, physical = true, static_save = true,
        collide_with_objects = false,
        collisionbox = {-0.4, -0.5, -0.4, 0.4, 0.8, 0.4}},
    growth_seconds = 4, growth_initial_scale = 0.5,
})
core.register_native_mob("test:wanderer", {
    initial_properties = {hp_max = 20, physical = false},
    walk_speed = 1, wander = true,
})
core.register_native_mob("test:swimmer", {
    initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
        collisionbox = {-0.2,-0.2,-0.2,0.2,0.2,0.2}},
    swims = true, walk_speed = 1,
})
core.register_native_mob("test:kelp_fish", {
    initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
        collisionbox = {-0.2,-0.2,-0.2,0.2,0.2,0.2}},
    swims = true, food_nodes = {"test:kelp"},
    food_node_regrowth = {["test:kelp"] = "test:sand"}, food_node_level_step = 16,
    food_radius = 0, food_hunger = 20, hunger_max = 100, hunger_initial = 40,
})
core.register_craftitem(":test:greens", {groups = {plant = 1}})
core.register_native_mob("test:item_fish", {
    initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
        collisionbox = {-0.2,-0.2,-0.2,0.2,0.2,0.2}},
    swims = true, food_items = {"test:greens"}, food_radius = 5,
    food_hunger = 20, hunger_max = 100, hunger_initial = 40,
})
core.register_native_mob("test:swim_hunter", {
    initial_properties = {hp_max = 20, physical = true, collide_with_objects = false,
        collisionbox = {-0.2,-0.2,-0.2,0.2,0.2,0.2}},
    swims = true, walk_speed = 1, hunger_max = 100, hunger_initial = 40,
    hunt_species = {"test:swimmer"}, hunt_radius = 8, hunt_reach = 1.5,
    hunt_damage = 3, hunt_interval = 2,
})
core.register_native_mob("test:grazer", {
    initial_properties = {hp_max = 20, physical = false},
    food_nodes = {"group:test_graze"}, food_nodes_top_only = {"test:forage"}, food_radius = 0,
    food_hunger = 20, food_interval = 2, hunger_max = 100, hunger_initial = 40,
})
core.register_native_mob("test:full_grazer", {
    initial_properties = {hp_max = 20, physical = false},
    food_nodes = {"group:test_graze"}, food_radius = 0,
    food_hunger = 20, food_seek_fraction = 1, hunger_max = 100, hunger_initial = 90,
})
core.register_native_mob("test:stat_grazer", {
    initial_properties = {hp_max = 20, physical = false},
    food_nodes = {"group:test_graze"}, food_radius = 0,
    stats = {energy = {min = 0, max = 100, initial = 20,
        seek_food = true, seek_below = 50}},
    food_stats = {energy = 15},
})
core.register_native_mob("test:patient_grazer", {
    initial_properties = {hp_max = 20, physical = false},
    food_nodes = {"group:test_graze"}, food_radius = 0,
    food_hunger = 20, food_handle_seconds = 1,
    hunger_max = 100, hunger_initial = 40,
})
core.register_native_mob("test:patient_item", {
    initial_properties = {hp_max = 20, physical = false},
    food_items = {"test:greens"}, food_radius = 5,
    food_hunger = 20, food_handle_seconds = 1,
    hunger_max = 100, hunger_initial = 40,
})
core.register_native_mob("test:thirsty", {
    initial_properties = {hp_max = 20, physical = true, static_save = true,
        collide_with_objects = false,
        collisionbox = {-0.25, 0, -0.25, 0.25, 0.8, 0.25}},
    water_max = 100, water_initial = 100, water_drain = 0.001,
    water_drink_amount = 25, water_seek_fraction = 0.5,
    water_seek_radius = 1, water_min_quality = 60,
    walk_speed = 0.5, decision_interval = 0.25,
})
)";
			std::ofstream world(server.getWorldPath() + DIR_DELIM "world.mt");
			world << "backend = dummy\n";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		script->loadBuiltin();
		script->loadMod(filename, BUILTIN_MOD_NAME);
		MetricsBackend metrics;
		EmergeManager emerge(&server, &metrics);
		auto map = std::make_unique<ServerMap>(
				server.getWorldPath(), &server, &emerge, &metrics);
		UASSERT(map->settings_mgr.makeMapgenParams());
		ServerEnvironment env(std::move(map), &server, &metrics);
		env.loadMeta();
		script->initializeEnvironment(&env);
		UASSERT(env.getMap().emergeBlock(v3pos_t(0, 0, 0), true));
		for (pos_t x = 0; x <= 5; ++x)
			for (pos_t y = 0; y <= 4; ++y)
				for (pos_t z = 0; z <= 5; ++z)
					env.getMap().setNode(v3pos_t(x, y, z), MapNode(CONTENT_AIR));
		ContentFeatures wall;
		wall.name = "test:growth_wall";
		const content_t wall_id = const_cast<NodeDefManager *>(server.ndef())
										  ->set("test:growth_wall", std::move(wall));
		env.getMap().setNode(v3pos_t(2, 0, 2), MapNode(wall_id));
		env.getMap().setNode(v3pos_t(2, 2, 2), MapNode(wall_id));
		auto juvenile = std::make_shared<FmMobSAO>(
				&env, v3opos_t(2 * BS, BS, 2 * BS), "test:juvenile");
		UASSERT(env.addActiveObject(juvenile));
		UASSERTEQ(float, juvenile->getGrowthScale(), 0.5f);
		UASSERT(std::abs(juvenile->getBasePosition().Y - 0.75f * BS) < 0.01f);
		juvenile->setAcceleration(v3f(0, 0, 0));
		for (unsigned int i = 0; i < 5; ++i)
			stepMobAndDecide(env, *juvenile, 1.0f);
		UASSERTEQ(float, juvenile->getGrowthScale(), 0.5f);
		std::string data;
		juvenile->getStaticData(&data);
		const v3f saved_pos = oposToV3f(juvenile->getBasePosition());
		juvenile->markForRemoval();
		auto restored = std::make_shared<FmMobSAO>(
				&env, saved_pos, data, FmMobSAO::StaticDataTag{});
		UASSERT(restored->staticDataIsValid());
		UASSERT(env.addActiveObject(restored));
		UASSERTEQ(float, restored->getGrowthScale(), 0.5f);
		env.getMap().setNode(v3pos_t(2, 2, 2), MapNode(CONTENT_AIR));
		restored->setAcceleration(v3f(0, 0, 0));
		for (unsigned int i = 0; i < 5; ++i)
			stepMobAndDecide(env, *restored, 1.0f);
		UASSERTEQ(float, restored->getGrowthScale(), 1.0f);
		UASSERT(std::abs(restored->getBasePosition().Y - BS) < 0.01f);
		restored->markForRemoval();
		auto wanderer = std::make_shared<FmMobSAO>(
				&env, v3opos_t(2 * BS, BS, 2 * BS), "test:wanderer");
		UASSERT(env.addActiveObject(wanderer));
		wanderer->setAcceleration(v3f(0, 0, 0));
		wanderer->rightClick(nullptr);
		stepMobAndDecide(env, *wanderer, 0.25f);
		const v3f initial_velocity = wanderer->getVelocity();
		for (unsigned int i = 0; i < 4; ++i) {
			// Force a decision every quarter-second, as when a player is nearby.
			wanderer->rightClick(nullptr);
			stepMobAndDecide(env, *wanderer, 0.25f);
			const v3f velocity = wanderer->getVelocity();
			UASSERT(std::abs(velocity.X - initial_velocity.X) < 0.001f);
			UASSERT(std::abs(velocity.Z - initial_velocity.Z) < 0.001f);
		}
		wanderer->markForRemoval();
		ContentFeatures water;
		water.name = "test:water";
		water.walkable = false;
		water.liquid_type = LIQUID_SOURCE;
		water.groups["water"] = 1;
		const content_t water_id = const_cast<NodeDefManager *>(server.ndef())
										   ->set("test:water", std::move(water));
		for (pos_t x = 6; x <= 10; ++x)
			for (pos_t y = 3; y <= 7; ++y)
				for (pos_t z = 6; z <= 10; ++z)
					env.getMap().setNode(v3pos_t(x, y, z), MapNode(water_id));
		ContentFeatures kelp;
		kelp.name = "test:kelp";
		const content_t kelp_id = const_cast<NodeDefManager *>(server.ndef())
										  ->set("test:kelp", std::move(kelp));
		ContentFeatures sand;
		sand.name = "test:sand";
		const content_t sand_id = const_cast<NodeDefManager *>(server.ndef())
										  ->set("test:sand", std::move(sand));
		const v3pos_t kelp_pos(8, 4, 8);
		env.getMap().setNode(kelp_pos, MapNode(kelp_id, 0, 32));
		auto fish = std::make_shared<FmMobSAO>(
				&env, v3opos_t(8 * BS, 5 * BS, 8 * BS), "test:kelp_fish");
		UASSERT(env.addActiveObject(fish));
		fish->rightClick(nullptr);
		stepMobAndDecide(env, *fish, 0.25f);
		UASSERTEQ(content_t, env.getMap().getNodeTry(kelp_pos).getContent(), kelp_id);
		UASSERTEQ(u8, env.getMap().getNodeTry(kelp_pos).param2, 16);
		fish->rightClick(nullptr);
		stepMobAndDecide(env, *fish, 0.25f);
		UASSERTEQ(content_t, env.getMap().getNodeTry(kelp_pos).getContent(), sand_id);
		fish->markForRemoval();
		auto item_fish = std::make_shared<FmMobSAO>(
				&env, v3opos_t(8 * BS, 5 * BS, 8 * BS), "test:item_fish");
		UASSERT(env.addActiveObject(item_fish));
		auto land_food = std::make_shared<LuaEntitySAO>(
				&env, v3f(8 * BS, 2 * BS, 8 * BS), "__builtin:item", "test:greens 1");
		UASSERT(env.addActiveObject(land_food));
		item_fish->rightClick(nullptr);
		stepMobAndDecide(env, *item_fish, 0.25f);
		UASSERTEQ(float, item_fish->getHunger(), 40.0f);
		land_food->markForRemoval();
		auto water_food = std::make_shared<LuaEntitySAO>(
				&env, v3f(8 * BS, 5 * BS, 8 * BS), "__builtin:item", "test:greens 1");
		UASSERT(env.addActiveObject(water_food));
		item_fish->rightClick(nullptr);
		stepMobAndDecide(env, *item_fish, 0.25f);
		UASSERTEQ(float, item_fish->getHunger(), 60.0f);
		item_fish->markForRemoval();
		env.getMap().setNode(kelp_pos, MapNode(water_id));
		auto swimmer = std::make_shared<FmMobSAO>(
				&env, v3opos_t(10 * BS, 5 * BS, 8 * BS), "test:swimmer");
		UASSERT(env.addActiveObject(swimmer));
		swimmer->setVelocity(v3f(BS, 0, 0));
		stepMobAndDecide(env, *swimmer, 0.1f);
		UASSERT(swimmer->getBasePosition().X <= 10.01f * BS);
		UASSERT(std::abs(swimmer->getBasePosition().Y - 5 * BS) < 0.01f);
		swimmer->markForRemoval();

		auto stranded = std::make_shared<FmMobSAO>(
				&env, v3opos_t(4 * BS, 2 * BS, 4 * BS), "test:swimmer");
		const u16 stranded_id = env.addActiveObject(stranded);
		UASSERT(!stranded_id || stranded->isGone());
		auto prey = std::make_shared<FmMobSAO>(
				&env, v3opos_t(8 * BS, 5 * BS, 8 * BS), "test:swimmer");
		auto shark = std::make_shared<FmMobSAO>(
				&env, v3opos_t(9 * BS, 5 * BS, 8 * BS), "test:swim_hunter");
		UASSERT(env.addActiveObject(prey));
		UASSERT(env.addActiveObject(shark));
		shark->rightClick(nullptr);
		stepMobAndDecide(env, *shark, 0.25f);
		UASSERTEQ(u16, prey->getHP(), 17);
		prey->setPos(v3f(11 * BS, 5 * BS, 8 * BS));
		for (unsigned int i = 0; i < 10; ++i)
			stepMobAndDecide(env, *shark, 0.25f);
		UASSERTEQ(u16, prey->getHP(), 17);
		ContentFeatures forage;
		forage.name = "test:forage";
		forage.walkable = false;
		forage.groups["test_graze"] = 1;
		const content_t forage_id = const_cast<NodeDefManager *>(server.ndef())
											->set("test:forage", std::move(forage));
		const v3pos_t forage_pos(12, 0, 12);
		env.getMap().setNode(forage_pos, MapNode(forage_id));
		env.getMap().setNode(v3pos_t(12, 1, 12), MapNode(CONTENT_AIR));
		auto grazer1 = std::make_shared<FmMobSAO>(
				&env, v3opos_t(12 * BS, BS, 12 * BS), "test:grazer");
		auto grazer2 = std::make_shared<FmMobSAO>(
				&env, v3opos_t(12 * BS, BS, 12 * BS), "test:grazer");
		UASSERT(env.addActiveObject(grazer1));
		UASSERT(env.addActiveObject(grazer2));
		const auto protect_file = getTestTempFile();
		{
			std::ofstream out(protect_file);
			out << "core.is_protected = function() return true end\n";
		}
		script->loadMod(protect_file, BUILTIN_MOD_NAME);
		grazer1->rightClick(nullptr);
		stepMobAndDecide(env, *grazer1, 0.25f);
		UASSERTEQ(content_t, env.getMap().getNodeTry(forage_pos).getContent(), forage_id);
		UASSERTEQ(float, grazer1->getHunger(), 40.0f);
		{
			std::ofstream out(protect_file);
			out << "core.is_protected = function() return false end\n";
		}
		script->loadMod(protect_file, BUILTIN_MOD_NAME);
		grazer1->rightClick(nullptr);
		stepMobAndDecide(env, *grazer1, 0.25f);
		grazer2->rightClick(nullptr);
		stepMobAndDecide(env, *grazer2, 0.25f);
		UASSERTEQ(
				content_t, env.getMap().getNodeTry(forage_pos).getContent(), CONTENT_AIR);
		UASSERTEQ(float, grazer1->getHunger(), 60.0f);
		UASSERTEQ(float, grazer2->getHunger(), 40.0f);
		env.getMap().setNode(forage_pos, MapNode(forage_id));
		grazer1->setPos(v3f(12 * BS, BS, 12 * BS));
		grazer1->setVelocity(v3f(0, 0, 0));
		grazer1->setAcceleration(v3f(0, 0, 0));
		grazer1->rightClick(nullptr);
		stepMobAndDecide(env, *grazer1, 0.25f);
		UASSERTEQ(float, grazer1->getHunger(), 60.0f);
		UASSERTEQ(content_t, env.getMap().getNodeTry(forage_pos).getContent(), forage_id);
		for (unsigned int i = 0; i < 2; ++i) {
			grazer1->rightClick(nullptr);
			stepMobAndDecide(env, *grazer1, 1.0f);
		}
		UASSERTEQ(float, grazer1->getHunger(), 80.0f);
		UASSERTEQ(
				content_t, env.getMap().getNodeTry(forage_pos).getContent(), CONTENT_AIR);
		grazer1->markForRemoval();
		grazer2->markForRemoval();
		env.getMap().setNode(forage_pos, MapNode(forage_id));
		env.getMap().setNode(v3pos_t(12, 1, 12), MapNode(forage_id));
		auto forage_block = env.getMap().getBlock(v3bpos_t(0, 0, 0));
		UASSERT(forage_block);
		forage_block->setNodeNoCheck(v3pos_t(12, 2, 12), MapNode(CONTENT_IGNORE));
		UASSERTEQ(content_t, env.getMap().getNodeTry(v3pos_t(12, 2, 12)).getContent(),
				CONTENT_IGNORE);
		auto top_grazer = std::make_shared<FmMobSAO>(
				&env, v3opos_t(12 * BS, BS, 12 * BS), "test:grazer");
		UASSERT(env.addActiveObject(top_grazer));
		top_grazer->setAcceleration(v3f(0, 0, 0));
		top_grazer->rightClick(nullptr);
		stepMobAndDecide(env, *top_grazer, 0.25f);
		UASSERTEQ(float, top_grazer->getHunger(), 40.0f);
		UASSERTEQ(content_t, env.getMap().getNodeTry(forage_pos).getContent(), forage_id);
		env.getMap().setNode(v3pos_t(12, 2, 12), MapNode(CONTENT_AIR));
		top_grazer->rightClick(nullptr);
		stepMobAndDecide(env, *top_grazer, 0.25f);
		UASSERTEQ(float, top_grazer->getHunger(), 60.0f);
		UASSERTEQ(content_t, env.getMap().getNodeTry(forage_pos).getContent(), forage_id);
		UASSERTEQ(content_t, env.getMap().getNodeTry(v3pos_t(12, 1, 12)).getContent(),
				CONTENT_AIR);
		top_grazer->markForRemoval();
		env.getMap().setNode(forage_pos, MapNode(forage_id));
		auto stat_grazer = std::make_shared<FmMobSAO>(
				&env, v3opos_t(12 * BS, BS, 12 * BS), "test:stat_grazer");
		UASSERT(env.addActiveObject(stat_grazer));
		stat_grazer->rightClick(nullptr);
		stepMobAndDecide(env, *stat_grazer, 0.25f);
		UASSERTEQ(float, stat_grazer->getStats().front().second, 35.0f);
		UASSERTEQ(
				content_t, env.getMap().getNodeTry(forage_pos).getContent(), CONTENT_AIR);
		stat_grazer->markForRemoval();
		env.getMap().setNode(forage_pos, MapNode(forage_id));
		auto full_grazer = std::make_shared<FmMobSAO>(
				&env, v3opos_t(12 * BS, BS, 12 * BS), "test:full_grazer");
		UASSERT(env.addActiveObject(full_grazer));
		full_grazer->rightClick(nullptr);
		stepMobAndDecide(env, *full_grazer, 0.25f);
		UASSERTEQ(float, full_grazer->getHunger(), 100.0f);
		full_grazer->markForRemoval();

		env.getMap().setNode(forage_pos, MapNode(forage_id));
		const v3opos_t patient_pos(12 * BS, BS, 12 * BS);
		auto patient1 =
				std::make_shared<FmMobSAO>(&env, patient_pos, "test:patient_grazer");
		auto patient2 =
				std::make_shared<FmMobSAO>(&env, patient_pos, "test:patient_grazer");
		UASSERT(env.addActiveObject(patient1));
		UASSERT(env.addActiveObject(patient2));
		patient1->setAcceleration(v3f(0, 0, 0));
		patient2->setAcceleration(v3f(0, 0, 0));
		patient1->rightClick(nullptr);
		stepMobAndDecide(env, *patient1, 0.25f);
		patient2->rightClick(nullptr);
		stepMobAndDecide(env, *patient2, 0.25f);
		UASSERTEQ(float, patient1->getHunger(), 40.0f);
		UASSERTEQ(float, patient2->getHunger(), 40.0f);
		const std::string claim_key = fm_mob_food_node_key(forage_pos);
		UASSERT(env.getMobEnvironment().isMobFoodReserved(
				claim_key, patient2->getGUID()));
		for (unsigned int i = 0; i < 4; ++i)
			stepMobAndDecide(env, *patient1, 0.25f);
		UASSERTEQ(float, patient1->getHunger(), 60.0f);
		UASSERTEQ(
				content_t, env.getMap().getNodeTry(forage_pos).getContent(), CONTENT_AIR);
		UASSERT(!env.getMobEnvironment().isMobFoodReserved(
				claim_key, patient2->getGUID()));
		patient1->markForRemoval();

		env.getMap().setNode(forage_pos, MapNode(forage_id));
		patient2->rightClick(nullptr);
		stepMobAndDecide(env, *patient2, 0.25f);
		UASSERT(env.getMobEnvironment().isMobFoodReserved(
				claim_key, patient1->getGUID()));
		{
			std::ofstream out(protect_file);
			out << "core.is_protected = function() return true end\n";
		}
		script->loadMod(protect_file, BUILTIN_MOD_NAME);
		stepMobAndDecide(env, *patient2, 0.25f);
		UASSERT(!env.getMobEnvironment().isMobFoodReserved(
				claim_key, patient1->getGUID()));
		UASSERTEQ(float, patient2->getHunger(), 40.0f);
		UASSERTEQ(content_t, env.getMap().getNodeTry(forage_pos).getContent(), forage_id);
		{
			std::ofstream out(protect_file);
			out << "core.is_protected = function() return false end\n";
		}
		script->loadMod(protect_file, BUILTIN_MOD_NAME);
		patient2->rightClick(nullptr);
		stepMobAndDecide(env, *patient2, 0.25f);
		patient2->markForDeactivation();
		UASSERT(!env.getMobEnvironment().isMobFoodReserved(
				claim_key, patient1->getGUID()));
		UASSERTEQ(float, patient2->getHunger(), 40.0f);
		UASSERTEQ(content_t, env.getMap().getNodeTry(forage_pos).getContent(), forage_id);
		auto patient3 =
				std::make_shared<FmMobSAO>(&env, patient_pos, "test:patient_grazer");
		UASSERT(env.addActiveObject(patient3));
		patient3->setAcceleration(v3f(0, 0, 0));
		patient3->rightClick(nullptr);
		stepMobAndDecide(env, *patient3, 0.25f);
		stepMobAndDecide(env, *patient3, 1.0f);
		UASSERTEQ(float, patient3->getHunger(), 60.0f);
		UASSERTEQ(
				content_t, env.getMap().getNodeTry(forage_pos).getContent(), CONTENT_AIR);
		patient3->markForRemoval();

		auto food = env.spawnItemActiveObject("test:greens", patient_pos,
				ItemStack("test:greens", 2, 0, server.idef()));
		UASSERT(food);
		food->setVelocity(v3f(0, 0, 0));
		food->setAcceleration(v3f(0, 0, 0));
		auto item_eater =
				std::make_shared<FmMobSAO>(&env, patient_pos, "test:patient_item");
		UASSERT(env.addActiveObject(item_eater));
		item_eater->setAcceleration(v3f(0, 0, 0));
		item_eater->rightClick(nullptr);
		stepMobAndDecide(env, *item_eater, 0.25f);
		UASSERTEQ(u16, food->getItemStack().count, 2);
		UASSERTEQ(float, item_eater->getHunger(), 40.0f);
		stepMobAndDecide(env, *item_eater, 1.0f);
		UASSERTEQ(u16, food->getItemStack().count, 1);
		UASSERTEQ(float, item_eater->getHunger(), 60.0f);
		food->markForRemoval();
		item_eater->markForRemoval();

		ContentFeatures poor_water;
		poor_water.name = "test:poor_water";
		poor_water.walkable = false;
		poor_water.liquid_type = LIQUID_SOURCE;
		poor_water.groups["water"] = 1;
		poor_water.groups["mob_water_quality"] = 40;
		const content_t poor_water_id =
				const_cast<NodeDefManager *>(server.ndef())
						->set("test:poor_water", std::move(poor_water));
		ContentFeatures unfit_water;
		unfit_water.name = "test:unfit_water";
		unfit_water.walkable = false;
		unfit_water.liquid_type = LIQUID_SOURCE;
		unfit_water.groups["water"] = 1;
		unfit_water.groups["mob_water_quality"] = 100;
		unfit_water.groups["mob_water_unfit"] = 1;
		const content_t unfit_water_id =
				const_cast<NodeDefManager *>(server.ndef())
						->set("test:unfit_water", std::move(unfit_water));
		ContentFeatures clean_water;
		clean_water.name = "test:clean_water";
		clean_water.walkable = false;
		clean_water.liquid_type = LIQUID_SOURCE;
		clean_water.groups["water"] = 1;
		clean_water.groups["mob_water_quality"] = 80;
		const content_t clean_water_id =
				const_cast<NodeDefManager *>(server.ndef())
						->set("test:clean_water", std::move(clean_water));
		ContentFeatures ground;
		ground.name = "test:water_ground";
		ground.walkable = true;
		const content_t ground_id = const_cast<NodeDefManager *>(server.ndef())
											->set("test:water_ground", std::move(ground));
		for (pos_t x = 9; x <= 15; ++x) {
			for (pos_t z = 10; z <= 14; ++z) {
				env.getMap().setNode(v3pos_t(x, 0, z), MapNode(ground_id));
				for (pos_t y = 1; y <= 3; ++y)
					env.getMap().setNode(v3pos_t(x, y, z), MapNode(CONTENT_AIR));
			}
		}
		env.getMap().setNode(v3pos_t(12, 1, 12), MapNode(unfit_water_id));
		env.getMap().setNode(v3pos_t(14, 1, 12), MapNode(poor_water_id));
		auto thirsty = std::make_shared<FmMobSAO>(
				&env, v3opos_t(13 * BS, 0.5f * BS, 12 * BS), "test:thirsty");
		UASSERT(env.addActiveObject(thirsty));
		UASSERT(!thirsty->isGone());
		thirsty->setAcceleration(v3f(0, 0, 0));
		for (unsigned int i = 0; i < 32; ++i) {
			thirsty->rightClick(nullptr);
			thirsty->step(0.25f, false);
			thirsty->runScheduledDecision();
		}
		UASSERT(thirsty->getWaterNeed() > 99.9f);
		UASSERT(thirsty->getCurrentGoal() != "drink");
		env.getMap().setNode(v3pos_t(14, 1, 12), MapNode(clean_water_id));
		for (unsigned int i = 0; i < 32; ++i) {
			thirsty->rightClick(nullptr);
			thirsty->step(0.25f, false);
			thirsty->runScheduledDecision();
		}
		UASSERT(thirsty->getWaterNeed() < 100.0f);
		thirsty->markForRemoval();
		env.deactivateBlocksAndObjects();
	}

	void testSaveAndRestore(IGameDef *gamedef)
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"(
core.register_craftitem(":test:meat", {description = "Meat", groups = {food_meat_raw = 1}})
core.register_native_mob("test:resident", {
    initial_properties = {hp_max = 23, physical = false, static_save = true},
    behavior = "npc", hunger_max = 100, hunger_initial = 42,
    food_items = {"group:food_meat_raw"}, food_hunger = 20,
    spawn_min_level = 3, spawn_max_level = 3,
    stats = {energy = {min = 0, max = 100, initial = 80, rate = -2, seek_food = true}},
    food_stats = {energy = 25},
    on_activate = function(self, state)
        self.saved = state == "" and "born" or state .. ":restored"
    end,
    get_staticdata = function(self) return self.saved end,
})
core.register_native_mob("test:stat_only", {
    initial_properties = {hp_max = 10, physical = false, static_save = false},
    food_items = {"test:meat"}, food_hunger = 0, food_hp = 0,
    stats = {energy = {min = 0, max = 100, initial = 60, rate = -1,
        seek_food = true, seek_below = 82}},
    food_stats = {energy = 25},
})
core.register_native_mob("test:thermal", {
    initial_properties = {hp_max = 20, physical = false},
    hot_above = 10, hot_damage_rate = 1,
})
core.register_native_mob("test:animated", {
    initial_properties = {hp_max = 20, physical = false},
    animation_idle_start = 1, animation_idle_end = 10, animation_idle_fps = 8,
    animation_walk_start = 20, animation_walk_end = 30, animation_walk_fps = 12,
})
core.register_native_mob("test:sleeper", {
    initial_properties = {hp_max = 20, physical = false},
    behavior = "npc", walk_speed = 1.25,
    animation_idle_start = 1, animation_idle_end = 10, animation_idle_fps = 8,
    animation_walk_start = 20, animation_walk_end = 30, animation_walk_fps = 12,
    animation_sleep_start = 162, animation_sleep_end = 166, animation_sleep_fps = 10,
})
assert(not pcall(core.register_native_mob, "test:bad_sleeper", {
    initial_properties = {hp_max = 20, physical = false},
    animation_idle_fps = 8, animation_walk_fps = 12,
    animation_sleep_start = 166, animation_sleep_end = 162, animation_sleep_fps = 10,
}))
core.register_native_mob("test:custom", {
    initial_properties = {hp_max = 20, physical = false, static_save = true,
        collisionbox = {-0.4, -0.5, -0.4, 0.4, 0.8, 0.4}},
    hunger_max = 100, hunger_initial = 80,
    spawn_min_level = 1, spawn_max_level = 6,
    stats = {
        capacity = {min = 0, max = 30, initial = 20},
        reserve = {min = -10, max = 10, initial = 0},
    },
    faction = "base", groups = {"base"},
})
)";
			std::ofstream world(server.getWorldPath() + DIR_DELIM "world.mt");
			world << "backend = dummy\n";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		script->loadBuiltin();
		script->loadMod(filename, BUILTIN_MOD_NAME);
		MetricsBackend metrics;
		EmergeManager emerge(&server, &metrics);
		auto map = std::make_unique<ServerMap>(
				server.getWorldPath(), gamedef, &emerge, &metrics);
		UASSERT(map->settings_mgr.makeMapgenParams());
		ServerEnvironment env(std::move(map), &server, &metrics);
		env.loadMeta();
		script->initializeEnvironment(&env);
		const v3opos_t pos(0, 0, 0);
		auto *block = env.getMap().emergeBlock(v3pos_t(0, 0, 0), true);
		UASSERT(block);
		env.getMap().setNode(v3pos_t(0, 0, 0), MapNode(CONTENT_AIR));
		auto animated = std::make_shared<FmMobSAO>(&env, pos, "test:animated");
		UASSERT(env.addActiveObject(animated));
		animated->setAcceleration(v3f(0, 0, 0));
		stepMobAndDecide(env, *animated, 0.01f);
		auto animation = animated->getAnimation(static_cast<u16>(0));
		UASSERT(animation);
		UASSERTEQ(float, animation->min_frame, 1.0f);
		UASSERTEQ(float, animation->fps, 8.0f);
		animated->setVelocity(v3f(BS, 0, 0));
		stepMobAndDecide(env, *animated, 0.01f);
		animation = animated->getAnimation(static_cast<u16>(0));
		UASSERT(animation);
		UASSERTEQ(float, animation->min_frame, 20.0f);
		UASSERTEQ(float, animation->fps, 12.0f);
		animated->setVelocity(v3f(0, 0, 0));
		stepMobAndDecide(env, *animated, 0.01f);
		animation = animated->getAnimation(static_cast<u16>(0));
		UASSERT(animation);
		UASSERTEQ(float, animation->min_frame, 1.0f);
		animated->markForRemoval();
		auto sleeper = std::make_shared<FmMobSAO>(&env, pos, "test:sleeper");
		UASSERT(env.addActiveObject(sleeper));
		sleeper->setAcceleration(v3f(0, 0, 0));
		UASSERT(sleeper->startTaskMovement(sleeper->getBasePosition(), 0.25f));
		UASSERT(sleeper->setSleepPose(true));
		sleeper->runScheduledDecision();
		stepMobAndDecide(env, *sleeper, 0.01f);
		UASSERTEQ(std::string, sleeper->getTaskMovementStatus(), "arrived");
		auto sleep_animation = sleeper->getAnimation(static_cast<u16>(0));
		UASSERT(sleep_animation);
		UASSERTEQ(float, sleep_animation->min_frame, 162.0f);
		UASSERTEQ(float, sleep_animation->max_frame, 166.0f);
		UASSERTEQ(float, sleep_animation->fps, 10.0f);
		UASSERT(!sleep_animation->loop);
		UASSERT(sleeper->startTaskMovement(v3opos_t(BS, 0, 0), 0.25f));
		sleeper->runScheduledDecision();
		stepMobAndDecide(env, *sleeper, 0.01f);
		sleep_animation = sleeper->getAnimation(static_cast<u16>(0));
		UASSERT(sleep_animation);
		UASSERTEQ(float, sleep_animation->min_frame, 20.0f);
		UASSERTEQ(float, sleep_animation->fps, 12.0f);
		sleeper->cancelTaskMovement();
		sleeper->runScheduledDecision();
		stepMobAndDecide(env, *sleeper, 0.01f);
		sleep_animation = sleeper->getAnimation(static_cast<u16>(0));
		UASSERT(sleep_animation);
		UASSERTEQ(float, sleep_animation->min_frame, 1.0f);
		UASSERT(sleeper->setSleepPose(false));
		sleeper->markForRemoval();
		const auto heat_test_file = getTestTempFile();
		block->heat_last_update = 0;
		block->humidity_last_update = 0;
		{
			std::ofstream out(heat_test_file);
			out << "assert(core.get_native_mob_heat({x=0,y=0,z=0}) == nil)\n"
				   "assert(core.get_native_mob_heat({x=64,y=0,z=0}) == nil)\n"
				   "assert(core.get_native_mob_humidity({x=0,y=0,z=0}) == nil)\n"
				   "assert(core.get_native_mob_humidity({x=64,y=0,z=0}) == nil)\n";
		}
		script->loadMod(heat_test_file, BUILTIN_MOD_NAME);
		block->heat = 25;
		block->heat_add = -5;
		block->heat_last_update = 1;
		block->humidity = 45;
		block->humidity_add = -5;
		block->humidity_last_update = 1;
		{
			std::ofstream out(heat_test_file);
			out << "assert(core.get_native_mob_heat({x=0,y=0,z=0}) == 20)\n"
				   "assert(core.get_native_mob_humidity({x=0,y=0,z=0}) == 40)\n";
		}
		script->loadMod(heat_test_file, BUILTIN_MOD_NAME);
		auto *hot_block = env.getMap().emergeBlock(v3pos_t(1, 0, 0), true);
		UASSERT(hot_block);
		ContentFeatures lava;
		lava.name = "test:contact_lava";
		lava.liquid_type = LIQUID_SOURCE;
		lava.damage_per_second = 3.0f;
		lava.groups["lava"] = 1;
		const content_t lava_id = const_cast<NodeDefManager *>(server.ndef())
										  ->set(lava.name, std::move(lava));
		hot_block->heat = 20;
		hot_block->heat_last_update = 1;
		env.getMap().setNode(v3pos_t(16, 0, 0), MapNode(CONTENT_AIR));
		auto thermal =
				std::make_shared<FmMobSAO>(&env, v3opos_t(16 * BS, 0, 0), "test:thermal");
		UASSERT(env.addActiveObject(thermal));
		thermal->setAcceleration(v3f(0, 0, 0));
		const v3opos_t thermal_position = thermal->getBasePosition();
		const aabb3f &thermal_box = thermal->m_prop.collisionbox;
		const v3pos_t contact_min =
				oposToPos(thermal_position + v3opos_t::from(thermal_box.MinEdge) * BS +
								  v3opos_t(0.01f * BS),
						BS);
		const v3pos_t contact_max =
				oposToPos(thermal_position + v3opos_t::from(thermal_box.MaxEdge) * BS -
								  v3opos_t(0.01f * BS),
						BS);
		const v3bpos_t min_block = getNodeBlockPos(contact_min);
		const v3bpos_t max_block = getNodeBlockPos(contact_max);
		for (pos_t x = min_block.X; x <= max_block.X; ++x)
			for (pos_t y = min_block.Y; y <= max_block.Y; ++y)
				for (pos_t z = min_block.Z; z <= max_block.Z; ++z)
					env.getMap().emergeBlock(v3pos_t(x, y, z), true);
		for (pos_t x = contact_min.X; x <= contact_max.X; ++x)
			for (pos_t y = contact_min.Y; y <= contact_max.Y; ++y)
				for (pos_t z = contact_min.Z; z <= contact_max.Z; ++z)
					env.getMap().setNode(v3pos_t(x, y, z), MapNode(CONTENT_AIR));
		env.getMap().setNode(contact_min, MapNode(lava_id));
		const auto contact =
				thermal->sampleContactState(thermal_position, true, true, true);
		UASSERT(contact.water_available && contact.contact_available &&
				contact.lava_contact);
		UASSERTEQ(float, contact.immersion, 0.0f);
		UASSERTEQ(float, contact.node_contact_damage, 3.0f);
		env.getMap().setNode(contact_min, MapNode(CONTENT_AIR));
		for (unsigned int i = 0; i < 5; ++i)
			stepMobAndDecide(env, *thermal, 1.0f);
		UASSERT(thermal->getHP() < 20);
		thermal->markForRemoval();
		auto mob = std::make_shared<FmMobSAO>(&env, pos, "test:resident");
		const u16 id = env.addActiveObject(mob);
		UASSERT(id && !mob->isGone());
		UASSERTEQ(u16, mob->getHP(), 23);
		UASSERTEQ(u16, mob->getLevel(), 3);
		UASSERTEQ(float, mob->getHunger(), 42.0f);
		ItemStack wield("test:meat", 1, 1234, server.idef());
		wield.metadata.setString("owner", "resident");
		UASSERT(mob->setWieldedItem(wield));
		ItemStack selected;
		mob->getWieldedItem(&selected);
		UASSERTEQ(std::string, selected.getItemString(), wield.getItemString());
		UASSERTEQ(std::string, script->fm_mob_GetStaticdata(id), "born");
		auto item = env.spawnItemActiveObject(
				"test:meat", pos, ItemStack("test:meat", 2, 0, server.idef()));
		UASSERT(item && !item->isGone());
		mob->setAcceleration(v3f(0, 0, 0));
		mob->rightClick(nullptr);
		for (unsigned int i = 0; i < 5; ++i)
			stepMobAndDecide(env, *mob, 1.0f);
		UASSERTEQ(float, mob->getHunger(), 82.0f);
		UASSERTEQ(u16, item->getItemStack().count, 0);
		UASSERT(item->isGone());
		const auto resident_stats = mob->getStats();
		UASSERTEQ(size_t, resident_stats.size(), 1);
		UASSERTEQ(std::string, resident_stats[0].first, "energy");
		UASSERT(resident_stats[0].second >= 0.0f && resident_stats[0].second <= 100.0f);
		item->markForRemoval();

		auto stat_only = std::make_shared<FmMobSAO>(&env, pos, "test:stat_only");
		UASSERT(env.addActiveObject(stat_only));
		auto stat_food = env.spawnItemActiveObject(
				"test:meat", pos, ItemStack("test:meat", 2, 0, server.idef()));
		UASSERT(stat_food && !stat_food->isGone());
		const std::uint64_t food_transfer =
				env.getMobEnvironment().prepareMobFoodTransferPair(
						stat_only.get(), stat_food.get());
		UASSERT(food_transfer != 0);
		UASSERT(env.getMobEnvironment().replayMobFoodTransfers(block));
		UASSERT(!stat_only->isGone());
		UASSERTEQ(u16, stat_food->getItemStack().count, 2);
		stat_only->setAcceleration(v3f(0, 0, 0));
		stat_only->rightClick(nullptr);
		stepMobAndDecide(env, *stat_only, 0.25f);
		UASSERTEQ(u16, stat_food->getItemStack().count, 1);
		UASSERTEQ(u16, stat_only->getHunger(), 0.0f);
		UASSERTEQ(u16, stat_only->getHP(), 10);
		UASSERTEQ(float, stat_only->getStats().front().second, 85.0f);
		for (unsigned int i = 0; i < 4; ++i)
			stepMobAndDecide(env, *stat_only, 1.0f);
		// The 0.25-second remainder is accounted by the 1 Hz stat updates.
		// The second feeding clamps energy to its maximum before the next update.
		UASSERTEQ(float, stat_only->getStats().front().second, 98.75f);
		UASSERTEQ(u16, stat_food->getItemStack().count, 0);
		std::string stat_data;
		stat_only->getStaticData(&stat_data);
		UASSERT(stat_only->setStat("energy", 1000.0f));
		UASSERTEQ(float, stat_only->getStats().front().second, 100.0f);
		UASSERT(!stat_only->canFeedFoodItem(ItemStack("test:meat", 1, 0, server.idef())));
		auto restored_stat_only = std::make_shared<FmMobSAO>(
				&env, v3f(0, 0, 0), stat_data, FmMobSAO::StaticDataTag{});
		UASSERT(restored_stat_only->staticDataIsValid());
		UASSERT(env.addActiveObject(restored_stat_only));
		const auto restored_stat_values = restored_stat_only->getStats();
		UASSERTEQ(size_t, restored_stat_values.size(), 1);
		UASSERTEQ(std::string, restored_stat_values[0].first, "energy");
		UASSERT(std::abs(restored_stat_values[0].second - 98.75f) < 0.0011f);
		restored_stat_only->markForRemoval();
		stat_only->markForRemoval();

		mob->setHP(7, PlayerHPChangeReason(PlayerHPChangeReason::SET_HP));
		mob->setAcceleration(v3f(0, 0, 0));
		env.step(std::max(g_settings->getFloat("active_block_mgmt_interval"), 5.0f) +
				 0.1f);
		UASSERT(!env.getActiveObject(id));
		UASSERTEQ(size_t, block->m_static_objects.getStoredSize(), 1);
		{
			const StaticObject stored_resident =
					block->m_static_objects.getAllStored().front();
			for (pos_t i = 1; i <= 32; ++i) {
				auto *far_block =
						env.getMap().emergeBlock(v3pos_t(i * MAP_BLOCKSIZE, 0, 0), true);
				UASSERT(far_block);
				StaticObject far_resident = stored_resident;
				far_resident.pos = oposToV3f(v3opos_t(i * MAP_BLOCKSIZE * BS, 0, 0));
				far_block->m_static_objects.insert(0, far_resident);
			}
			FmMobPopulationIndex population;
			population.refresh(env.getServerMap());
			const auto counts = population.countSpecies(
					"test:resident", {0, 0, 0}, 10.0f * BS, 2.0f * BS, {0, 0, 0});
			UASSERTEQ(size_t, counts.species, 33);
			UASSERTEQ(size_t, counts.region, 1);
			UASSERTEQ(size_t, counts.rule_region, 1);
			UASSERTEQ(size_t, counts.block, 1);
			auto *changed_block =
					env.getMap().getBlockNoCreateNoEx(v3pos_t(MAP_BLOCKSIZE, 0, 0));
			UASSERT(changed_block);
			changed_block->m_static_objects.clearStored();
			population.refresh(env.getServerMap());
			UASSERTEQ(size_t, population.speciesCount("test:resident"), 32);
			changed_block->m_static_objects.pushStored(stored_resident);
			population.refresh(env.getServerMap());
			UASSERTEQ(size_t, population.speciesCount("test:resident"), 33);
			auto *late_block = env.getMap().emergeBlock(v3pos_t(0, 1, 0), true);
			UASSERT(late_block);
			population.refresh(env.getServerMap());
			UASSERTEQ(size_t, population.speciesCount("test:resident"), 33);
			StaticObject late_resident = stored_resident;
			late_resident.pos = oposToV3f(v3opos_t(0, MAP_BLOCKSIZE * BS, 0));
			late_block->m_static_objects.insert(0, late_resident);
			population.refresh(env.getServerMap());
			UASSERTEQ(size_t, population.speciesCount("test:resident"), 34);
			late_block->m_static_objects.clearStored();
			for (size_t i = 0; i <= StaticObjectList::FM_CHANGE_LOG_CAPACITY; ++i)
				late_block->m_static_objects.touchFmGeneration();
			population.refresh(env.getServerMap());
			UASSERTEQ(size_t, population.speciesCount("test:resident"), 33);
			auto &server_map = env.getServerMap();
			auto late_block_ptr = server_map.getBlock(v3pos_t(0, 1, 0));
			UASSERT(late_block_ptr);
			std::unordered_map<MapBlockPtr, int> deleted_blocks;
			auto *old_delete_queue = server_map.m_blocks_delete;
			server_map.m_blocks_delete = &deleted_blocks;
			{
				const auto lock = server_map.m_blocks.lock_unique_rec();
				server_map.eraseBlock(late_block_ptr);
			}
			server_map.m_blocks_delete = old_delete_queue;
			population.refresh(server_map);
			UASSERTEQ(size_t, population.speciesCount("test:resident"), 33);
		}
		mob.reset();
		// Simulate changed species settings before the saved individual loads.
		const auto changed_definition = getTestTempFile();
		{
			std::ofstream out(changed_definition);
			out << "local def = core.registered_native_mobs['test:resident']\n"
				   "def.spawn_min_level = 9\n"
				   "def.spawn_max_level = 9\n";
		}
		script->loadMod(changed_definition, BUILTIN_MOD_NAME);
		env.forceActivateBlock(block);
		UASSERTEQ(size_t, block->m_static_objects.getActiveSize(), 1);
		const u16 restored_id = block->m_static_objects.getAllActives().begin()->first;
		auto *restored = dynamic_cast<FmMobSAO *>(env.getActiveObject(restored_id));
		UASSERT(restored && !restored->isGone());
		UASSERTEQ(u16, restored->getHP(), 7);
		UASSERTEQ(u16, restored->getLevel(), 3);
		UASSERTEQ(float, restored->getHunger(), 82.0f);
		restored->getWieldedItem(&selected);
		UASSERTEQ(std::string, selected.getItemString(), wield.getItemString());
		UASSERTEQ(
				std::string, script->fm_mob_GetStaticdata(restored_id), "born:restored");

		const auto custom_file = getTestTempFile();
		{
			std::ofstream out(custom_file);
			out << R"(
local mob = assert(core.add_native_mob({x=0, y=0, z=0}, "test:custom", {
    initial_hunger = 25, level = 3, home = {x=1, y=2, z=3},
    faction = "instance", groups = {"team", "ally"},
    initial_stats = {capacity = 26},
    visual_scale = 2, scale_collisionbox = true,
}))
local info = assert(core.get_native_mob_info(mob))
assert(info.faction == "instance" and info.level == 3 and info.hunger == 25)
assert(info.home.x == 1 and info.home.y == 2 and info.home.z == 3)
assert(info.stats.capacity == 26 and info.stats.reserve == 0)
assert(core.set_native_mob_stat(mob, "capacity", 999))
assert(assert(core.get_native_mob_info(mob)).stats.capacity == 30)
assert(not core.set_native_mob_stat(mob, "undefined_stat", 1))
assert(not pcall(core.add_native_mob, {x=0,y=0,z=0}, "test:custom", {
    initial_stats = {undefined_stat = 1},
}))
assert(info.groups[1] == "ally" and info.groups[2] == "team")
assert(info.instance_visual_scale == 2 and info.scale_collisionbox)
local properties = mob:get_properties()
assert(properties.visual_size.x == 2)
assert(properties.collisionbox[2] == -1 and math.abs(properties.selectionbox[3] + 0.8) < 0.0001)
)";
		}
		script->loadMod(custom_file, BUILTIN_MOD_NAME);
		std::shared_ptr<FmMobSAO> custom;
		std::vector<ServerActiveObjectPtr> objects;
		env.getMobEnvironment().getAllActiveObjects(objects);
		for (const auto &object : objects) {
			auto candidate = std::dynamic_pointer_cast<FmMobSAO>(object);
			if (candidate && candidate->getName() == "test:custom")
				custom = std::move(candidate);
		}
		UASSERT(custom);
		UASSERTEQ(std::string, custom->getFaction(), "instance");
		UASSERT(custom->getGroups().size() == 2);
		std::string custom_data;
		custom->getStaticData(&custom_data);
		custom->markForRemoval();
		env.removeRemovedObjects();
		auto restored_custom = std::make_shared<FmMobSAO>(
				&env, v3f(0, 0, 0), custom_data, FmMobSAO::StaticDataTag{});
		UASSERT(restored_custom->staticDataIsValid());
		UASSERT(env.addActiveObject(restored_custom));
		UASSERTEQ(std::string, restored_custom->getFaction(), "instance");
		UASSERT(restored_custom->getGroups().size() == 2);
		UASSERTEQ(float, restored_custom->getHunger(), 25.0f);
		const auto custom_stats = restored_custom->getStats();
		UASSERTEQ(size_t, custom_stats.size(), 2);
		UASSERTEQ(std::string, custom_stats[0].first, "capacity");
		UASSERTEQ(float, custom_stats[0].second, 30.0f);
		UASSERTEQ(std::string, custom_stats[1].first, "reserve");
		UASSERTEQ(float, custom_stats[1].second, 0.0f);
		UASSERTEQ(u16, restored_custom->getLevel(), 3);
		UASSERTEQ(float, restored_custom->accessObjectProperties()->visual_size.X, 2.0f);
		UASSERTEQ(float,
				restored_custom->accessObjectProperties()->collisionbox.MinEdge.Y, -1.0f);
		restored_custom->markForRemoval();
		env.removeRemovedObjects();

		std::istringstream is(custom_data, std::ios::binary);
		UASSERT(readU8(is) == 1);
		const std::string species = deSerializeString16(is);
		std::string state = deSerializeString32(is);
		// Rebuild the exact v6 prefix. Later state versions added many fields,
		// so trimming only through v9 leaves bytes that a v6 decoder rejects.
		std::istringstream state_reader(state, std::ios::binary);
		readU8(state_reader);  // version
		readU16(state_reader); // HP
		readU32(state_reader); // RNG state
		readU16(state_reader); // level
		readU16(state_reader); // hunger
		readS64(state_reader);
		readS64(state_reader);
		readS64(state_reader);
		deSerializeString32(state_reader); // Lua static data
		readF1000(state_reader);
		readF1000(state_reader);
		readU8(state_reader); // wild flag
		readU32(state_reader);
		readU32(state_reader);
		readU32(state_reader);			   // growth age
		readF1000(state_reader);		   // growth scale
		deSerializeString32(state_reader); // wielded item (v6)
		const std::streamoff v6_size = state_reader.tellg();
		UASSERT(v6_size >= 0 && static_cast<size_t>(v6_size) <= state.size());
		state.resize(static_cast<size_t>(v6_size));
		state[0] = 6;
		std::ostringstream legacy(std::ios::binary);
		writeU8(legacy, 1);
		legacy << serializeString16(species) << serializeString32(state);
		const std::streamoff tail = is.tellg();
		UASSERT(tail >= 0 && static_cast<size_t>(tail) <= custom_data.size());
		legacy.write(custom_data.data() + tail, custom_data.size() - tail);
		auto old_restore = std::make_shared<FmMobSAO>(
				&env, v3f(0, 0, 0), legacy.str(), FmMobSAO::StaticDataTag{});
		UASSERT(old_restore->staticDataIsValid());
		UASSERT(env.addActiveObject(old_restore));
		UASSERTEQ(std::string, old_restore->getFaction(), "base");
		UASSERT(old_restore->getGroups().size() == 1 &&
				old_restore->getGroups()[0] == "base");
		UASSERTEQ(float, old_restore->getHunger(), 25.0f);
		UASSERTEQ(float, old_restore->getStats().front().second, 20.0f);
		UASSERTEQ(float, old_restore->getStats().back().second, 0.0f);
		UASSERTEQ(float, old_restore->getInstanceVisualScale(), 1.0f);
		UASSERT(!old_restore->getInstanceCollisionScaling());
		old_restore->markForRemoval();
		env.deactivateBlocksAndObjects();
	}
};

static TestFmMobLifecycle g_test_instance;
