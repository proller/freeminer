// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "server/fm_mob_environment.h"
#include "test.h"
#include "contrib/itemsao.h"
#include "emerge.h"
#include "remoteplayer.h"
#include "server/player_sao.h"
#include "mock_server.h"
#include "nodedef.h"
#include "server/fm_mob_sao.h"
#include "serverenvironment.h"
#include "servermap.h"

#include <fstream>

namespace
{

void stepMobAndDecide(ServerEnvironment &env, FmMobSAO &mob, float dtime)
{
	mob.step(dtime, false);
	env.getMobEnvironment().refreshMobPlayerSnapshot();
	env.getMobEnvironment().refreshMobSpatialSnapshot();
	env.getMobEnvironment().runMobDecisions();
}

}

class TestMobPlayer : public PlayerSAO
{
public:
	using PlayerSAO::PlayerSAO;

	void removingFromEnvironment() override
	{
		// The native-mob mock has no player database or complete session lifecycle.
		if (auto *player = getPlayer())
			player->setPlayerSAO(nullptr);
		ServerActiveObject::removingFromEnvironment();
	}
};

class TestFmMobHunt : public TestBase
{
public:
	TestFmMobHunt() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMobHunt"; }
	void runTests(IGameDef *gamedef) override { TEST(testBiteCooldown, gamedef); }

	void testBiteCooldown(IGameDef *gamedef)
	{
		(void)gamedef;
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"(
core.register_craftitem(":test:meat", {description = "Meat", groups = {food_meat_raw = 1}})
core.register_native_mob("test:prey", {
    initial_properties = {hp_max = 20, physical = false},
})
core.register_native_mob("test:hunter", {
    initial_properties = {hp_max = 20, physical = false},
    hunger_max = 100, hunger_initial = 40,
    hunt_species = {"test:prey"}, hunt_radius = 8,
    hunt_reach = 1.5, hunt_damage = 3, hunt_interval = 2,
    hunt_duration = 3, hunt_leash = 8,
})
core.register_native_mob("test:food_prey", {
    initial_properties = {hp_max = 3, physical = false},
    on_death = function(self)
        core.add_item(self.object:get_pos(), "test:meat")
    end,
})
core.register_native_mob("test:food_hunter", {
    initial_properties = {hp_max = 20, physical = false},
    hunger_max = 100, hunger_initial = 40,
    food_items = {"group:food_meat_raw"}, food_hunger = 20,
    hunt_species = {"test:food_prey"}, hunt_radius = 8,
    hunt_reach = 1.5, hunt_damage = 3, hunt_interval = 2,
})
core.register_native_mob("test:blocked_hunter", {
    initial_properties = {hp_max = 20, physical = true,
        collide_with_objects = false,
        collisionbox = {-0.2, -0.2, -0.2, 0.2, 0.2, 0.2}},
    hunger_max = 100, hunger_initial = 40,
    food_items = {"group:food_meat_raw"}, food_hunger = 20,
    hunt_species = {"test:prey"}, hunt_radius = 8,
    hunt_reach = 1.5, hunt_damage = 3, hunt_interval = 2,
    walk_speed = 1,
})
core.register_entity(":test:lua_wild", {
    initial_properties = {hp_max = 20, physical = false},
    owner = "", tamed = false,
    on_punch = function(self) self.was_punched = true; return false end,
})
core.register_entity(":test:lua_owned", {
    initial_properties = {hp_max = 20, physical = false}, owner = "alice",
})
core.register_entity(":test:lua_tamed", {
    initial_properties = {hp_max = 20, physical = false}, tamed = true,
})
core.register_native_mob("test:lua_hunter", {
    initial_properties = {hp_max = 20, physical = false},
    hunger_max = 100, hunger_initial = 40,
    hunt_lua_entities = {"test:lua_wild", "test:lua_owned", "test:lua_tamed"},
    can_hunt_lua = function(self, object, entity) return true end,
    hunt_radius = 8, hunt_reach = 1.5, hunt_damage = 3, hunt_interval = 2,
})
core.register_native_mob("test:group_hunter", {
    initial_properties = {hp_max = 20, physical = false},
    hunger_max = 100, hunger_initial = 40,
    faction = "pack", groups = {"predator"},
    hunt_factions = {"deer"}, hunt_groups = {"grazer"},
    hunt_radius = 8, hunt_reach = 1.5, hunt_damage = 2, hunt_interval = 2,
})
core.register_native_mob("test:lua_group_hunter", {
    initial_properties = {hp_max = 20, physical = false},
    hunger_max = 100, hunger_initial = 40,
    hunt_lua_groups = {"wild_prey"},
    can_hunt_lua = function(self, object, entity) return true end,
    hunt_radius = 8, hunt_reach = 1.5, hunt_damage = 3, hunt_interval = 2,
})
core.register_native_mob("test:player_hunter", {
    initial_properties = {hp_max = 20, physical = false},
    hunger_max = 100, hunger_initial = 40,
    hunt_players = true,
    can_hunt_player = function(self, object) return object:is_player() end,
    hunt_radius = 8, hunt_reach = 1.5, hunt_damage = 3, hunt_interval = 2,
})
core.register_native_mob("test:retaliator", {
    initial_properties = {hp_max = 20, physical = false},
    hunger_max = 100, hunger_initial = 100, faction = "pack",
    hunt_species = {"test:prey"}, retaliation_seconds = 3,
    hunt_radius = 8, hunt_reach = 1.5, hunt_damage = 2, hunt_interval = 2,
})
core.register_native_mob("test:defended_ally", {
    initial_properties = {hp_max = 20, physical = false},
    faction = "deer", attacker_memory_seconds = 30,
})
core.register_native_mob("test:ally_defender", {
    initial_properties = {hp_max = 20, physical = false},
    faction = "pack", ally_factions = {"deer"},
    defend_allies = true, defend_radius = 8,
    hunt_damage = 3, hunt_interval = 2,
})
core.register_native_mob("test:player_retaliator", {
    initial_properties = {hp_max = 20, physical = false},
    hunger_max = 100, hunger_initial = 100,
    hunt_players = true,
    can_hunt_player = function(self, object) return object:is_player() end,
    retaliation_seconds = 3,
    hunt_radius = 8, hunt_reach = 1.5, hunt_damage = 1, hunt_interval = 2,
})
core.register_native_mob("test:attacker_memory", {
    initial_properties = {hp_max = 20, physical = false, static_save = true},
    attacker_memory_seconds = 60,
})
core.register_native_mob("test:lua_fleer", {
    initial_properties = {hp_max = 20, physical = false},
    flee_lua_entities = {"test:lua_wild"}, flee_radius = 8,
})
core.register_native_mob("test:group_fleer", {
    initial_properties = {hp_max = 20, physical = false},
    flee_factions = {"deer"}, flee_groups = {"grazer"},
    flee_lua_groups = {"wild_prey"},
    flee_ignore_visibility = true, flee_radius = 8,
})
core.register_native_mob("test:rat_fleer", {
    initial_properties = {hp_max = 20, physical = false},
    flee_all_native_mobs = true, flee_ignore_visibility = true, flee_radius = 8,
    flee_memory = 2,
})
core.register_native_mob("test:visible_fleer", {
    initial_properties = {hp_max = 20, physical = false},
    flee_species = {"test:prey"}, flee_radius = 8,
})
core.is_protected = function(pos) return pos.x == 1 end
assert(not pcall(core.register_native_mob, "test:missing_player_policy", {
    initial_properties = {}, hunt_players = true,
}))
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
		auto *node_defs = const_cast<NodeDefManager *>(server.ndef());
		ContentFeatures wall;
		wall.name = "test:mob_wall";
		const content_t wall_id = node_defs->set("test:mob_wall", std::move(wall));
		ContentFeatures plants;
		plants.name = "test:nonwalkable_plant";
		plants.walkable = false;
		const content_t plant =
				node_defs->set("test:nonwalkable_plant", std::move(plants));
		UASSERT(env.getMap().emergeBlock(v3pos_t(0, 0, 0), true));
		env.getMap().setNode(v3pos_t(0, 0, 0), MapNode(CONTENT_AIR));
		const v3opos_t pos(0, 0, 0);
		auto prey = std::make_shared<FmMobSAO>(&env, pos, "test:prey");
		auto hunter = std::make_shared<FmMobSAO>(&env, pos, "test:hunter");
		UASSERT(env.addActiveObject(prey));
		UASSERT(env.addActiveObject(hunter));
		prey->setAcceleration(v3f(0, 0, 0));
		hunter->setAcceleration(v3f(0, 0, 0));
		hunter->rightClick(nullptr);
		stepMobAndDecide(env, *hunter, 0.25f);
		UASSERTEQ(u16, prey->getHP(), 17);
		UASSERTEQ(float, hunter->getHunger(), 40.0f);
		stepMobAndDecide(env, *hunter, 0.25f);
		UASSERTEQ(u16, prey->getHP(), 17);
		for (unsigned int i = 0; i < 7; ++i)
			stepMobAndDecide(env, *hunter, 0.25f);
		UASSERTEQ(u16, prey->getHP(), 14);
		for (unsigned int i = 0; i < 4; ++i)
			stepMobAndDecide(env, *hunter, 0.25f);
		UASSERT(hunter->getCurrentGoal() != "hunt");
		UASSERT(hunter->getSelectedTarget().empty());
		for (unsigned int i = 0; i < 8; ++i)
			stepMobAndDecide(env, *hunter, 0.25f);
		UASSERTEQ(u16, prey->getHP(), 14);
		prey->markForRemoval();
		hunter->markForRemoval();
		auto food_prey = std::make_shared<FmMobSAO>(&env, pos, "test:food_prey");
		auto food_hunter = std::make_shared<FmMobSAO>(&env, pos, "test:food_hunter");
		UASSERT(env.addActiveObject(food_prey));
		UASSERT(env.addActiveObject(food_hunter));
		food_prey->setAcceleration(v3f(0, 0, 0));
		food_hunter->setAcceleration(v3f(0, 0, 0));
		food_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *food_hunter, 0.25f);
		UASSERT(food_prey->isGone());
		UASSERTEQ(float, food_hunter->getHunger(), 40.0f);
		food_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *food_hunter, 0.25f);
		UASSERTEQ(float, food_hunter->getHunger(), 60.0f);
		auto lua_food = std::make_shared<LuaEntitySAO>(
				&env, oposToV3f(pos), "__builtin:item", "test:meat 2");
		UASSERT(env.addActiveObject(lua_food));
		const auto lua_food_file = getTestTempFile();
		{
			std::ofstream out(lua_food_file);
			out << "core.luaentities[" << lua_food->getId()
				<< "].set_item = function() end\n";
		}
		script->loadMod(lua_food_file, BUILTIN_MOD_NAME);
		ItemStack taken;
		bool empty = false;
		UASSERT(!script->fm_mob_TakeFood(
				food_hunter->getId(), lua_food->getId(), &taken, &empty));
		{
			std::ofstream out(lua_food_file);
			out << "core.luaentities[" << lua_food->getId() << "].set_item = nil\n";
		}
		script->loadMod(lua_food_file, BUILTIN_MOD_NAME);
		UASSERT(food_hunter->matchesFoodDiet(
				ItemStack("test:meat", 1, 0, server.idef())));
		UASSERT(script->fm_mob_TakeFood(
				food_hunter->getId(), lua_food->getId(), &taken, &empty));
		UASSERTEQ(u16, taken.count, 1);
		UASSERT(!empty);
		UASSERT(script->fm_mob_TakeFood(
				food_hunter->getId(), lua_food->getId(), &taken, &empty));
		UASSERT(empty);
		lua_food->markForRemoval();
		auto removed_food = std::make_shared<LuaEntitySAO>(
				&env, oposToV3f(pos), "__builtin:item", "test:meat 1");
		UASSERT(env.addActiveObject(removed_food));
		{
			std::ofstream out(lua_food_file);
			out << "core.luaentities[" << removed_food->getId()
				<< "].set_item = function(self, item) self.itemstring = item; "
				   "self.object:remove() end\n";
		}
		script->loadMod(lua_food_file, BUILTIN_MOD_NAME);
		empty = false;
		UASSERT(script->fm_mob_TakeFood(
				food_hunter->getId(), removed_food->getId(), &taken, &empty));
		UASSERT(empty && removed_food->isGone());
		auto removed_stack = std::make_shared<LuaEntitySAO>(
				&env, oposToV3f(pos), "__builtin:item", "test:meat 2");
		UASSERT(env.addActiveObject(removed_stack));
		{
			std::ofstream out(lua_food_file);
			out << "core.luaentities[" << removed_stack->getId()
				<< "].set_item = function(self, item) self.itemstring = item; "
				   "self.object:remove() end\n";
		}
		script->loadMod(lua_food_file, BUILTIN_MOD_NAME);
		UASSERT(!script->fm_mob_TakeFood(
				food_hunter->getId(), removed_stack->getId(), &taken, &empty));
		UASSERT(removed_stack->isGone());
		food_hunter->markForRemoval();
		env.getMap().setNode(v3pos_t(1, 0, 0), MapNode(CONTENT_AIR));
		auto protected_food = env.spawnItemActiveObject("test:meat", v3opos_t(BS, 0, 0),
				ItemStack("test:meat", 1, 0, server.idef()));
		UASSERT(protected_food);
		auto food_guard = std::make_shared<FmMobSAO>(&env, pos, "test:food_hunter");
		UASSERT(env.addActiveObject(food_guard));
		food_guard->rightClick(nullptr);
		stepMobAndDecide(env, *food_guard, 0.25f);
		UASSERTEQ(float, food_guard->getHunger(), 40.0f);
		UASSERTEQ(u16, protected_food->getItemStack().count, 1);
		food_guard->markForRemoval();
		auto protected_prey =
				std::make_shared<FmMobSAO>(&env, v3opos_t(BS, 0, 0), "test:prey");
		auto policy_hunter = std::make_shared<FmMobSAO>(&env, pos, "test:hunter");
		UASSERT(env.addActiveObject(protected_prey));
		UASSERT(env.addActiveObject(policy_hunter));
		policy_hunter->setAcceleration(v3f(0, 0, 0));
		policy_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *policy_hunter, 0.25f);
		UASSERTEQ(u16, protected_prey->getHP(), 20);
		auto near_protected =
				std::make_shared<FmMobSAO>(&env, v3opos_t(0.6f * BS, 0, 0), "test:prey");
		auto alternate_prey = std::make_shared<FmMobSAO>(&env, pos, "test:prey");
		auto alternate_hunter = std::make_shared<FmMobSAO>(
				&env, v3opos_t(0.49f * BS, 0, 0), "test:hunter");
		UASSERT(env.addActiveObject(near_protected));
		UASSERT(env.addActiveObject(alternate_prey));
		UASSERT(env.addActiveObject(alternate_hunter));
		alternate_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *alternate_hunter, 0.25f);
		UASSERTEQ(u16, near_protected->getHP(), 20);
		UASSERTEQ(u16, alternate_prey->getHP(), 17);
		near_protected->markForRemoval();
		alternate_prey->markForRemoval();
		alternate_hunter->markForRemoval();
		const auto policy_file = getTestTempFile();
		{
			std::ofstream out(policy_file);
			out << "core.is_protected = function() return false end\n";
		}
		script->loadMod(policy_file, BUILTIN_MOD_NAME);
		env.getMap().setNode(v3pos_t(1, 0, 0), MapNode(wall_id));
		auto food_blocked = std::make_shared<FmMobSAO>(&env, pos, "test:food_hunter");
		UASSERT(env.addActiveObject(food_blocked));
		food_blocked->rightClick(nullptr);
		stepMobAndDecide(env, *food_blocked, 0.25f);
		UASSERTEQ(float, food_blocked->getHunger(), 40.0f);
		UASSERTEQ(u16, protected_food->getItemStack().count, 1);
		food_blocked->markForRemoval();
		stepMobAndDecide(env, *policy_hunter, 0.25f);
		UASSERTEQ(u16, protected_prey->getHP(), 20);
		env.getMap().setNode(v3pos_t(1, 0, 0), MapNode(plant));
		stepMobAndDecide(env, *policy_hunter, 0.25f);
		UASSERTEQ(u16, protected_prey->getHP(), 17);
		auto food_clear = std::make_shared<FmMobSAO>(&env, pos, "test:food_hunter");
		UASSERT(env.addActiveObject(food_clear));
		food_clear->rightClick(nullptr);
		stepMobAndDecide(env, *food_clear, 0.25f);
		UASSERTEQ(float, food_clear->getHunger(), 60.0f);
		UASSERT(protected_food->isGone());
		food_clear->markForRemoval();
		stepMobAndDecide(env, *policy_hunter, 0.25f);
		UASSERTEQ(u16, protected_prey->getHP(), 17);
		protected_prey->markForRemoval();
		stepMobAndDecide(env, *policy_hunter, 0.25f);
		UASSERT(policy_hunter->getCurrentGoal() != "hunt");
		policy_hunter->markForRemoval();
		// The ray crosses only a thin corner of node (1, 0, 0).
		env.getMap().setNode(v3pos_t(1, 0, 0), MapNode(wall_id));
		env.getMap().setNode(v3pos_t(1, 0, 1), MapNode(CONTENT_AIR));
		auto corner_food =
				env.spawnItemActiveObject("test:meat", v3opos_t(0.81f * BS, 0, 0.8f * BS),
						ItemStack("test:meat", 1, 0, server.idef()));
		auto corner_hunter = std::make_shared<FmMobSAO>(&env, pos, "test:food_hunter");
		UASSERT(corner_food && env.addActiveObject(corner_hunter));
		corner_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *corner_hunter, 0.25f);
		UASSERTEQ(float, corner_hunter->getHunger(), 40.0f);
		UASSERTEQ(u16, corner_food->getItemStack().count, 1);
		corner_hunter->markForRemoval();
		env.getMap().setNode(v3pos_t(1, 0, 0), MapNode(CONTENT_AIR));
		auto corner_clear = std::make_shared<FmMobSAO>(&env, pos, "test:food_hunter");
		UASSERT(env.addActiveObject(corner_clear));
		corner_clear->rightClick(nullptr);
		stepMobAndDecide(env, *corner_clear, 0.25f);
		UASSERTEQ(float, corner_clear->getHunger(), 60.0f);
		UASSERT(corner_food->isGone());
		corner_clear->markForRemoval();
		auto lua_hunter = std::make_shared<FmMobSAO>(&env, pos, "test:lua_hunter");
		UASSERT(env.addActiveObject(lua_hunter));
		lua_hunter->setAcceleration(v3f(0, 0, 0));
		lua_hunter->rightClick(nullptr);
		auto owned = std::make_shared<LuaEntitySAO>(
				&env, oposToV3f(pos), "test:lua_owned", "");
		UASSERT(env.addActiveObject(owned));
		UASSERT(!script->fm_mob_CanHuntLua(lua_hunter->getId(), owned.get(), true));
		stepMobAndDecide(env, *lua_hunter, 0.25f);
		UASSERTEQ(u16, owned->getHP(), 20);
		auto tamed = std::make_shared<LuaEntitySAO>(
				&env, oposToV3f(pos), "test:lua_tamed", "");
		UASSERT(env.addActiveObject(tamed));
		UASSERT(!script->fm_mob_CanHuntLua(lua_hunter->getId(), tamed.get(), true));
		auto wild =
				std::make_shared<LuaEntitySAO>(&env, oposToV3f(pos), "test:lua_wild", "");
		UASSERT(env.addActiveObject(wild));
		UASSERT(script->fm_mob_CanHuntLua(lua_hunter->getId(), wild.get(), true));
		lua_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *lua_hunter, 0.25f);
		UASSERTEQ(u16, wild->getHP(), 17);
		UASSERTEQ(u16, owned->getHP(), 20);
		UASSERTEQ(u16, tamed->getHP(), 20);
		owned->markForRemoval();
		tamed->markForRemoval();
		lua_hunter->markForRemoval();
		wild->markForRemoval();
		auto lua_fleer = std::make_shared<FmMobSAO>(&env, pos, "test:lua_fleer");
		auto lua_threat =
				std::make_shared<LuaEntitySAO>(&env, oposToV3f(pos), "test:lua_wild", "");
		UASSERT(env.addActiveObject(lua_fleer));
		UASSERT(env.addActiveObject(lua_threat));
		lua_fleer->setAcceleration(v3f(0, 0, 0));
		lua_fleer->rightClick(nullptr);
		stepMobAndDecide(env, *lua_fleer, 0.25f);
		UASSERTEQ(std::string, lua_fleer->getCurrentGoal(), "flee");
		lua_fleer->markForRemoval();
		lua_threat->markForRemoval();
		auto rat_fleer = std::make_shared<FmMobSAO>(&env, pos, "test:rat_fleer");
		auto rat_peer = std::make_shared<FmMobSAO>(&env, pos, "test:rat_fleer");
		UASSERT(env.addActiveObject(rat_fleer));
		UASSERT(env.addActiveObject(rat_peer));
		rat_fleer->setAcceleration(v3f(0, 0, 0));
		rat_fleer->rightClick(nullptr);
		stepMobAndDecide(env, *rat_fleer, 0.25f);
		UASSERTEQ(std::string, rat_fleer->getCurrentGoal(), "flee");
		rat_peer->markForRemoval();
		stepMobAndDecide(env, *rat_fleer, 0.25f);
		UASSERTEQ(std::string, rat_fleer->getCurrentGoal(), "flee");
		UASSERT(rat_fleer->getSelectedTarget().empty());
		for (int i = 0; i < 8; ++i)
			stepMobAndDecide(env, *rat_fleer, 0.25f);
		UASSERT(rat_fleer->getCurrentGoal() != "flee");
		rat_fleer->markForRemoval();
		// A wall blocks ordinary sight, but must not hide a rat's nearby threat.
		for (pos_t x = 0; x <= 2; ++x)
			env.getMap().setNode(
					v3pos_t(x, 2, 2), MapNode(x == 1 ? wall_id : CONTENT_AIR));
		const v3opos_t observer_pos(0, 2 * BS, 2 * BS);
		const v3opos_t threat_pos(2 * BS, 2 * BS, 2 * BS);
		auto blind_fleer =
				std::make_shared<FmMobSAO>(&env, observer_pos, "test:rat_fleer");
		auto visible_fleer =
				std::make_shared<FmMobSAO>(&env, observer_pos, "test:visible_fleer");
		auto hidden_prey = std::make_shared<FmMobSAO>(&env, threat_pos, "test:prey");
		UASSERT(env.addActiveObject(blind_fleer));
		UASSERT(env.addActiveObject(hidden_prey));
		blind_fleer->rightClick(nullptr);
		stepMobAndDecide(env, *blind_fleer, 0.25f);
		UASSERTEQ(std::string, blind_fleer->getCurrentGoal(), "flee");
		blind_fleer->markForRemoval();
		UASSERT(env.addActiveObject(visible_fleer));
		visible_fleer->rightClick(nullptr);
		stepMobAndDecide(env, *visible_fleer, 0.25f);
		UASSERT(visible_fleer->getCurrentGoal() != "flee");
		visible_fleer->markForRemoval();
		hidden_prey->markForRemoval();

		FmMobInstanceOverrides prey_identity;
		prey_identity.faction = "deer";
		prey_identity.groups = std::vector<std::string>{"grazer"};
		FmMobInstanceOverrides ally_identity;
		ally_identity.faction = "pack";
		ally_identity.groups = std::vector<std::string>{"grazer"};
		auto faction_prey = std::make_shared<FmMobSAO>(
				&env, pos, "test:prey", false, "", prey_identity);
		auto faction_ally = std::make_shared<FmMobSAO>(
				&env, pos, "test:prey", false, "", ally_identity);
		auto faction_hunter = std::make_shared<FmMobSAO>(&env, pos, "test:group_hunter");
		UASSERT(env.addActiveObject(faction_prey));
		UASSERT(env.addActiveObject(faction_ally));
		UASSERT(env.addActiveObject(faction_hunter));
		faction_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *faction_hunter, 0.25f);
		UASSERTEQ(u16, faction_prey->getHP(), 18);
		UASSERTEQ(u16, faction_ally->getHP(), 20);
		auto group_fleer = std::make_shared<FmMobSAO>(&env, pos, "test:group_fleer");
		UASSERT(env.addActiveObject(group_fleer));
		group_fleer->rightClick(nullptr);
		stepMobAndDecide(env, *group_fleer, 0.25f);
		UASSERTEQ(std::string, group_fleer->getCurrentGoal(), "flee");
		group_fleer->markForRemoval();
		faction_prey->markForRemoval();
		faction_ally->markForRemoval();
		faction_hunter->markForRemoval();

		auto group_prey =
				std::make_shared<LuaEntitySAO>(&env, oposToV3f(pos), "test:lua_wild", "");
		UASSERT(env.addActiveObject(group_prey));
		{
			const auto group_file = getTestTempFile();
			std::ofstream out(group_file);
			out << "core.luaentities[" << group_prey->getId()
				<< "].groups = {wild_prey = 1}\n";
			out.close();
			script->loadMod(group_file, BUILTIN_MOD_NAME);
		}
		auto group_hunter =
				std::make_shared<FmMobSAO>(&env, pos, "test:lua_group_hunter");
		UASSERT(env.addActiveObject(group_hunter));
		UASSERT(script->fm_mob_LuaGroupsMatch(group_prey->getId(), {"wild_prey"}));
		auto lua_group_fleer = std::make_shared<FmMobSAO>(&env, pos, "test:group_fleer");
		UASSERT(env.addActiveObject(lua_group_fleer));
		lua_group_fleer->rightClick(nullptr);
		stepMobAndDecide(env, *lua_group_fleer, 0.25f);
		UASSERTEQ(std::string, lua_group_fleer->getCurrentGoal(), "flee");
		lua_group_fleer->markForRemoval();
		group_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *group_hunter, 0.25f);
		UASSERTEQ(u16, group_prey->getHP(), 17);
		group_prey->markForRemoval();
		group_hunter->markForRemoval();

		RemotePlayer player("mob_target", server.idef());
		auto player_sao = std::make_shared<TestMobPlayer>(&env, &player, 1, true);
		player_sao->setArmorGroups({{"fleshy", 100}});
		auto player_hunter = std::make_shared<FmMobSAO>(&env, pos, "test:player_hunter");
		UASSERT(player_sao->getHP() == 20);
		UASSERT(env.addActiveObject(player_sao) != 0);
		UASSERT(env.addActiveObject(player_hunter));
		player_hunter->setAcceleration(v3f(0, 0, 0));
		const bool old_pvp = g_settings->getBool("enable_pvp");
		g_settings->setBool("enable_pvp", true);
		player_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *player_hunter, 0.25f);
		UASSERTEQ(u16, player_sao->getHP(), 17);
		g_settings->setBool("enable_pvp", false);
		for (unsigned int i = 0; i < 9; ++i)
			stepMobAndDecide(env, *player_hunter, 0.25f);
		UASSERTEQ(u16, player_sao->getHP(), 17);
		g_settings->setBool("enable_pvp", old_pvp);
		// Eligibility rejection remembers the pursuit for the normal short cooldown.
		for (unsigned int i = 0; i < 44; ++i)
			stepMobAndDecide(env, *player_hunter, 0.25f);
		UASSERTEQ(u16, player_sao->getHP(), old_pvp ? 14 : 17);
		player_hunter->markForRemoval();
		// Leave the player attached until normal environment deactivation.

		auto natively_defensive =
				std::make_shared<FmMobSAO>(&env, pos, "test:retaliator");
		auto first_attacker = std::make_shared<FmMobSAO>(&env, pos, "test:prey");
		UASSERT(env.addActiveObject(natively_defensive));
		UASSERT(env.addActiveObject(first_attacker));
		natively_defensive->setAcceleration(v3f(0, 0, 0));
		first_attacker->setAcceleration(v3f(0, 0, 0));
		ToolCapabilities attack;
		attack.full_punch_interval = 1.0f;
		attack.damageGroups["fleshy"] = 1;
		natively_defensive->rightClick(nullptr);
		stepMobAndDecide(env, *natively_defensive, 0.25f);
		UASSERTEQ(u16, first_attacker->getHP(), 20);
		natively_defensive->punch(v3f(0, 0, 0), attack, first_attacker.get(), 1.0f);
		UASSERTEQ(u16, natively_defensive->getHP(), 19);
		stepMobAndDecide(env, *natively_defensive, 0.25f);
		UASSERTEQ(u16, first_attacker->getHP(), 18);
		UASSERTEQ(std::string, natively_defensive->getSelectedTarget(),
				first_attacker->getGUID());

		// A different member of the same species is not a remembered attacker.
		first_attacker->markForRemoval();
		auto second_attacker = std::make_shared<FmMobSAO>(&env, pos, "test:prey");
		UASSERT(env.addActiveObject(second_attacker));
		second_attacker->setAcceleration(v3f(0, 0, 0));
		stepMobAndDecide(env, *natively_defensive, 0.25f);
		UASSERTEQ(u16, second_attacker->getHP(), 20);
		natively_defensive->punch(v3f(0, 0, 0), attack, second_attacker.get(), 1.0f);
		stepMobAndDecide(env, *natively_defensive, 0.25f);
		UASSERTEQ(std::string, natively_defensive->getSelectedTarget(),
				second_attacker->getGUID());
		// Retargeting does not reset the existing bite cooldown.
		for (unsigned int i = 0; i < 7; ++i)
			stepMobAndDecide(env, *natively_defensive, 0.25f);
		UASSERTEQ(u16, second_attacker->getHP(), 18);

		{
			// Holding protection guarantees one bite cannot recur while the TTL expires.
			const auto protection_file = getTestTempFile();
			std::ofstream out(protection_file);
			out << "core.is_protected = function() return true end\n";
			out.close();
			script->loadMod(protection_file, BUILTIN_MOD_NAME);
		}
		for (unsigned int i = 0; i < 14; ++i)
			stepMobAndDecide(env, *natively_defensive, 0.25f);
		UASSERTEQ(u16, second_attacker->getHP(), 18);
		UASSERT(natively_defensive->getSelectedTarget().empty());
		{
			const auto protection_file = getTestTempFile();
			std::ofstream out(protection_file);
			out << "core.is_protected = function() return false end\n";
			out.close();
			script->loadMod(protection_file, BUILTIN_MOD_NAME);
		}
		stepMobAndDecide(env, *natively_defensive, 0.25f);
		UASSERTEQ(u16, second_attacker->getHP(), 18);

		// Explicit prey selectors still cannot make an allied faction hostile.
		FmMobInstanceOverrides retaliation_ally_identity;
		retaliation_ally_identity.faction = "pack";
		auto allied_attacker = std::make_shared<FmMobSAO>(
				&env, pos, "test:prey", false, "", retaliation_ally_identity);
		UASSERT(env.addActiveObject(allied_attacker));
		natively_defensive->punch(v3f(0, 0, 0), attack, allied_attacker.get(), 1.0f);
		stepMobAndDecide(env, *natively_defensive, 0.25f);
		UASSERTEQ(u16, allied_attacker->getHP(), 20);
		UASSERTEQ(u16, second_attacker->getHP(), 18);
		natively_defensive->markForRemoval();
		first_attacker->markForRemoval();
		second_attacker->markForRemoval();
		allied_attacker->markForRemoval();

		// An ally's recent attacker is eligible for defense without an ordinary
		// prey selector, but still uses the checked native hunt path.
		auto defended_ally = std::make_shared<FmMobSAO>(&env, pos, "test:defended_ally");
		auto hostile_attacker = std::make_shared<FmMobSAO>(&env, pos, "test:prey");
		auto ally_defender = std::make_shared<FmMobSAO>(&env, pos, "test:ally_defender");
		UASSERT(env.addActiveObject(defended_ally));
		UASSERT(env.addActiveObject(hostile_attacker));
		UASSERT(env.addActiveObject(ally_defender));
		defended_ally->setAcceleration(v3f(0, 0, 0));
		hostile_attacker->setAcceleration(v3f(0, 0, 0));
		ally_defender->setAcceleration(v3f(0, 0, 0));
		defended_ally->punch(v3f(0, 0, 0), attack, hostile_attacker.get(), 1.0f);
		UASSERTEQ(std::string, defended_ally->getFaction(), "deer");
		UASSERTEQ(std::string, ally_defender->getFaction(), "pack");
		ally_defender->rightClick(nullptr);
		stepMobAndDecide(env, *ally_defender, 0.25f);
		UASSERTEQ(std::string, ally_defender->getSelectedTarget(),
				hostile_attacker->getGUID());
		UASSERTEQ(u16, hostile_attacker->getHP(), 17);
		defended_ally->markForRemoval();
		hostile_attacker->markForRemoval();
		ally_defender->markForRemoval();

		auto player_retaliator =
				std::make_shared<FmMobSAO>(&env, pos, "test:player_retaliator");
		UASSERT(env.addActiveObject(player_retaliator));
		player_retaliator->setAcceleration(v3f(0, 0, 0));
		g_settings->setBool("enable_pvp", true);
		player_retaliator->rightClick(nullptr);
		stepMobAndDecide(env, *player_retaliator, 0.25f);
		UASSERTEQ(u16, player_sao->getHP(), 14);
		player_retaliator->punch(v3f(0, 0, 0), attack, player_sao.get(), 1.0f);
		stepMobAndDecide(env, *player_retaliator, 0.25f);
		UASSERTEQ(u16, player_sao->getHP(), 13);
		g_settings->setBool("enable_pvp", false);
		for (unsigned int i = 0; i < 12; ++i)
			stepMobAndDecide(env, *player_retaliator, 0.25f);
		UASSERTEQ(u16, player_sao->getHP(), 13);
		g_settings->setBool("enable_pvp", old_pvp);
		player_retaliator->markForRemoval();

		// Leave the hunter on an isolated support node, with food beyond its
		// reach and prey beside it. Its first path attempt is budget-deferred.
		for (pos_t x = 0; x <= 6; ++x)
			for (pos_t z = 0; z <= 4; ++z)
				for (pos_t y = 0; y <= 3; ++y)
					env.getMap().setNode(v3pos_t(x, y, z), MapNode(CONTENT_AIR));
		env.getMap().setNode(v3pos_t(2, 0, 2), MapNode(wall_id));
		const v3opos_t blocked_pos(2 * BS, 0.7f * BS, 2 * BS);
		auto blocked_hunter =
				std::make_shared<FmMobSAO>(&env, blocked_pos, "test:blocked_hunter");
		auto available_prey = std::make_shared<FmMobSAO>(&env, blocked_pos, "test:prey");
		UASSERT(env.addActiveObject(blocked_hunter));
		UASSERT(env.addActiveObject(available_prey));
		auto blocked_food = env.spawnItemActiveObject("test:meat",
				blocked_pos + v3opos_t(2 * BS, 0, 0),
				ItemStack("test:meat", 1, 0, server.idef()));
		UASSERT(blocked_food);
		blocked_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *blocked_hunter, 0.01f);
		UASSERTEQ(u16, available_prey->getHP(), 20);
		stepMobAndDecide(env, *blocked_hunter, 0.25f);
		UASSERTEQ(u16, available_prey->getHP(), 20);
		// Reset the per-step path budget without stepping the hunter.
		blocked_hunter->markForRemoval();
		env.step(0.01f);
		// A fresh hunter gets the available search budget and records failure.
		blocked_hunter =
				std::make_shared<FmMobSAO>(&env, blocked_pos, "test:blocked_hunter");
		UASSERT(env.addActiveObject(blocked_hunter));
		blocked_hunter->rightClick(nullptr);
		stepMobAndDecide(env, *blocked_hunter, 0.01f);
		UASSERTEQ(u16, available_prey->getHP(), 20);
		stepMobAndDecide(env, *blocked_hunter, 0.25f);
		UASSERTEQ(u16, available_prey->getHP(), 17);
		UASSERTEQ(float, blocked_hunter->getHunger(), 40.0f);
		UASSERTEQ(u16, blocked_food->getItemStack().count, 1);

		auto memory_mob = std::make_shared<FmMobSAO>(&env, pos, "test:attacker_memory");
		UASSERT(env.addActiveObject(memory_mob));
		RemotePlayer memory_attacker("memory_attacker", server.idef());
		auto memory_attacker_sao =
				std::make_shared<TestMobPlayer>(&env, &memory_attacker, 1, true);
		UASSERT(env.addActiveObject(memory_attacker_sao) != 0);
		ToolCapabilities no_damage_attack;
		no_damage_attack.full_punch_interval = 1.0f;
		no_damage_attack.damageGroups["fleshy"] = 0;
		memory_mob->punch(
				v3f(0, 0, 0), no_damage_attack, memory_attacker_sao.get(), 1.0f);
		UASSERT(memory_mob->hasRecentPlayerAttacker("memory_attacker"));
		std::string memory_data;
		memory_mob->getStaticData(&memory_data);
		auto restored_memory_mob = std::make_shared<FmMobSAO>(
				&env, v3f(0, 0, 0), memory_data, FmMobSAO::StaticDataTag{});
		UASSERT(restored_memory_mob->staticDataIsValid());
		UASSERT(restored_memory_mob->hasRecentPlayerAttacker("memory_attacker"));
		restored_memory_mob->markForRemoval();
		memory_mob->markForRemoval();
		env.deactivateBlocksAndObjects();
	}
};

static TestFmMobHunt g_test_instance;
