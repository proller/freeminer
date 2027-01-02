// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "server/fm_mob_environment.h"
#include "test.h"
#include "emerge.h"
#include "mock_server.h"
#include "nodedef.h"
#include "server/fm_mob_birth_journal.h"
#include "server/fm_mob_reproduction.h"
#include "server/fm_mob_sao.h"
#include "server/luaentity_sao.h"
#include "serverenvironment.h"
#include "servermap.h"
#include "database/database-sqlite3.h"
#include <cmath>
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

size_t countSpecies(ServerEnvironment &env, const std::string &name)
{
	std::vector<ServerActiveObjectPtr> objects;
	env.getMobEnvironment().getAllActiveObjects(objects);
	size_t count = 0;
	for (const auto &object : objects) {
		auto *mob = dynamic_cast<FmMobSAO *>(object.get());
		if (mob && !mob->isGone() && mob->getName() == name)
			++count;
	}
	return count;
}

std::shared_ptr<FmMobSAO> onlyChild(ServerEnvironment &env, const std::string &name,
		const FmMobSAO &first, const FmMobSAO &second)
{
	std::vector<ServerActiveObjectPtr> objects;
	std::shared_ptr<FmMobSAO> result;
	env.getMobEnvironment().getAllActiveObjects(objects);
	for (const auto &object : objects) {
		auto mob = std::dynamic_pointer_cast<FmMobSAO>(object);
		if (!mob || mob->getName() != name || mob->isGone() ||
				mob->getGUID() == first.getGUID() || mob->getGUID() == second.getGUID())
			continue;
		UASSERT(!result);
		result = std::move(mob);
	}
	UASSERT(result);
	return result;
}

}

class TestFmMobReproduction : public TestBase
{
public:
	TestFmMobReproduction() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMobReproduction"; }
	void runTests(IGameDef *gamedef) override
	{
		TEST(testMating);
		TEST(testFoodTransferRestart);
		TEST(testNodeFoodRestart);
		TEST(testBirthRestart);
	}

	void testFoodTransferRestart()
	{
		const auto world_path =
				getTestTempDirectory() + DIR_DELIM "food_transfer_restart";
		UASSERT(fs::CreateDir(world_path));
		MockServer server(world_path);
		{
			std::ofstream world(server.getWorldPath() + DIR_DELIM "world.mt");
			world << "backend = sqlite3\n";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		script->loadBuiltin();
		MetricsBackend metrics;
		EmergeManager emerge(&server, &metrics);
		auto createMap = [&]() {
			auto map = std::make_unique<ServerMap>(
					server.getWorldPath(), &server, &emerge, &metrics);
			UASSERT(map->settings_mgr.makeMapgenParams());
			return map;
		};
		auto createEnvironment = [&]() {
			auto env =
					std::make_unique<ServerEnvironment>(createMap(), &server, &metrics);
			env->loadMeta();
			script->initializeEnvironment(env.get());
			return env;
		};
		const v3bpos_t block_pos_a(2, 0, 2);
		const v3bpos_t block_pos_b(3, 0, 2);
		const v3bpos_t block_pos_c(4, 0, 2);
		const v3f position_a(32 * BS, 0, 32 * BS);
		const v3f position_b(48 * BS, 0, 32 * BS);
		StaticObject prepared_objects[2];
		std::string prepared_journal_data;
		{
			auto env = createEnvironment();
			auto *block_a = env->getMap().emergeBlock(
					v3pos_t(block_pos_a.X, block_pos_a.Y, block_pos_a.Z), true);
			auto *block_b = env->getMap().emergeBlock(
					v3pos_t(block_pos_b.X, block_pos_b.Y, block_pos_b.Z), true);
			UASSERT(block_a);
			UASSERT(block_b);
			block_a->setGenerated(true);
			block_b->setGenerated(true);
			LuaEntitySAO first(env.get(), position_a, "test:food_a", "before-a");
			LuaEntitySAO second(env.get(), position_b, "test:food_b", "before-b");
			prepared_objects[0] = StaticObject(&first, position_a);
			prepared_objects[1] = StaticObject(&second, position_b);
			block_a->m_static_objects.pushStored(prepared_objects[0]);
			block_b->m_static_objects.pushStored(prepared_objects[1]);

			FmMobFoodTransferJournalEntry transfer;
			transfer.transfer_id = 0x4d4f425245535441ULL;
			transfer.blocks = {{block_pos_a, block_pos_b}};
			transfer.object_guids = {{first.getGUID(), second.getGUID()}};
			for (std::size_t i = 0; i < 2; ++i) {
				transfer.object_types[i] = prepared_objects[i].type;
				transfer.positions[i] = v3fToOpos(prepared_objects[i].pos);
				transfer.static_data[i] = prepared_objects[i].data;
			}
			FmMobBirthJournal journal;
			journal.food_transfers.push_back(transfer);
			UASSERT(fm_mob_birth_journal::encode(journal, &prepared_journal_data) ==
					FmMobBirthJournalResult::Ok);
			UASSERT(block_a->setStoredStaticData(prepared_journal_data));
			UASSERT(block_b->setStoredStaticData(prepared_journal_data));
			UASSERT(env->getMap().saveBlock(block_a));
			UASSERT(env->getMap().saveBlock(block_b));

			// Simulate participant changes after the durable prepare checkpoint and
			// the server stopping before its finish checkpoint.
			first.setPos(position_a + v3f(2 * BS, 0, 0));
			second.setPos(position_b + v3f(2 * BS, 0, 0));
			block_a->m_static_objects.clearStored();
			block_b->m_static_objects.clearStored();
			block_a->m_static_objects.pushStored(
					StaticObject(&first, first.getBasePosition()));
			block_b->m_static_objects.pushStored(
					StaticObject(&second, second.getBasePosition()));
			UASSERT(env->getMap().saveBlock(block_a));
			UASSERT(env->getMap().saveBlock(block_b));
			env->deactivateBlocksAndObjects();
		}

		{
			auto env = createEnvironment();
			auto *block_a = env->getMap().emergeBlock(
					v3pos_t(block_pos_a.X, block_pos_a.Y, block_pos_a.Z), false);
			auto *block_b = env->getMap().emergeBlock(
					v3pos_t(block_pos_b.X, block_pos_b.Y, block_pos_b.Z), false);
			UASSERT(block_a);
			UASSERT(block_b);
			UASSERTEQ(std::string, block_a->getStoredStaticData(), prepared_journal_data);
			UASSERTEQ(std::string, block_b->getStoredStaticData(), prepared_journal_data);
			auto *block_c = env->getMap().emergeBlock(
					v3pos_t(block_pos_c.X, block_pos_c.Y, block_pos_c.Z), true);
			UASSERT(block_c);
			block_c->setGenerated(true);
			const std::string database_path =
					server.getWorldPath() + DIR_DELIM "map.sqlite";
			auto execute_sql = [&](const char *sql) {
				sqlite3 *database = nullptr;
				UASSERTEQ(int, sqlite3_open(database_path.c_str(), &database), SQLITE_OK);
				char *error = nullptr;
				const int result = sqlite3_exec(database, sql, nullptr, nullptr, &error);
				if (error)
					sqlite3_free(error);
				sqlite3_close(database);
				return result == SQLITE_OK;
			};
			UASSERT(execute_sql(
					"CREATE TRIGGER fail_mob_participant BEFORE INSERT ON blocks "
					"WHEN NEW.x=3 AND NEW.y=0 AND NEW.z=2 BEGIN "
					"SELECT RAISE(FAIL, 'injected mob participant write failure'); END"));
			UASSERT(!env->getMobEnvironment().replayMobFoodTransfers(block_a));
			const auto &restored_a = block_a->m_static_objects.getAllStored();
			const auto &restored_b = block_b->m_static_objects.getAllStored();
			UASSERTEQ(std::size_t, restored_a.size(), 1);
			UASSERTEQ(std::size_t, restored_b.size(), 1);
			UASSERTEQ(v3f, restored_a[0].pos, prepared_objects[0].pos);
			UASSERTEQ(v3f, restored_b[0].pos, prepared_objects[1].pos);
			// The first participant reached SQLite, while the injected trigger
			// rejected the second. The failed prepared statement must be reusable.
			UASSERT(execute_sql("DROP TRIGGER fail_mob_participant"));
			UASSERT(env->getMap().saveBlock(block_c));
			block_b->resetModified();
			env->deactivateBlocksAndObjects();
		}
		{
			auto env = createEnvironment();
			auto *block_a = env->getMap().emergeBlock(
					v3pos_t(block_pos_a.X, block_pos_a.Y, block_pos_a.Z), false);
			auto *block_b = env->getMap().emergeBlock(
					v3pos_t(block_pos_b.X, block_pos_b.Y, block_pos_b.Z), false);
			UASSERT(block_a);
			UASSERT(block_b);
			UASSERT(env->getMobEnvironment().replayMobFoodTransfers(block_a));
			const auto &restored_a = block_a->m_static_objects.getAllStored();
			const auto &restored_b = block_b->m_static_objects.getAllStored();
			UASSERTEQ(std::size_t, restored_a.size(), 1);
			UASSERTEQ(std::size_t, restored_b.size(), 1);
			UASSERTEQ(std::uint8_t, restored_a[0].type, prepared_objects[0].type);
			UASSERTEQ(v3f, restored_a[0].pos, prepared_objects[0].pos);
			UASSERTEQ(std::string, restored_a[0].data, prepared_objects[0].data);
			UASSERTEQ(std::uint8_t, restored_b[0].type, prepared_objects[1].type);
			UASSERTEQ(v3f, restored_b[0].pos, prepared_objects[1].pos);
			UASSERTEQ(std::string, restored_b[0].data, prepared_objects[1].data);
			FmMobBirthJournal recovered;
			UASSERT(fm_mob_birth_journal::decode(
					block_a->getStoredStaticData(), &recovered));
			UASSERT(recovered.food_transfers.empty());
			UASSERT(fm_mob_birth_journal::decode(
					block_b->getStoredStaticData(), &recovered));
			UASSERT(recovered.food_transfers.empty());
			env->deactivateBlocksAndObjects();
		}

		// Reopen storage once more to verify that both the rollback snapshots and
		// journal cleanup survived the replay environment's shutdown.
		auto map = createMap();
		auto *block_a = map->emergeBlock(
				v3pos_t(block_pos_a.X, block_pos_a.Y, block_pos_a.Z), false);
		auto *block_b = map->emergeBlock(
				v3pos_t(block_pos_b.X, block_pos_b.Y, block_pos_b.Z), false);
		UASSERT(block_a);
		UASSERT(block_b);
		FmMobBirthJournal recovered;
		UASSERT(fm_mob_birth_journal::decode(block_a->getStoredStaticData(), &recovered));
		UASSERT(recovered.food_transfers.empty());
		UASSERT(fm_mob_birth_journal::decode(block_b->getStoredStaticData(), &recovered));
		UASSERT(recovered.food_transfers.empty());
		const auto &restored_a = block_a->m_static_objects.getAllStored();
		const auto &restored_b = block_b->m_static_objects.getAllStored();
		UASSERTEQ(std::size_t, restored_a.size(), 1);
		UASSERTEQ(std::size_t, restored_b.size(), 1);
		UASSERTEQ(std::uint8_t, restored_a[0].type, prepared_objects[0].type);
		UASSERTEQ(v3f, restored_a[0].pos, prepared_objects[0].pos);
		UASSERTEQ(std::string, restored_a[0].data, prepared_objects[0].data);
		UASSERTEQ(std::uint8_t, restored_b[0].type, prepared_objects[1].type);
		UASSERTEQ(v3f, restored_b[0].pos, prepared_objects[1].pos);
		UASSERTEQ(std::string, restored_b[0].data, prepared_objects[1].data);
	}

	void testNodeFoodRestart()
	{
		const auto world_path = getTestTempDirectory() + DIR_DELIM "node_food_restart";
		UASSERT(fs::CreateDir(world_path));
		MockServer server(world_path);
		const auto mod_file = getTestTempFile();
		{
			std::ofstream out(mod_file);
			out << R"(
core.register_craftitem(":test:node_food", {description = "Node food"})
core.register_node(":test:food_plant", {description = "Food plant", walkable = false})
core.register_node(":test:food_stubble", {description = "Food stubble", walkable = false})
core.register_native_mob("test:node_food_mob", {
    initial_properties = {hp_max = 10, physical = false, static_save = true},
    hunger_max = 100, hunger_initial = 30, hunger_drain = 0,
    food_items = {"test:node_food"}, food_hunger = 20,
})
core.validate_native_mob_definitions()
)";
			std::ofstream world(server.getWorldPath() + DIR_DELIM "world.mt");
			world << "backend = sqlite3\n";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		script->loadBuiltin();
		script->loadMod(mod_file, BUILTIN_MOD_NAME);
		MetricsBackend metrics;
		EmergeManager emerge(&server, &metrics);
		auto createMap = [&]() {
			auto map = std::make_unique<ServerMap>(
					server.getWorldPath(), &server, &emerge, &metrics);
			UASSERT(map->settings_mgr.makeMapgenParams());
			return map;
		};
		auto createEnvironment = [&]() {
			auto env =
					std::make_unique<ServerEnvironment>(createMap(), &server, &metrics);
			env->loadMeta();
			script->initializeEnvironment(env.get());
			return env;
		};
		auto *ndef = const_cast<NodeDefManager *>(server.ndef());
		const v3bpos_t node_block_pos(3, 0, 2);
		const v3bpos_t mob_block_pos(2, 0, 2);
		const v3pos_t node_pos(48, 1, 32);
		const v3opos_t mob_pos(32 * BS, 0, 32 * BS);
		std::string before_mob_data;
		std::string prepared_journal_data;
		{
			auto env = createEnvironment();
			auto *node_block = env->getMap().emergeBlock(
					v3pos_t(node_block_pos.X, node_block_pos.Y, node_block_pos.Z), true);
			auto *mob_block = env->getMap().emergeBlock(
					v3pos_t(mob_block_pos.X, mob_block_pos.Y, mob_block_pos.Z), true);
			UASSERT(node_block && mob_block);
			node_block->setGenerated(true);
			mob_block->setGenerated(true);
			const MapNode plant(ndef->getId("test:food_plant"));
			const MapNode stubble(ndef->getId("test:food_stubble"));
			UASSERT(plant.getContent() != CONTENT_IGNORE);
			UASSERT(stubble.getContent() != CONTENT_IGNORE);
			env->getMap().setNode(node_pos, plant);
			auto mob =
					std::make_shared<FmMobSAO>(env.get(), mob_pos, "test:node_food_mob");
			UASSERT(env->addActiveObject(mob));
			mob->m_static_exists = true;
			mob->m_static_block =
					v3s16(mob_block_pos.X, mob_block_pos.Y, mob_block_pos.Z);
			env->getMobEnvironment().syncActiveObjectStaticState(mob.get());
			mob->getStaticData(&before_mob_data);
			UASSERT(!before_mob_data.empty());
			FmMobNodeFoodJournalEntry entry;
			entry.transaction_id = 0x4d4f424e4f444531ULL;
			entry.blocks = {{node_block_pos, mob_block_pos}};
			entry.node_position = node_pos;
			entry.node_content = plant.getContent();
			entry.node_param1 = plant.param1;
			entry.node_param2 = plant.param2;
			entry.mob_type = mob->getType();
			entry.mob_position = mob_pos;
			entry.mob_guid = mob->getGUID();
			entry.mob_static_data = before_mob_data;
			FmMobBirthJournal journal;
			journal.node_food.push_back(entry);
			UASSERT(fm_mob_birth_journal::encode(journal, &prepared_journal_data) ==
					FmMobBirthJournalResult::Ok);
			UASSERT(node_block->setStoredStaticData(prepared_journal_data));
			UASSERT(mob_block->setStoredStaticData(prepared_journal_data));
			UASSERT(env->getMap().saveBlock(node_block));
			UASSERT(env->getMap().saveBlock(mob_block));

			// Simulate a completed bite whose final checkpoints reached storage,
			// while both copies of the prepared journal remained uncleared.
			env->getMap().setNode(node_pos, stubble);
			UASSERT(mob->feedFoodItemOnce(
					ItemStack("test:node_food", 1, 0, server.idef()), "node-bite-test"));
			UASSERT(mob->getHunger() > 30.0f);
			UASSERT(env->getMap().saveBlock(node_block));
			env->deactivateBlocksAndObjects();
		}
		{
			auto env = createEnvironment();
			auto *node_block = env->getMap().emergeBlock(
					v3pos_t(node_block_pos.X, node_block_pos.Y, node_block_pos.Z), false);
			auto *mob_block = env->getMap().emergeBlock(
					v3pos_t(mob_block_pos.X, mob_block_pos.Y, mob_block_pos.Z), false);
			UASSERT(node_block && mob_block);
			UASSERTEQ(content_t, env->getMap().getNodeTry(node_pos).getContent(),
					ndef->getId("test:food_stubble"));
			const std::string database_path =
					server.getWorldPath() + DIR_DELIM "map.sqlite";
			auto execute_sql = [&](const char *sql) {
				sqlite3 *database = nullptr;
				UASSERTEQ(int, sqlite3_open(database_path.c_str(), &database), SQLITE_OK);
				char *error = nullptr;
				const int result = sqlite3_exec(database, sql, nullptr, nullptr, &error);
				if (error)
					sqlite3_free(error);
				sqlite3_close(database);
				return result == SQLITE_OK;
			};
			UASSERT(execute_sql(
					"CREATE TRIGGER fail_node_food_mob BEFORE INSERT ON blocks "
					"WHEN NEW.x=2 AND NEW.y=0 AND NEW.z=2 BEGIN "
					"SELECT RAISE(FAIL, 'injected node food participant write failure'); END"));
			UASSERT(!env->getMobEnvironment().replayMobFoodTransfers(node_block));
			UASSERTEQ(content_t, env->getMap().getNodeTry(node_pos).getContent(),
					ndef->getId("test:food_plant"));
			FmMobBirthJournal pending;
			UASSERT(fm_mob_birth_journal::decode(
					node_block->getStoredStaticData(), &pending));
			UASSERTEQ(std::size_t, pending.node_food.size(), 1);
			// Simulate environment loss before retry: the injected backend failure
			// and prepared intent must survive into a fresh server environment.
			env.reset();
		}
		{
			auto env = createEnvironment();
			auto *node_block = env->getMap().emergeBlock(
					v3pos_t(node_block_pos.X, node_block_pos.Y, node_block_pos.Z), false);
			auto *mob_block = env->getMap().emergeBlock(
					v3pos_t(mob_block_pos.X, mob_block_pos.Y, mob_block_pos.Z), false);
			UASSERT(node_block && mob_block);
			UASSERTEQ(content_t, env->getMap().getNodeTry(node_pos).getContent(),
					ndef->getId("test:food_plant"));
			FmMobBirthJournal pending;
			UASSERT(fm_mob_birth_journal::decode(
					node_block->getStoredStaticData(), &pending));
			UASSERTEQ(std::size_t, pending.node_food.size(), 1);
			const std::string database_path =
					server.getWorldPath() + DIR_DELIM "map.sqlite";
			auto execute_sql = [&](const char *sql) {
				sqlite3 *database = nullptr;
				UASSERTEQ(int, sqlite3_open(database_path.c_str(), &database), SQLITE_OK);
				char *error = nullptr;
				const int result = sqlite3_exec(database, sql, nullptr, nullptr, &error);
				if (error)
					sqlite3_free(error);
				sqlite3_close(database);
				return result == SQLITE_OK;
			};
			UASSERT(!env->getMobEnvironment().replayMobFoodTransfers(node_block));
			UASSERTEQ(content_t, env->getMap().getNodeTry(node_pos).getContent(),
					ndef->getId("test:food_plant"));
			UASSERT(execute_sql("DROP TRIGGER fail_node_food_mob"));
			UASSERT(env->getMobEnvironment().replayMobFoodTransfers(node_block));
			UASSERTEQ(content_t, env->getMap().getNodeTry(node_pos).getContent(),
					ndef->getId("test:food_plant"));
			const auto &stored = mob_block->m_static_objects.getAllStored();
			const auto restored_count = std::count_if(
					stored.begin(), stored.end(), [&](const StaticObject &object) {
						return object.data == before_mob_data;
					});
			UASSERTEQ(std::size_t, restored_count, 1);
			FmMobBirthJournal recovered;
			UASSERT(fm_mob_birth_journal::decode(
					node_block->getStoredStaticData(), &recovered));
			UASSERT(recovered.node_food.empty());
			UASSERT(fm_mob_birth_journal::decode(
					mob_block->getStoredStaticData(), &recovered));
			UASSERT(recovered.node_food.empty());
			env->deactivateBlocksAndObjects();
		}
		auto map = createMap();
		auto *node_block = map->emergeBlock(
				v3pos_t(node_block_pos.X, node_block_pos.Y, node_block_pos.Z), false);
		auto *mob_block = map->emergeBlock(
				v3pos_t(mob_block_pos.X, mob_block_pos.Y, mob_block_pos.Z), false);
		UASSERT(node_block && mob_block);
		UASSERTEQ(content_t, map->getNodeTry(node_pos).getContent(),
				ndef->getId("test:food_plant"));
		const auto &stored = mob_block->m_static_objects.getAllStored();
		const auto restored_count = std::count_if(
				stored.begin(), stored.end(), [&](const StaticObject &object) {
					return object.data == before_mob_data;
				});
		UASSERTEQ(std::size_t, restored_count, 1);
		FmMobBirthJournal recovered;
		UASSERT(fm_mob_birth_journal::decode(
				node_block->getStoredStaticData(), &recovered));
		UASSERT(recovered.node_food.empty());
		UASSERT(fm_mob_birth_journal::decode(
				mob_block->getStoredStaticData(), &recovered));
		UASSERT(recovered.node_food.empty());
	}

	void testBirthRestart()
	{
		const auto world_path = getTestTempDirectory() + DIR_DELIM "birth_restart";
		UASSERT(fs::CreateDir(world_path));
		MockServer server(world_path);
		const auto mod_file = getTestTempFile();
		{
			std::ofstream out(mod_file);
			out << R"(
core.register_native_mob("test:journal_breeder", {
    initial_properties = {hp_max = 20, physical = false, static_save = true},
    hunger_max = 100, hunger_initial = 100, hunger_drain = 0,
    reproduction = {enabled = true, radius = 8, reach = 2, satiety = 80, cost = 20},
})
core.validate_native_mob_definitions()
)";
			std::ofstream world(server.getWorldPath() + DIR_DELIM "world.mt");
			world << "backend = sqlite3\n";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		script->loadBuiltin();
		script->loadMod(mod_file, BUILTIN_MOD_NAME);
		MetricsBackend metrics;
		EmergeManager emerge(&server, &metrics);
		auto createMap = [&]() {
			auto map = std::make_unique<ServerMap>(
					server.getWorldPath(), &server, &emerge, &metrics);
			UASSERT(map->settings_mgr.makeMapgenParams());
			return map;
		};
		auto createEnvironment = [&]() {
			auto env =
					std::make_unique<ServerEnvironment>(createMap(), &server, &metrics);
			env->loadMeta();
			script->initializeEnvironment(env.get());
			return env;
		};
		const v3bpos_t first_block_pos(2, 0, 2);
		const v3bpos_t second_block_pos(3, 0, 2);
		const v3opos_t first_pos(47 * BS, 0, 32 * BS);
		const v3opos_t second_pos(48 * BS, 0, 32 * BS);
		const std::uint64_t birth_id = 0x4d4f424249525448ULL;
		std::array<std::string, 2> parent_guids;
		std::string child_guid;
		{
			auto env = createEnvironment();
			auto *first_block = env->getMap().emergeBlock(
					v3pos_t(first_block_pos.X, first_block_pos.Y, first_block_pos.Z),
					true);
			auto *second_block = env->getMap().emergeBlock(
					v3pos_t(second_block_pos.X, second_block_pos.Y, second_block_pos.Z),
					true);
			UASSERT(first_block && second_block);
			first_block->setGenerated(true);
			second_block->setGenerated(true);
			auto makePersistent = [&](const std::shared_ptr<FmMobSAO> &mob,
										  MapBlock *owner) {
				UASSERT(env->addActiveObject(mob));
				mob->m_static_exists = true;
				mob->m_static_block =
						v3s16(owner->getPos().X, owner->getPos().Y, owner->getPos().Z);
				env->getMobEnvironment().syncActiveObjectStaticState(mob.get());
			};
			auto first = std::make_shared<FmMobSAO>(
					env.get(), first_pos, "test:journal_breeder");
			auto second = std::make_shared<FmMobSAO>(
					env.get(), second_pos, "test:journal_breeder");
			makePersistent(first, first_block);
			makePersistent(second, second_block);
			FmMobSAO *parents[2] = {first.get(), second.get()};
			parent_guids = {first->getGUID(), second->getGUID()};
			auto child = std::make_shared<FmMobSAO>(env.get(), first_pos,
					"test:journal_breeder", false, "", FmMobInstanceOverrides{},
					std::shared_ptr<const fm_mob_brain::Model>{}, birth_id, FmMobGenome{},
					parent_guids);
			makePersistent(child, first_block);
			child_guid = child->getGUID();
			for (auto *parent : parents) {
				parent->deferBirth(birth_id, first_block_pos);
				env->getMobEnvironment().syncActiveObjectStaticState(parent);
			}
			FmMobBirthJournalEntry entry;
			entry.birth_id = birth_id;
			entry.phase = FmMobBirthJournalEntry::Phase::Prepared;
			entry.species = "test:journal_breeder";
			entry.parent_guids = parent_guids;
			entry.parent_blocks = {{first_block_pos, second_block_pos}};
			entry.parent_birth_counts = {{0, 0}};
			entry.definition_hash = fm_mob_birth_definition_hash(*first, *second);
			entry.child_block = first_block_pos;
			entry.child_position = first_pos;
			entry.child_guid = child_guid;
			child->getStaticData(&entry.child_static_data);
			FmMobBirthJournal journal;
			journal.entries.push_back(entry);
			std::string encoded;
			UASSERT(fm_mob_birth_journal::encode(journal, &encoded) ==
					FmMobBirthJournalResult::Ok);
			UASSERT(first_block->setStoredStaticData(encoded));
			UASSERT(env->getMap().saveBlock(second_block));
			UASSERT(env->getMap().saveBlock(first_block));
			env->deactivateBlocksAndObjects();
		}
		{
			auto env = createEnvironment();
			auto *first_block = env->getMap().emergeBlock(
					v3pos_t(first_block_pos.X, first_block_pos.Y, first_block_pos.Z),
					false);
			auto *second_block = env->getMap().emergeBlock(
					v3pos_t(second_block_pos.X, second_block_pos.Y, second_block_pos.Z),
					false);
			UASSERT(first_block && second_block);
			auto restoreMobBlock = [&](MapBlock *block) {
				const auto stored_objects = block->m_static_objects.getAllStored();
				block->m_static_objects.clearStored();
				for (const StaticObject &stored : stored_objects) {
					if (stored.type != ACTIVEOBJECT_TYPE_FM_MOB) {
						block->m_static_objects.pushStored(stored);
						continue;
					}
					auto mob = std::make_shared<FmMobSAO>(env.get(), stored.pos,
							stored.data, FmMobSAO::StaticDataTag{});
					UASSERT(mob->staticDataIsValid());
					UASSERT(env->addActiveObject(mob));
					mob->m_static_exists = true;
					mob->m_static_block = v3s16(
							block->getPos().X, block->getPos().Y, block->getPos().Z);
					env->getMobEnvironment().syncActiveObjectStaticState(mob.get());
				}
			};
			restoreMobBlock(first_block);
			restoreMobBlock(second_block);
			const std::string database_path =
					server.getWorldPath() + DIR_DELIM "map.sqlite";
			auto execute_sql = [&](const char *sql) {
				sqlite3 *database = nullptr;
				UASSERTEQ(int, sqlite3_open(database_path.c_str(), &database), SQLITE_OK);
				char *error = nullptr;
				const int result = sqlite3_exec(database, sql, nullptr, nullptr, &error);
				if (error)
					sqlite3_free(error);
				sqlite3_close(database);
				return result == SQLITE_OK;
			};
			UASSERT(execute_sql(
					"CREATE TRIGGER fail_birth_parent BEFORE INSERT ON blocks "
					"WHEN NEW.x=3 AND NEW.y=0 AND NEW.z=2 BEGIN "
					"SELECT RAISE(FAIL, 'injected birth participant write failure'); END"));
			env->getMobEnvironment().replayMobBirths(first_block);
			FmMobBirthJournal pending;
			UASSERT(fm_mob_birth_journal::decode(
					first_block->getStoredStaticData(), &pending));
			UASSERTEQ(std::size_t, pending.entries.size(), 1);
			UASSERT(execute_sql("DROP TRIGGER fail_birth_parent"));
			env->getMobEnvironment().replayMobBirths(first_block);
			UASSERT(fm_mob_birth_journal::decode(
					first_block->getStoredStaticData(), &pending));
			UASSERT(pending.entries.empty());
			std::vector<ServerActiveObjectPtr> objects;
			env->getMobEnvironment().getAllActiveObjects(objects);
			std::size_t child_count = 0;
			std::size_t parent_count = 0;
			for (const auto &object : objects) {
				auto *mob = dynamic_cast<FmMobSAO *>(object.get());
				if (!mob || mob->isGone())
					continue;
				if (mob->getGUID() == child_guid)
					++child_count;
				if (mob->getGUID() == parent_guids[0] ||
						mob->getGUID() == parent_guids[1]) {
					++parent_count;
					UASSERTEQ(u32, mob->getBirthCount(), 1);
					UASSERTEQ(float, mob->getHunger(), 80.0f);
					UASSERTEQ(std::uint64_t, mob->getDeferredBirthId(), 0);
				}
			}
			UASSERTEQ(std::size_t, child_count, 1);
			UASSERTEQ(std::size_t, parent_count, 2);
			env->deactivateBlocksAndObjects();
		}
		auto env = createEnvironment();
		auto *first_block = env->getMap().emergeBlock(
				v3pos_t(first_block_pos.X, first_block_pos.Y, first_block_pos.Z), false);
		auto *second_block = env->getMap().emergeBlock(
				v3pos_t(second_block_pos.X, second_block_pos.Y, second_block_pos.Z),
				false);
		UASSERT(first_block && second_block);
		FmMobBirthJournal recovered;
		UASSERT(fm_mob_birth_journal::decode(
				first_block->getStoredStaticData(), &recovered));
		UASSERT(recovered.entries.empty());
		std::size_t persisted_parent_count = 0;
		std::size_t persisted_child_count = 0;
		for (MapBlock *block : {first_block, second_block}) {
			for (const StaticObject &stored : block->m_static_objects.getAllStored()) {
				if (stored.type != ACTIVEOBJECT_TYPE_FM_MOB)
					continue;
				auto mob = std::make_shared<FmMobSAO>(
						env.get(), stored.pos, stored.data, FmMobSAO::StaticDataTag{});
				UASSERT(mob->staticDataIsValid());
				UASSERT(env->addActiveObject(mob));
				if (mob->getGUID() == parent_guids[0] ||
						mob->getGUID() == parent_guids[1]) {
					++persisted_parent_count;
					UASSERTEQ(u32, mob->getBirthCount(), 1);
					UASSERTEQ(float, mob->getHunger(), 80.0f);
					UASSERTEQ(std::uint64_t, mob->getDeferredBirthId(), 0);
				} else if (mob->getGUID() == child_guid) {
					++persisted_child_count;
					UASSERTEQ(std::uint64_t, mob->getBirthIdentity(), birth_id);
				}
			}
		}
		UASSERTEQ(std::size_t, persisted_parent_count, 2);
		UASSERTEQ(std::size_t, persisted_child_count, 1);
		env->deactivateBlocksAndObjects();
	}

	void testMating()
	{
		const auto world_path = getTestTempDirectory() + DIR_DELIM "mating";
		UASSERT(fs::CreateDir(world_path));
		MockServer server(world_path);
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"(
core.register_craftitem(":test:breed_food", {description = "Breed food"})
core.register_node(":test:breed_wall", {description = "Breeding test wall", walkable = true})
breed_policy_denied = false
breed_policy_calls = 0
birth_area_protected = false
local function definition(name, options)
    options = options or {}
    local properties = options.physical and {
        hp_max = 20, physical = true, static_save = true, collide_with_objects = true,
        collisionbox = {-0.4, -0.01, -0.4, 0.4, 1.0, 0.4},
    } or {hp_max = 20, physical = false, static_save = true}
    core.register_native_mob(name, {
        initial_properties = properties,
        hunger_max = 100, hunger_initial = 100, hunger_drain = 0,
        food_items = {"test:breed_food"}, food_hunger = 20, food_radius = 0,
        growth_seconds = options.growth or 0,
        growth_initial_scale = options.growth and 0.5 or 1,
        genome = options.genome,
        reproduction = {
            enabled = true, radius = 8, reach = 1.5,
            satiety = 85, cost = 20, cooldown = 12, child_level = 1,
        },
        spawn_min_level = 1, spawn_max_level = 6,
        spawn_max_population = options.cap or 0,
        spawn_max_per_block = options.cap or 0,
    })
end
core.is_protected = function() return birth_area_protected == true end
definition("test:breeder", {
    growth = 1,
    genome = {size = {
        minimum = -100, maximum = 100, founder_minimum = -50, founder_maximum = 50,
        mutation_chance = 25, mutation_step_minimum = 1, mutation_step_maximum = 3,
    }},
})
core.registered_native_mobs["test:breeder"].can_breed = function(self, object)
    breed_policy_calls = breed_policy_calls + 1
    return not breed_policy_denied
end
definition("test:capped", {cap = 3})
definition("test:cage", {physical = true})
core.validate_native_mob_definitions()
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
		// A duplicate second participant must not mutate the first participant's
		// stored snapshot, even when both belong to the same mapblock.
		auto *replay_block = env.getMap().emergeBlock(v3pos_t(2, 0, 0), true);
		UASSERT(replay_block);
		const v3f replay_pos_a(32 * BS, 0, 0), replay_pos_b(33 * BS, 0, 0);
		LuaEntitySAO replay_a(&env, replay_pos_a, "test:replay_a", "old-a");
		LuaEntitySAO replay_b(&env, replay_pos_b, "test:replay_b", "old-b");
		StaticObject saved_a(&replay_a, replay_pos_a);
		StaticObject saved_b(&replay_b, replay_pos_b);
		replay_block->m_static_objects.pushStored(saved_a);
		replay_block->m_static_objects.pushStored(saved_b);
		replay_block->m_static_objects.pushStored(saved_b);
		FmMobFoodTransferJournalEntry transfer;
		transfer.transfer_id = 1;
		transfer.blocks = {{v3bpos_t(2, 0, 0), v3bpos_t(2, 0, 0)}};
		transfer.object_guids = {{replay_a.getGUID(), replay_b.getGUID()}};
		transfer.object_types = {{0, 0}};
		transfer.positions = {{v3fToOpos(replay_pos_a), v3fToOpos(replay_pos_b)}};
		FmMobBirthJournal replay_journal;
		replay_journal.food_transfers.push_back(transfer);
		std::string replay_data;
		UASSERT(fm_mob_birth_journal::encode(replay_journal, &replay_data) ==
				FmMobBirthJournalResult::Ok);
		UASSERT(replay_block->setStoredStaticData(replay_data));
		UASSERT(!env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		const auto &unchanged = replay_block->m_static_objects.getAllStored();
		UASSERTEQ(size_t, unchanged.size(), 3);
		UASSERTEQ(std::string, unchanged[0].data, saved_a.data);
		UASSERTEQ(std::string, unchanged[1].data, saved_b.data);
		UASSERTEQ(std::string, unchanged[2].data, saved_b.data);
		replay_block->m_static_objects.clearStored();
		replay_block->m_static_objects.pushStored(saved_a);
		replay_block->m_static_objects.pushStored(saved_b);
		UASSERT(env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		UASSERTEQ(size_t, replay_block->m_static_objects.getStoredSize(), 0);
		auto *other_block = env.getMap().emergeBlock(v3pos_t(3, 0, 0), true);
		UASSERT(other_block);
		const v3f other_pos(48 * BS, 0, 0);
		LuaEntitySAO other(&env, other_pos, "test:replay_other", "old-other");
		StaticObject saved_other(&other, other_pos);
		replay_block->m_static_objects.pushStored(saved_a);
		other_block->m_static_objects.pushStored(saved_other);
		transfer.transfer_id = 2;
		transfer.blocks[1] = v3bpos_t(3, 0, 0);
		transfer.object_guids[1] = other.getGUID();
		transfer.positions[1] = v3fToOpos(other_pos);
		replay_journal.food_transfers = {transfer};
		UASSERT(fm_mob_birth_journal::encode(replay_journal, &replay_data) ==
				FmMobBirthJournalResult::Ok);
		UASSERT(replay_block->setStoredStaticData(replay_data));
		auto conflicting = transfer;
		conflicting.object_guids[1] = "different-object";
		FmMobBirthJournal other_journal;
		other_journal.food_transfers.push_back(conflicting);
		std::string conflict_data;
		UASSERT(fm_mob_birth_journal::encode(other_journal, &conflict_data) ==
				FmMobBirthJournalResult::Ok);
		UASSERT(other_block->setStoredStaticData(conflict_data));
		UASSERT(!env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		UASSERTEQ(size_t, replay_block->m_static_objects.getStoredSize(), 1);
		UASSERTEQ(size_t, other_block->m_static_objects.getStoredSize(), 1);
		// A different unresolved transfer involving the same object is also
		// ambiguous: replay order must not overwrite one transfer with another.
		conflicting = transfer;
		conflicting.transfer_id = 99;
		other_journal.food_transfers = {conflicting};
		UASSERT(fm_mob_birth_journal::encode(other_journal, &conflict_data) ==
				FmMobBirthJournalResult::Ok);
		UASSERT(other_block->setStoredStaticData(conflict_data));
		UASSERT(!env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		UASSERTEQ(size_t, replay_block->m_static_objects.getStoredSize(), 1);
		UASSERTEQ(size_t, other_block->m_static_objects.getStoredSize(), 1);
		UASSERT(other_block->setStoredStaticData(replay_data));
		UASSERT(env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		UASSERTEQ(size_t, replay_block->m_static_objects.getStoredSize(), 0);
		UASSERTEQ(size_t, other_block->m_static_objects.getStoredSize(), 0);
		// A journal saved on only one participant block must reconstruct missing
		// post-transfer snapshots and remain idempotent on a second replay.
		transfer.transfer_id = 3;
		transfer.object_types = {{saved_a.type, saved_other.type}};
		transfer.static_data = {{saved_a.data, saved_other.data}};
		replay_journal.food_transfers = {transfer};
		UASSERT(fm_mob_birth_journal::encode(replay_journal, &replay_data) ==
				FmMobBirthJournalResult::Ok);
		UASSERT(replay_block->setStoredStaticData(replay_data));
		UASSERT(env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		UASSERTEQ(size_t, replay_block->m_static_objects.getStoredSize(), 1);
		UASSERTEQ(size_t, other_block->m_static_objects.getStoredSize(), 1);
		UASSERTEQ(std::string, replay_block->m_static_objects.getAllStored()[0].data,
				saved_a.data);
		UASSERTEQ(std::string, other_block->m_static_objects.getAllStored()[0].data,
				saved_other.data);
		UASSERT(env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		UASSERTEQ(size_t, replay_block->m_static_objects.getStoredSize(), 1);
		UASSERTEQ(size_t, other_block->m_static_objects.getStoredSize(), 1);
		// A missing participant block defers replay without modifying the loaded
		// participant or clearing its journal. Retry after the block is loaded.
		replay_block->m_static_objects.clearStored();
		other_block->m_static_objects.clearStored();
		replay_block->m_static_objects.pushStored(saved_a);
		transfer.transfer_id = 4;
		transfer.blocks[1] = v3bpos_t(4, 0, 0);
		transfer.positions[1] = v3opos_t(64 * BS, 0, 0);
		replay_journal.food_transfers = {transfer};
		UASSERT(fm_mob_birth_journal::encode(replay_journal, &replay_data) ==
				FmMobBirthJournalResult::Ok);
		UASSERT(replay_block->setStoredStaticData(replay_data));
		UASSERT(!env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		UASSERTEQ(std::string, replay_block->getStoredStaticData(), replay_data);
		UASSERTEQ(size_t, replay_block->m_static_objects.getStoredSize(), 1);
		auto *late_block = env.getMap().emergeBlock(v3pos_t(4, 0, 0), true);
		UASSERT(late_block);
		UASSERT(env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		UASSERTEQ(size_t, replay_block->m_static_objects.getStoredSize(), 1);
		UASSERTEQ(size_t, late_block->m_static_objects.getStoredSize(), 1);
		UASSERTEQ(std::string, replay_block->m_static_objects.getAllStored()[0].data,
				saved_a.data);
		UASSERTEQ(std::string, late_block->m_static_objects.getAllStored()[0].data,
				saved_other.data);
		UASSERT(env.getMobEnvironment().replayMobFoodTransfers(replay_block));
		UASSERTEQ(size_t, replay_block->m_static_objects.getStoredSize(), 1);
		UASSERTEQ(size_t, late_block->m_static_objects.getStoredSize(), 1);
		// A new checkpoint must not add another intent for an object already
		// named by an unresolved transfer in its block.
		replay_block->m_static_objects.clearStored();
		late_block->m_static_objects.clearStored();
		auto guarded_a =
				std::make_shared<FmMobSAO>(&env, v3opos_t(32 * BS, 0, 0), "test:breeder");
		auto guarded_b =
				std::make_shared<FmMobSAO>(&env, v3opos_t(33 * BS, 0, 0), "test:breeder");
		UASSERT(env.addActiveObject(guarded_a));
		UASSERT(env.addActiveObject(guarded_b));
		transfer.transfer_id = 5;
		transfer.blocks = {{v3bpos_t(2, 0, 0), v3bpos_t(2, 0, 0)}};
		transfer.object_guids = {{guarded_a->getGUID(), "unresolved-partner"}};
		transfer.object_types = {{0, 0}};
		transfer.static_data = {{"", ""}};
		transfer.positions = {{v3opos_t(32 * BS, 0, 0), v3opos_t(33 * BS, 0, 0)}};
		replay_journal.food_transfers = {transfer};
		UASSERT(fm_mob_birth_journal::encode(replay_journal, &replay_data) ==
				FmMobBirthJournalResult::Ok);
		UASSERT(replay_block->setStoredStaticData(replay_data));
		UASSERT(!env.getMobEnvironment().checkpointMobFoodTransferPair(
				guarded_a.get(), guarded_b.get()));
		UASSERTEQ(std::string, replay_block->getStoredStaticData(), replay_data);
		replay_journal.food_transfers.clear();
		UASSERT(fm_mob_birth_journal::encode(replay_journal, &replay_data) ==
				FmMobBirthJournalResult::Ok);
		UASSERT(replay_block->setStoredStaticData(replay_data));
		const std::uint64_t prepared_transfer =
				env.getMobEnvironment().prepareMobFoodTransferPair(
						guarded_a.get(), guarded_b.get());
		UASSERT(prepared_transfer != 0);
		UASSERT(fm_mob_birth_journal::decode(
				replay_block->getStoredStaticData(), &replay_journal));
		UASSERTEQ(size_t, replay_journal.food_transfers.size(), 1);
		UASSERTEQ(std::uint64_t, replay_journal.food_transfers[0].transfer_id,
				prepared_transfer);
		UASSERT(env.getMobEnvironment().finishMobFoodTransferPair(
				prepared_transfer, guarded_a.get(), guarded_b.get()));
		UASSERT(fm_mob_birth_journal::decode(
				replay_block->getStoredStaticData(), &replay_journal));
		UASSERTEQ(size_t, replay_journal.food_transfers.size(), 0);
		guarded_a->markForRemoval();
		guarded_b->markForRemoval();
		auto *node_defs = const_cast<NodeDefManager *>(server.ndef());
		const content_t wall_id = node_defs->getId("test:breed_wall");
		const v3pos_t edge[] = {{5, 1, 5}, {3, 1, 5}, {4, 1, 5}, {5, 1, 3}, {3, 1, 3},
				{4, 1, 3}, {3, 1, 4}};
		for (pos_t x = 3; x <= 5; ++x) {
			for (pos_t z = 3; z <= 5; ++z) {
				for (pos_t y = 0; y <= 2; ++y)
					env.getMap().setNode(
							v3pos_t(x, y, z), MapNode(y == 0 ? wall_id : CONTENT_AIR));
			}
		}
		for (const auto &point : edge)
			env.getMap().setNode(point, MapNode(wall_id));

		auto spawn = [&](const std::string &name, const v3opos_t &pos,
							 const std::string &faction = std::string()) {
			FmMobInstanceOverrides overrides;
			if (!faction.empty()) {
				overrides.faction = faction;
				overrides.level = 5;
			}
			auto mob = std::make_shared<FmMobSAO>(&env, pos, name, false, "", overrides);
			UASSERT(env.addActiveObject(mob));
			mob->setAcceleration(v3f(0, 0, 0));
			mob->rightClick(nullptr);
			return mob;
		};
		auto removeSpecies = [&](const std::string &name) {
			std::vector<ServerActiveObjectPtr> objects;
			env.getMobEnvironment().getAllActiveObjects(objects);
			for (const auto &object : objects)
				if (auto *mob = dynamic_cast<FmMobSAO *>(object.get());
						mob && !mob->isGone() && mob->getName() == name)
					mob->markForRemoval();
			env.removeRemovedObjects();
		};

		const v3opos_t own_pos(0, 0, 0);
		auto immature = spawn("test:breeder", own_pos, "farm");
		auto distant = spawn("test:breeder", v3opos_t(3 * BS, 0, 0), "farm");
		UASSERTEQ(size_t, countSpecies(env, "test:breeder"), 2);
		stepMobAndDecide(env, *immature, 0.25f);
		UASSERTEQ(size_t, countSpecies(env, "test:breeder"), 2);
		stepMobAndDecide(env, *immature, 1.0f);
		stepMobAndDecide(env, *distant, 1.0f);
		UASSERTEQ(std::string, immature->getSelectedTarget(), distant->getGUID());
		for (unsigned int i = 0; i < 24; ++i)
			stepMobAndDecide(env, *immature, 0.25f);
		UASSERTEQ(size_t, countSpecies(env, "test:breeder"), 2);
		UASSERT(immature->getSelectedTarget().empty());
		UASSERT(distant->getSelectedTarget().empty());
		removeSpecies("test:breeder");

		auto first = spawn("test:breeder", own_pos, "farm");
		auto second = spawn("test:breeder", own_pos, "farm");
		stepMobAndDecide(env, *first, 1.0f);
		stepMobAndDecide(env, *second, 1.0f);
		stepMobAndDecide(env, *first, 0.25f);
		env.step(0.01f);
		UASSERTEQ(size_t, countSpecies(env, "test:breeder"), 3);
		auto child = onlyChild(env, "test:breeder", *first, *second);
		UASSERTEQ(u16, child->getLevel(), 1);
		UASSERTEQ(std::string, child->getFaction(), "farm");
		UASSERTEQ(u16, child->getHP(), 20);
		const std::uint64_t child_birth_identity = child->getBirthIdentity();
		UASSERT(child_birth_identity != 0);
		UASSERT(child->getGenome().present);
		const auto child_parents = child->getParentGUIDs();
		UASSERT((child_parents[0] == first->getGUID() &&
						child_parents[1] == second->getGUID()) ||
				(child_parents[0] == second->getGUID() &&
						child_parents[1] == first->getGUID()));
		std::string child_data;
		child->getStaticData(&child_data);
		auto restored_child =
				std::make_shared<FmMobSAO>(&env, oposToV3f(child->getBasePosition()),
						child_data, FmMobSAO::StaticDataTag{});
		UASSERT(restored_child->staticDataIsValid());
		UASSERTEQ(
				std::uint64_t, restored_child->getBirthIdentity(), child_birth_identity);
		UASSERT(restored_child->getGenome().present);
		UASSERT(restored_child->getGenome().alleles == child->getGenome().alleles);
		UASSERT(restored_child->getParentGUIDs() == child_parents);
		UASSERTEQ(float, first->getHunger(), 80.0f);
		UASSERTEQ(float, second->getHunger(), 80.0f);
		UASSERTEQ(float, first->getBreedCooldown(), 12.0f);
		UASSERTEQ(float, second->getBreedCooldown(), 12.0f);
		UASSERTEQ(u32, first->getBirthCount(), 1);
		UASSERTEQ(u32, second->getBirthCount(), 1);
		// Recreate the crash window after parent receipts and participant state
		// were saved, but before the prepared birth journal was cleared.
		FmMobSAO *birth_parents[2] = {first.get(), second.get()};
		if (birth_parents[0]->getGUID() != child_parents[0])
			std::swap(birth_parents[0], birth_parents[1]);
		FmMobBirthJournalEntry replay_entry;
		replay_entry.birth_id = child_birth_identity;
		replay_entry.phase = FmMobBirthJournalEntry::Phase::Prepared;
		replay_entry.species = child->getName();
		replay_entry.parent_guids = child_parents;
		for (std::size_t i = 0; i < 2; ++i) {
			replay_entry.parent_blocks[i] = v3bpos_t(birth_parents[i]->m_static_block.X,
					birth_parents[i]->m_static_block.Y,
					birth_parents[i]->m_static_block.Z);
			replay_entry.parent_birth_counts[i] = birth_parents[i]->getBirthCount() - 1;
		}
		replay_entry.definition_hash =
				fm_mob_birth_definition_hash(*birth_parents[0], *birth_parents[1]);
		replay_entry.child_block = v3bpos_t(child->m_static_block.X,
				child->m_static_block.Y, child->m_static_block.Z);
		replay_entry.child_position = child->getBasePosition();
		replay_entry.child_guid = child->getGUID();
		child->getStaticData(&replay_entry.child_static_data);
		FmMobBirthJournal replay_birth_journal;
		replay_birth_journal.entries.push_back(replay_entry);
		std::string replay_birth_data;
		UASSERT(fm_mob_birth_journal::encode(replay_birth_journal, &replay_birth_data) ==
				FmMobBirthJournalResult::Ok);
		auto *child_block = env.getMap().getBlockNoCreateNoEx(replay_entry.child_block);
		UASSERT(child_block && child_block->setStoredStaticData(replay_birth_data));
		const float first_hunger_before_replay = first->getHunger();
		const float second_hunger_before_replay = second->getHunger();
		env.getMobEnvironment().replayMobBirths(child_block);
		UASSERTEQ(u32, first->getBirthCount(), 1);
		UASSERTEQ(u32, second->getBirthCount(), 1);
		UASSERTEQ(float, first->getHunger(), first_hunger_before_replay);
		UASSERTEQ(float, second->getHunger(), second_hunger_before_replay);
		UASSERTEQ(std::uint64_t, first->getDeferredBirthId(), 0);
		UASSERTEQ(std::uint64_t, second->getDeferredBirthId(), 0);
		UASSERT(fm_mob_birth_journal::decode(
				child_block->getStoredStaticData(), &replay_birth_journal));
		UASSERT(replay_birth_journal.entries.empty());
		UASSERT(first->feedFoodItem(ItemStack("test:breed_food", 1, 0, server.idef())));
		UASSERT(second->feedFoodItem(ItemStack("test:breed_food", 1, 0, server.idef())));
		for (unsigned int i = 0; i < 13; ++i) {
			stepMobAndDecide(env, *first, 1.0f);
			stepMobAndDecide(env, *second, 1.0f);
		}
		stepMobAndDecide(env, *first, 0.25f);
		env.step(0.01f);
		UASSERTEQ(size_t, countSpecies(env, "test:breeder"), 4);
		std::shared_ptr<FmMobSAO> second_child;
		std::vector<ServerActiveObjectPtr> breeder_objects;
		env.getMobEnvironment().getAllActiveObjects(breeder_objects);
		for (const auto &object : breeder_objects) {
			auto mob = std::dynamic_pointer_cast<FmMobSAO>(object);
			if (mob && mob->getName() == "test:breeder" && !mob->isGone() &&
					mob->getGUID() != first->getGUID() &&
					mob->getGUID() != second->getGUID() &&
					mob->getGUID() != child->getGUID()) {
				UASSERT(!second_child);
				second_child = std::move(mob);
			}
		}
		UASSERT(second_child);
		UASSERT(second_child->getBirthIdentity() != child_birth_identity);
		UASSERTEQ(u32, first->getBirthCount(), 2);
		UASSERTEQ(u32, second->getBirthCount(), 2);
		UASSERTEQ(float, first->getHunger(), 80.0f);
		UASSERTEQ(float, second->getHunger(), 80.0f);
		const float remaining = first->getBreedCooldown();
		std::string data;
		first->getStaticData(&data);
		auto restored = std::make_shared<FmMobSAO>(
				&env, oposToV3f(own_pos), data, FmMobSAO::StaticDataTag{});
		UASSERT(restored->staticDataIsValid());
		UASSERT(env.addActiveObject(restored));
		UASSERT(std::abs(restored->getBreedCooldown() - remaining) < 0.0011f);
		std::array<std::string, 2> recovery_parent_data;
		first->getStaticData(&recovery_parent_data[0]);
		second->getStaticData(&recovery_parent_data[1]);
		std::string recovery_child_data;
		second_child->getStaticData(&recovery_child_data);
		const v3opos_t recovery_child_position = second_child->getBasePosition();
		const std::uint64_t recovery_birth_id = second_child->getBirthIdentity();
		removeSpecies("test:breeder");

		auto capped_first = spawn("test:capped", own_pos);
		auto capped_second = spawn("test:capped", own_pos);
		auto capped_unused = spawn("test:capped", v3opos_t(5 * BS, 0, 0));
		UASSERT(capped_unused);
		stepMobAndDecide(env, *capped_first, 0.25f);
		env.step(0.01f);
		UASSERTEQ(size_t, countSpecies(env, "test:capped"), 3);
		UASSERTEQ(float, capped_first->getHunger(), 100.0f);
		UASSERTEQ(float, capped_second->getHunger(), 100.0f);
		UASSERTEQ(float, capped_first->getBreedCooldown(), 0.0f);
		removeSpecies("test:capped");

		{
			const auto policy_file = getTestTempFile();
			std::ofstream out(policy_file);
			out << "breed_policy_denied = true\n";
			out.close();
			script->loadMod(policy_file, BUILTIN_MOD_NAME);
		}
		auto denied_first = spawn("test:breeder", own_pos, "farm");
		auto denied_second = spawn("test:breeder", own_pos, "farm");
		stepMobAndDecide(env, *denied_first, 1.0f);
		stepMobAndDecide(env, *denied_second, 1.0f);
		env.step(0.01f);
		UASSERTEQ(size_t, countSpecies(env, "test:breeder"), 2);
		UASSERTEQ(float, denied_first->getHunger(), 100.0f);
		UASSERTEQ(float, denied_second->getHunger(), 100.0f);
		removeSpecies("test:breeder");

		{
			const auto policy_file = getTestTempFile();
			std::ofstream out(policy_file);
			out << "breed_policy_denied = false\nassert(breed_policy_calls > 0)\n";
			out.close();
			script->loadMod(policy_file, BUILTIN_MOD_NAME);
		}
		auto wrong_owner = spawn("test:breeder", own_pos, "farm_a");
		auto wrong_mate = spawn("test:breeder", own_pos, "farm_b");
		UASSERT(wrong_owner && wrong_mate);
		stepMobAndDecide(env, *wrong_owner, 0.25f);
		env.step(0.01f);
		UASSERT(wrong_owner->getSelectedTarget().empty());
		UASSERTEQ(size_t, countSpecies(env, "test:breeder"), 2);
		removeSpecies("test:breeder");

		auto caged_first = spawn("test:cage", v3opos_t(4 * BS, 0.51f * BS, 4 * BS));
		auto caged_second = spawn("test:cage", v3opos_t(5 * BS, 0.51f * BS, 4 * BS));
		stepMobAndDecide(env, *caged_first, 0.25f);
		env.step(0.01f);
		UASSERTEQ(size_t, countSpecies(env, "test:cage"), 2);
		UASSERTEQ(float, caged_first->getHunger(), 100.0f);
		UASSERTEQ(float, caged_second->getHunger(), 100.0f);
		UASSERTEQ(float, caged_first->getBreedCooldown(), 0.0f);
		for (const auto &point : edge)
			env.getMap().setNode(point, MapNode(CONTENT_AIR));
		for (unsigned int i = 0; i < 25; ++i)
			stepMobAndDecide(env, *caged_first, 0.1f);
		env.step(0.01f);
		UASSERTEQ(size_t, countSpecies(env, "test:cage"), 3);
		UASSERTEQ(float, caged_first->getHunger(), 80.0f);
		UASSERTEQ(float, caged_second->getHunger(), 80.0f);
		removeSpecies("test:cage");

		auto protected_first = spawn("test:breeder", own_pos, "farm");
		auto protected_second = spawn("test:breeder", own_pos, "farm");
		stepMobAndDecide(env, *protected_first, 1.0f);
		stepMobAndDecide(env, *protected_second, 1.0f);
		stepMobAndDecide(env, *protected_first, 0.25f);
		{
			const auto protected_file = getTestTempFile();
			std::ofstream out(protected_file);
			out << "birth_area_protected = true\n";
			out.close();
			script->loadMod(protected_file, BUILTIN_MOD_NAME);
		}
		env.step(0.01f);
		UASSERTEQ(size_t, countSpecies(env, "test:breeder"), 2);
		UASSERTEQ(float, protected_first->getHunger(), 100.0f);
		UASSERTEQ(float, protected_second->getHunger(), 100.0f);
		UASSERTEQ(float, protected_first->getBreedCooldown(), 0.0f);
		removeSpecies("test:breeder");

		std::array<std::shared_ptr<FmMobSAO>, 2> recovery_parents;
		for (std::size_t i = 0; i < 2; ++i) {
			recovery_parents[i] = std::make_shared<FmMobSAO>(&env, oposToV3f(own_pos),
					recovery_parent_data[i], FmMobSAO::StaticDataTag{});
			UASSERT(recovery_parents[i]->staticDataIsValid());
			UASSERT(env.addActiveObject(recovery_parents[i]));
		}
		auto recovery_child = std::make_shared<FmMobSAO>(&env, recovery_child_position,
				recovery_child_data, FmMobSAO::StaticDataTag{});
		UASSERT(recovery_child->staticDataIsValid());
		UASSERT(env.addActiveObject(recovery_child));
		const auto recovery_child_parents = recovery_child->getParentGUIDs();
		FmMobSAO *ordered_recovery_parents[2] = {nullptr, nullptr};
		for (std::size_t i = 0; i < 2; ++i)
			for (const auto &parent : recovery_parents)
				if (parent->getGUID() == recovery_child_parents[i])
					ordered_recovery_parents[i] = parent.get();
		UASSERT(ordered_recovery_parents[0] && ordered_recovery_parents[1]);
		FmMobBirthJournalEntry deferred_entry;
		deferred_entry.birth_id = recovery_birth_id;
		deferred_entry.phase = FmMobBirthJournalEntry::Phase::Prepared;
		deferred_entry.species = recovery_child->getName();
		deferred_entry.parent_guids = recovery_child_parents;
		for (std::size_t i = 0; i < 2; ++i) {
			deferred_entry.parent_blocks[i] =
					v3bpos_t(ordered_recovery_parents[i]->m_static_block.X,
							ordered_recovery_parents[i]->m_static_block.Y,
							ordered_recovery_parents[i]->m_static_block.Z);
			deferred_entry.parent_birth_counts[i] =
					ordered_recovery_parents[i]->getBirthCount();
		}
		deferred_entry.definition_hash = fm_mob_birth_definition_hash(
				*ordered_recovery_parents[0], *ordered_recovery_parents[1]);
		deferred_entry.child_block = v3bpos_t(recovery_child->m_static_block.X,
				recovery_child->m_static_block.Y, recovery_child->m_static_block.Z);
		deferred_entry.child_position = recovery_child->getBasePosition();
		deferred_entry.child_guid = recovery_child->getGUID();
		recovery_child->getStaticData(&deferred_entry.child_static_data);
		FmMobBirthJournal deferred_journal;
		deferred_journal.entries.push_back(deferred_entry);
		std::string deferred_data;
		UASSERT(fm_mob_birth_journal::encode(deferred_journal, &deferred_data) ==
				FmMobBirthJournalResult::Ok);
		auto *deferred_block =
				env.getMap().getBlockNoCreateNoEx(deferred_entry.child_block);
		UASSERT(deferred_block && deferred_block->setStoredStaticData(deferred_data));
		const std::size_t missing_parent_index =
				recovery_parents[0]->getGUID() == ordered_recovery_parents[1]->getGUID()
						? 0
						: 1;
		ordered_recovery_parents[1]->markForRemoval();
		env.removeRemovedObjects();
		env.getMobEnvironment().replayMobBirths(deferred_block);
		UASSERT(fm_mob_birth_journal::decode(
				deferred_block->getStoredStaticData(), &deferred_journal));
		UASSERTEQ(size_t, deferred_journal.entries.size(), 1);
		recovery_parents[missing_parent_index] = std::make_shared<FmMobSAO>(&env,
				oposToV3f(own_pos), recovery_parent_data[missing_parent_index],
				FmMobSAO::StaticDataTag{});
		UASSERT(recovery_parents[missing_parent_index]->staticDataIsValid());
		UASSERT(env.addActiveObject(recovery_parents[missing_parent_index]));
		for (std::size_t i = 0; i < 2; ++i)
			if (recovery_parents[i]->getGUID() == recovery_child_parents[1])
				ordered_recovery_parents[1] = recovery_parents[i].get();
		env.getMobEnvironment().replayMobBirths(deferred_block);
		UASSERT(fm_mob_birth_journal::decode(
				deferred_block->getStoredStaticData(), &deferred_journal));
		UASSERT(deferred_journal.entries.empty());
		UASSERTEQ(u32, ordered_recovery_parents[0]->getBirthCount(), 2);
		UASSERTEQ(u32, ordered_recovery_parents[1]->getBirthCount(), 2);
		env.deactivateBlocksAndObjects();
	}
};

static TestFmMobReproduction g_test_instance;
