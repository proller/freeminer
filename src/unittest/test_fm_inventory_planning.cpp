// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "test.h"
#include "dummygamedef.h"
#include "itemdef.h"
#include "script/cpp_api/s_base.h"
#include "script/lua_api/fm_l_mob.h"
#include "server/fm_village_identity.h"
#include "server/fm_village_mining.h"
#include "util/hashing.h"
#include "util/hex.h"

#include <lauxlib.h>
#include <lua.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

using namespace fm_village_mining;

class TestFmInventoryPlanning : public TestBase
{
public:
	TestFmInventoryPlanning() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmInventoryPlanning"; }
	void runTests(IGameDef *) override
	{
		TEST(testFastestToolWearAndFreedSlot);
		TEST(testPartialPreviewAndToolStop);
		TEST(testHandAndZeroWear);
		TEST(testCargoMergingAndExhaustion);
		TEST(testProvisionStockGateAndItemIdentity);
		TEST(testProvisionNoDoubleCountAndOrdering);
		TEST(testRouteAndRecoveryPriority);
		TEST(testCutBoundAndMalformedOverflow);
		TEST(testTemplateIdentity);
		TEST(testHarvestedDropCargoBinding);
	}

private:
	static DigProfile dig(double time = 1.0, std::uint64_t wear = 1)
	{
		return {true, time, wear};
	}

	static ShiftInput basic_input()
	{
		ShiftInput input;
		input.empty_slots = 1;
		input.at_entrance = true;
		input.route_valid = true;
		input.return_route_valid = true;
		input.light_valid = true;
		input.tools.push_back({1, false});
		input.cuts.push_back({"game:drop", 1, 99, 0, {dig()}});
		return input;
	}

	void testFastestToolWearAndFreedSlot()
	{
		auto input = basic_input();
		input.empty_slots = 0;
		input.tools = {{2, true}, {4, false}};
		input.cuts = {{"game:drop", 1, 1, 0, {dig(1.0, 2), dig(2.0, 1)}},
				{"game:drop", 1, 1, 0, {dig(1.0, 2), dig(2.0, 1)}}};
		const auto decision = plan_shift(input);
		UASSERT(decision);
		UASSERT(decision->action == "work");
		UASSERT(decision->admitted_cuts == 1);
		UASSERT(decision->reason == "cargo_capacity");

		// Equal times retain source order and only the selected tool loses wear.
		auto tied = input;
		tied.cuts.resize(1);
		tied.cuts[0].tools = {dig(1.0, 2), dig(1.0, 1)};
		const auto tied_decision = plan_shift(tied);
		UASSERT(tied_decision);
		UASSERT(tied_decision->admitted_cuts == 1);

		// A wielded/stock-style tool does not create personal cargo space.
		auto not_personal = basic_input();
		not_personal.empty_slots = 0;
		not_personal.tools = {{1, false}};
		not_personal.cuts = {{"game:drop", 1, 1, 0, {dig()}}};
		const auto full = plan_shift(not_personal);
		UASSERT(full);
		UASSERT(full->action == "resupply");
		UASSERT(full->admitted_cuts == 0);
		UASSERT(full->reason == "cargo_capacity");
	}

	void testPartialPreviewAndToolStop()
	{
		auto input = basic_input();
		input.tools = {{1, true}};
		input.cuts.push_back(input.cuts.front());
		const auto decision = plan_shift(input);
		UASSERT(decision);
		UASSERT(decision->action == "work");
		UASSERT(decision->admitted_cuts == 1);
		UASSERT(decision->reason == "tool_durability");

		auto no_cut = input;
		no_cut.cuts.erase(no_cut.cuts.begin());
		no_cut.cuts.front().tools.front().wear = 2;
		const auto stopped = plan_shift(no_cut);
		UASSERT(stopped);
		UASSERT(stopped->action == "resupply");
		UASSERT(stopped->admitted_cuts == 0);
		UASSERT(stopped->reason == "tool_durability");
	}

	void testHandAndZeroWear()
	{
		auto input = basic_input();
		input.tools = {{0, false}};
		input.cuts.front().tools = {dig(0.5, 0)};
		input.cuts.push_back(input.cuts.front());
		const auto decision = plan_shift(input);
		UASSERT(decision);
		UASSERT(decision->action == "work");
		UASSERT(decision->admitted_cuts == 2);
		UASSERT(decision->reason == "cuts_admitted");

		input.cuts.resize(1);
		input.cuts.front().tools = {dig(0.5, 1)};
		const auto unusable = plan_shift(input);
		UASSERT(unusable);
		UASSERT(unusable->admitted_cuts == 0);
		UASSERT(unusable->reason == "tool_durability");
	}

	void testCargoMergingAndExhaustion()
	{
		auto input = basic_input();
		input.empty_slots = 1;
		// Keep tool availability constant so this test measures cargo, not wear.
		input.cuts = {{"game:drop", 3, 99, 2, {dig(1.0, 0)}},
				{"game:drop", 98, 99, 2, {dig(1.0, 0)}},
				{"game:drop", 1, 99, 2, {dig(1.0, 0)}}};
		const auto decision = plan_shift(input);
		UASSERT(decision);
		UASSERT(decision->action == "work");
		UASSERT(decision->admitted_cuts == 2);
		UASSERT(decision->reason == "cargo_capacity");

		auto no_partial = basic_input();
		no_partial.empty_slots = 1;
		no_partial.cuts = {{"game:drop", 99, 99, 0, {dig(1.0, 0)}},
				{"game:drop", 1, 99, 0, {dig(1.0, 0)}}};
		const auto exhausted = plan_shift(no_partial);
		UASSERT(exhausted);
		UASSERT(exhausted->admitted_cuts == 1);
		UASSERT(exhausted->reason == "cargo_capacity");
	}

	void testProvisionStockGateAndItemIdentity()
	{
		auto input = basic_input();
		input.provisions = {{"game:torch", 4, 0, 3}};
		auto at_entry = plan_shift(input);
		UASSERT(at_entry);
		UASSERT(at_entry->action == "resupply");
		UASSERT(at_entry->reason == "provision_deficit");
		UASSERT(at_entry->deficits.size() == 1);
		UASSERT(at_entry->deficits[0].item == "game:torch");
		UASSERT(at_entry->deficits[0].missing == 1);

		input.at_entrance = false;
		const auto underground = plan_shift(input);
		UASSERT(underground);
		UASSERT(underground->action == "return");
		UASSERT(underground->deficits[0].missing == 4);

		input.provisions = {{"game:torch", 2, 2, 0}, {"game:stone", 2, 0, 0}};
		const auto identities = plan_shift(input);
		UASSERT(identities);
		UASSERT(identities->deficits.size() == 1);
		UASSERT(identities->deficits[0].item == "game:stone");
	}

	void testProvisionNoDoubleCountAndOrdering()
	{
		auto input = basic_input();
		input.provisions = {{"game:torch", 2, 3, 0}, {"game:torch", 2, 3, 0},
				{"game:stone", 3, 0, 2}};
		const auto decision = plan_shift(input);
		UASSERT(decision);
		UASSERT(decision->reason == "provision_deficit");
		UASSERT(decision->deficits.size() == 2);
		UASSERT(decision->deficits[0].item == "game:stone");
		UASSERT(decision->deficits[0].missing == 1);
		UASSERT(decision->deficits[1].item == "game:torch");
		UASSERT(decision->deficits[1].missing == 1);
	}

	void testRouteAndRecoveryPriority()
	{
		auto input = basic_input();
		input.transaction_pending = true;
		input.route_valid = false;
		auto decision = plan_shift(input);
		UASSERT(decision && decision->action == "blocked");
		UASSERT(decision->reason == "transaction_pending");

		input = basic_input();
		input.route_valid = false;
		decision = plan_shift(input);
		UASSERT(decision && decision->action == "blocked");
		UASSERT(decision->reason == "route_invalid");

		input = basic_input();
		input.at_entrance = false;
		input.light_valid = false;
		decision = plan_shift(input);
		UASSERT(decision && decision->action == "evacuate");
		UASSERT(decision->reason == "light_invalid");

		input.return_route_valid = false;
		decision = plan_shift(input);
		UASSERT(decision && decision->action == "blocked");
		UASSERT(decision->reason == "light_invalid");

		input = basic_input();
		input.light_valid = false;
		decision = plan_shift(input);
		UASSERT(decision && decision->action == "blocked");

		input = basic_input();
		input.at_entrance = false;
		input.return_route_valid = false;
		input.provisions = {{"game:torch", 1, 0, 0}};
		decision = plan_shift(input);
		UASSERT(decision && decision->action == "blocked");
		UASSERT(decision->reason == "return_route_invalid");

		input.return_route_valid = true;
		decision = plan_shift(input);
		UASSERT(decision && decision->action == "return");
		UASSERT(decision->reason == "provision_deficit");

		input.at_entrance = true;
		decision = plan_shift(input);
		UASSERT(decision && decision->action == "resupply");
		UASSERT(decision->reason == "provision_deficit");
	}

	void testCutBoundAndMalformedOverflow()
	{
		auto input = basic_input();
		input.tools = {{0, false}};
		input.cuts.assign(8, CutBudget{"game:drop", 1, 99, 0, {dig(1.0, 0)}});
		auto decision = plan_shift(input);
		UASSERT(decision);
		UASSERT(decision->action == "work");
		UASSERT(decision->admitted_cuts == 8);
		input.cuts.push_back(input.cuts.front());
		UASSERT(!plan_shift(input));

		input = basic_input();
		input.cuts.front().count = 100;
		UASSERT(!plan_shift(input));
		input.cuts.front().count = std::numeric_limits<std::uint64_t>::max();
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.cuts.front().partial_capacity = std::numeric_limits<std::uint64_t>::max();
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.cuts.front().tools.front().wear = std::numeric_limits<std::uint64_t>::max();
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.cuts.front().tools.front().time = std::numeric_limits<double>::quiet_NaN();
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.cuts.front().tools.front().time = std::numeric_limits<double>::infinity();
		UASSERT(!plan_shift(input));
		input.empty_slots = 9;
		UASSERT(!plan_shift(input));

		input = basic_input();
		input.cuts.front().tools.clear();
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.cuts.front().max_stack = 0;
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.cuts.clear();
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.tools.assign(9, ToolBudget{});
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.provisions.assign(17, ProvisionBill{"game:torch", 1, 1, 0});
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.provisions = {{std::string(129, 'x'), 1, 1, 0}};
		UASSERT(!plan_shift(input));
		input = basic_input();
		input.cuts.push_back(input.cuts.front());
		input.cuts.back().partial_capacity = 1;
		UASSERT(!plan_shift(input));
	}

	void testHarvestedDropCargoBinding()
	{
		DummyGameDef gamedef;
		auto *itemdef =
				static_cast<IWritableItemDefManager *>(gamedef.getItemDefManager());
		ItemDefinition definition;
		definition.type = ITEM_NODE;
		definition.name = "default:stone";
		itemdef->registerItem(definition);
		definition = ItemDefinition();
		definition.type = ITEM_TOOL;
		definition.name = "test:pick";
		itemdef->registerItem(definition);

		class ScriptApi : public ScriptApiBase
		{
		public:
			explicit ScriptApi(IGameDef *gamedef) : ScriptApiBase(ScriptingType::Async)
			{
				setGameDef(gamedef);
			}
			using ScriptApiBase::getStack;
		} script(&gamedef);
		lua_State *L = script.getStack();
		lua_getglobal(L, "core");
		UASSERT(lua_istable(L, -1));
		ModApiFmMob::Initialize(L, lua_gettop(L));
		lua_getfield(L, -1, "native_mob_job_cargo_state");
		UASSERT(lua_isfunction(L, -1));
		lua_pop(L, 2);

		const auto cargo_available = [L](const std::vector<std::string> &inventory,
											 const char *carried, const char *owner,
											 bool explicit_limit) {
			lua_settop(L, 0);
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_mob_job_cargo_state");
			UASSERT(lua_isfunction(L, -1));
			lua_remove(L, -2);

			lua_createtable(L, 1, 0);
			lua_createtable(L, 0, 6);
			lua_pushinteger(L, 1);
			lua_setfield(L, -2, "id");
			lua_pushliteral(L, "gather");
			lua_setfield(L, -2, "kind");
			lua_pushliteral(L, "harvested");
			lua_setfield(L, -2, "harvest_phase");
			lua_pushboolean(L, true);
			lua_setfield(L, -2, "loose_drop");
			lua_pushliteral(L, "source-guid");
			lua_setfield(L, -2, "source_guid");
			if (owner) {
				lua_pushstring(L, owner);
				lua_setfield(L, -2, "resident");
			}
			lua_rawseti(L, 2, 1);

			lua_createtable(L, 0, 2);
			lua_pushstring(L, carried);
			lua_setfield(L, -2, "carried");
			lua_createtable(L, static_cast<int>(inventory.size()), 0);
			for (std::size_t i = 0; i < inventory.size(); ++i) {
				lua_pushlstring(L, inventory[i].data(), inventory[i].size());
				lua_rawseti(L, -2, static_cast<int>(i + 1));
			}
			lua_setfield(L, -2, "inventory");
			lua_pushliteral(L, "worker");
			if (explicit_limit)
				lua_pushinteger(L, 8);
			UASSERT(lua_pcall(L, explicit_limit ? 4 : 3, 1, 0) == 0);
			UASSERT(lua_istable(L, 1));
			lua_rawgeti(L, 1, 1);
			UASSERT(lua_isboolean(L, -1));
			return lua_toboolean(L, -1) != 0;
		};

		const std::vector<std::string> empty(8);
		std::vector<std::string> with_tool(8);
		with_tool.front() = "test:pick";
		const std::vector<std::string> full(8, "default:stone 1");
		const std::vector<std::string> inventories[] = {empty, with_tool, full};
		for (const auto &inventory : inventories) {
			for (const bool explicit_limit : {false, true}) {
				UASSERT(cargo_available(inventory, "", nullptr, explicit_limit));
			}
		}
		for (const bool explicit_limit : {false, true}) {
			UASSERT(!cargo_available(full, "default:stone 1", nullptr, explicit_limit));
			UASSERT(cargo_available(full, "default:stone 1", "worker", explicit_limit));
		}
	}

	void testTemplateIdentity()
	{
		using fm_village_identity::template_identity;
		const std::string canonical = "wall=game:stone;roof=game:wood";
		const auto digest = template_identity("house", canonical);
		UASSERT(digest);
		UASSERT(digest->size() == 24);
		UASSERT(digest->find_first_not_of("0123456789abcdef") == std::string::npos);
		UASSERT(template_identity("house", canonical) == digest);
		UASSERT(template_identity("other_house", canonical) != digest);

		const std::string reordered = "roof=game:wood;wall=game:stone";
		UASSERT(template_identity("house", reordered) != digest);
		const std::string binary("step\0\xff", 6);
		const std::string changed_binary("step\0\xfe", 6);
		const auto binary_digest = template_identity("house", binary);
		UASSERT(binary_digest);
		UASSERT(template_identity("house", changed_binary) != binary_digest);

		const auto short_prefix = template_identity("a", "bc");
		const auto long_prefix = template_identity("ab", "c");
		UASSERT(short_prefix);
		UASSERT(long_prefix);
		UASSERT(short_prefix != long_prefix);

		UASSERT(!template_identity("", "x"));
		UASSERT(!template_identity("a", ""));
		UASSERT(!template_identity(std::string(65, 'b'), "x"));
		UASSERT(!template_identity("a", std::string(131073, 'x')));
		UASSERT(!template_identity(std::string("\x80", 1), "x"));

		const std::string longest_base(64, 'b');
		const auto longest_base_digest = template_identity(longest_base, "x");
		UASSERT(longest_base_digest);
		UASSERT(longest_base_digest->size() <= 64);
		const std::string longest_compact_base(39, 'b');
		const auto compact = template_identity(longest_compact_base, "x");
		UASSERT(compact);
		UASSERT(longest_compact_base.size() + 1 + compact->size() == 64);
		UASSERT(template_identity("a", std::string(131072, 'x')));

		// Independent standard SHA-256 oracle, not a generated identity constant.
		UASSERT(hex_encode(hashing::sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223"
													  "b00361a396177a9cb410ff61f20015ad");

		// Independently frame a/bc with the domain and two big-endian lengths.
		std::string framed(
				"fm_village_identity_v1\0", sizeof("fm_village_identity_v1\0") - 1);
		framed.append(7, '\0');
		framed.push_back('\x01');
		framed.push_back('a');
		framed.append(7, '\0');
		framed.push_back('\x02');
		framed.append("bc");
		UASSERT(short_prefix == hex_encode(hashing::sha256(framed)).substr(0, 24));
	}
};

static TestFmInventoryPlanning g_test_instance;
