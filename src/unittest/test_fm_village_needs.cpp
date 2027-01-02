// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "test.h"
#include "server/fm_village_needs.h"

#include <cmath>
#include <limits>
#include <string>
#include <utility>

using namespace fm_village_needs;

class TestFmVillageNeeds : public TestBase
{
public:
	TestFmVillageNeeds() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmVillageNeeds"; }
	void runTests(IGameDef *) override
	{
		TEST(testHealthyWork);
		TEST(testTransferInterruptAndThreat);
		TEST(testImmediateExposure);
		TEST(testHungerActions);
		TEST(testThermalHungerOrdering);
		TEST(testMealHysteresis);
		TEST(testEnvironmentHysteresis);
		TEST(testInvalidSurvival);
		TEST(testThreatGuardAndDemand);
		TEST(testDemandTieBreaks);
		TEST(testQuotaAndFallback);
		TEST(testInvalidRoles);
	}

private:
	static SurvivalDecision decide(
			const SurvivalSnapshot &snapshot, const SurvivalFacts &facts = {})
	{
		const auto decision = decide_survival(snapshot, facts);
		UASSERT(decision);
		return *decision;
	}

	static RoleDecision choose(const RoleSnapshot &snapshot)
	{
		const auto decision = select_role(snapshot);
		UASSERT(decision);
		return *decision;
	}

	static RoleNeed role(std::string name, std::uint32_t current = 0,
			std::uint32_t target = 1, double demand = 0.0, std::uint32_t jobs = 0)
	{
		return {std::move(name), current, target, demand, jobs};
	}

	void testHealthyWork()
	{
		const auto decision = decide({});
		UASSERT(decision.action == "work");
		UASSERT(decision.reason == "healthy");
		UASSERT(decision.hunger_seconds == 100.0);
		UASSERT(decision.environment_seconds == SAFE_TIME_HORIZON_SECONDS);
		UASSERT(std::isfinite(decision.environment_seconds));
	}

	void testTransferInterruptAndThreat()
	{
		SurvivalFacts facts;
		facts.threat = true;
		facts.transfer_pending = true;
		auto decision = decide({}, facts);
		UASSERT(decision.action == "work");
		UASSERT(decision.reason == "transfer_pending");
		facts.transfer_pending = false;
		facts.can_interrupt = false;
		decision = decide({}, facts);
		UASSERT(decision.action == "work");
		UASSERT(decision.reason == "interruption_blocked");
		facts.can_interrupt = true;
		decision = decide({}, facts);
		UASSERT(decision.action == "flee");
		UASSERT(decision.reason == "threat");
	}

	void testImmediateExposure()
	{
		SurvivalSnapshot snapshot;
		SurvivalFacts facts;
		facts.shelter_available = true;
		facts.carried_meal = true;
		snapshot.seeking_air = true;
		snapshot.hunger = 0.0;
		auto decision = decide(snapshot, facts);
		UASSERT(decision.action == "seek_shelter");
		UASSERT(decision.reason == "needs_air");
		UASSERT(decision.environment_seconds == 0.0);

		snapshot = {};
		snapshot.contact_rate = 1.0;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "seek_shelter");
		UASSERT(decision.reason == "contact_risk");

		snapshot = {};
		snapshot.last_heat = -10.0;
		snapshot.cold_damage_rate = 1.0;
		facts.shelter_available = false;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "flee");
		UASSERT(decision.reason == "thermal_risk");
	}

	void testHungerActions()
	{
		SurvivalSnapshot snapshot;
		snapshot.hunger = 20.0;
		snapshot.hunger_drain = 2.0;
		SurvivalFacts facts;
		facts.carried_meal = facts.stock_meal = facts.forage_available = true;
		auto decision = decide(snapshot, facts);
		UASSERT(decision.action == "eat_carried");
		UASSERT(decision.reason == "hunger");
		UASSERT(decision.hunger_seconds == 10.0);
		facts.carried_meal = false;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "seek_meal");
		facts.stock_meal = false;
		snapshot.native_forage = true;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "forage");
		snapshot.native_forage = false;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "wait");
		UASSERT(decision.reason == "no_reachable_meal");

		snapshot = {};
		snapshot.hunger = snapshot.hunger_max = snapshot.hunger_drain = 0.0;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "work");
	}

	void testThermalHungerOrdering()
	{
		SurvivalSnapshot snapshot;
		snapshot.hunger = 10.0;
		snapshot.last_heat = -10.0;
		snapshot.cold_damage_rate = 1.0;
		SurvivalFacts facts;
		facts.carried_meal = true;
		facts.shelter_available = true;
		auto decision = decide(snapshot, facts);
		UASSERT(decision.action == "eat_carried");
		UASSERT(decision.reason == "hunger");
		UASSERT(decision.environment_seconds == 20.0);
		snapshot.hp = 5.0;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "seek_shelter");
		UASSERT(decision.reason == "thermal_risk");
		UASSERT(decision.environment_seconds == 5.0);
		snapshot.hp = 10.0;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "seek_shelter");
	}

	void testMealHysteresis()
	{
		SurvivalSnapshot snapshot;
		snapshot.hunger = 70.0;
		SurvivalFacts facts;
		facts.previous_action = "seek_meal";
		facts.carried_meal = facts.stock_meal = true;
		auto decision = decide(snapshot, facts);
		UASSERT(decision.action == "seek_meal");
		UASSERT(decision.reason == "hunger_hysteresis");
		snapshot.hunger = 86.0;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "work");
		snapshot.hunger = 80.0;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "eat_carried");
		UASSERT(decision.reason == "hunger");

		snapshot.hunger = 70.0;
		facts.previous_action = "forage";
		facts.stock_meal = false;
		facts.forage_available = true;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "eat_carried");
		UASSERT(decision.reason == "hunger");
		facts.carried_meal = false;
		facts.stock_meal = true;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "seek_meal");
		UASSERT(decision.reason == "hunger");
	}

	void testEnvironmentHysteresis()
	{
		SurvivalSnapshot snapshot;
		snapshot.cold_damage_rate = 1.0;
		SurvivalFacts facts;
		facts.previous_action = "seek_shelter";
		snapshot.last_heat = 1.0;
		auto decision = decide(snapshot, facts);
		UASSERT(decision.action == "seek_shelter");
		UASSERT(decision.reason == "thermal_hysteresis");
		snapshot.last_heat = 2.0;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "work");

		snapshot = {};
		snapshot.hot_damage_rate = 1.0;
		facts.previous_action = "flee";
		snapshot.last_heat = 39.0;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "flee");
		UASSERT(decision.reason == "thermal_hysteresis");
		snapshot.last_heat = 38.0;
		decision = decide(snapshot, facts);
		UASSERT(decision.action == "work");
	}

	void testInvalidSurvival()
	{
		SurvivalSnapshot snapshot;
		SurvivalFacts facts;
		snapshot.hp = std::numeric_limits<double>::quiet_NaN();
		UASSERT(!decide_survival(snapshot, facts));
		snapshot = {};
		snapshot.food_seek_fraction = std::numeric_limits<double>::infinity();
		UASSERT(!decide_survival(snapshot, facts));
		snapshot = {};
		snapshot.hunger = 101.0;
		UASSERT(!decide_survival(snapshot, facts));
		snapshot = {};
		snapshot.hp = 1.5;
		UASSERT(!decide_survival(snapshot, facts));
		snapshot = {};
		snapshot.contact_rate = 100001.0;
		UASSERT(!decide_survival(snapshot, facts));
		snapshot = {};
		snapshot.last_heat = std::numeric_limits<double>::infinity();
		UASSERT(!decide_survival(snapshot, facts));
		facts.thermal_margin = std::numeric_limits<double>::quiet_NaN();
		UASSERT(!decide_survival(snapshot, facts));
		facts.thermal_margin = -0.1;
		UASSERT(!decide_survival(snapshot, facts));
		facts = {};
		facts.previous_action = std::string(65, 'x');
		UASSERT(!decide_survival(snapshot, facts));
	}

	void testThreatGuardAndDemand()
	{
		RoleSnapshot snapshot;
		snapshot.threat = true;
		snapshot.roles = {role("farmer", 0, 1, 100000.0), role("guard", 0, 1, 1.0)};
		auto decision = choose(snapshot);
		UASSERT(decision.role == "guard");
		UASSERT(decision.reason == "threat");
		snapshot.roles[1].current = 1;
		decision = choose(snapshot);
		UASSERT(decision.role == "farmer");
		UASSERT(decision.reason == "demand");
	}

	void testDemandTieBreaks()
	{
		RoleSnapshot snapshot;
		snapshot.roles = {role("farmer", 0, 1, 50.0), role("lumberjack", 0, 1, 100.0)};
		UASSERT(choose(snapshot).role == "lumberjack");
		snapshot.roles = {role("farmer", 0, 3, 100.0), role("lumberjack", 0, 2, 100.0)};
		UASSERT(choose(snapshot).role == "farmer");
		snapshot.roles = {
				role("farmer", 0, 2, 100.0, 1), role("lumberjack", 0, 2, 100.0, 2)};
		UASSERT(choose(snapshot).role == "farmer");
		snapshot.roles = {
				role("farmer", 0, 2, 100.0, 2), role("lumberjack", 0, 2, 100.0, 1)};
		UASSERT(choose(snapshot).role == "lumberjack");
		snapshot.roles = {
				role("farmer", 2, 4, 100.0, 1), role("lumberjack", 1, 3, 100.0, 1)};
		UASSERT(choose(snapshot).role == "lumberjack");
		snapshot.roles = {
				role("lumberjack", 1, 3, 100.0, 1), role("farmer", 1, 3, 100.0, 1)};
		UASSERT(choose(snapshot).role == "lumberjack");
	}

	void testQuotaAndFallback()
	{
		RoleSnapshot snapshot;
		snapshot.roles = {role("farmer"), role("lumberjack"), role("guard")};
		auto decision = choose(snapshot);
		UASSERT(decision.role == "farmer");
		UASSERT(decision.reason == "quota");
		snapshot.roles[0].current = 1;
		decision = choose(snapshot);
		UASSERT(decision.role == "lumberjack");
		for (auto &entry : snapshot.roles)
			entry.current = entry.target;
		decision = choose(snapshot);
		UASSERT(decision.role == "gatherer");
		UASSERT(decision.reason == "fallback");
		snapshot.fallback = "builder";
		UASSERT(choose(snapshot).role == "builder");
	}

	void testInvalidRoles()
	{
		RoleSnapshot snapshot;
		snapshot.roles = {role("farmer"), role("farmer")};
		UASSERT(!select_role(snapshot));
		snapshot.roles = {role("bad:role")};
		UASSERT(!select_role(snapshot));
		snapshot.roles = {role("")};
		UASSERT(!select_role(snapshot));
		snapshot.roles = {role(std::string(65, 'a'))};
		UASSERT(!select_role(snapshot));
		snapshot.roles = {role("farmer", 129)};
		UASSERT(!select_role(snapshot));
		snapshot.roles = {role("farmer", 0, 1, 100001.0)};
		UASSERT(!select_role(snapshot));
		snapshot.roles = {role("farmer", 0, 1, std::numeric_limits<double>::infinity())};
		UASSERT(!select_role(snapshot));
		snapshot.roles = {role("farmer", 0, 1, 1.0, 513)};
		UASSERT(!select_role(snapshot));
		snapshot.population = 0;
		UASSERT(!select_role(snapshot));
		snapshot = {};
		UASSERT(!select_role(snapshot));
		snapshot.fallback.clear();
		snapshot.roles = {role("farmer")};
		UASSERT(!select_role(snapshot));
		snapshot.fallback = "bad:fallback";
		UASSERT(!select_role(snapshot));
	}
};

static TestFmVillageNeeds g_test_instance;
