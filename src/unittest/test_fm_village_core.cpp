// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "test.h"
#include "server/fm_village_core.h"
#include "server/fm_village_leases.h"
#include "server/fm_village_execution.h"
#include "script/lua_api/fm_l_mob.h"
#include "script/lua_api/fm_l_village_leases.h"

#include <lauxlib.h>
#include <lua.h>

#include <limits>

using namespace fm_village_core;

class TestFmVillageCore : public TestBase
{
public:
	TestFmVillageCore() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmVillageCore"; }
	void runTests(IGameDef *) override
	{
		TEST(testRouteBatchBounds);
		TEST(testDependencyRepair);
		TEST(testDependencyLinkAdmission);
		TEST(testGoalStepDependencyValidation);
		TEST(testDependencyLinkAdmissionBinding);
		TEST(testDependencyRepairBinding);
		TEST(testPriorityAndRoles);
		TEST(testReachabilityAndCargoWork);
		TEST(testRecoveryDeliveryPriority);
		TEST(testLargeQueueOriginalIndices);
		TEST(testClaimBinding);
		TEST(testLeaseLifecycle);
		TEST(testLeaseBinding);
		TEST(testExecutionLifecycle);
		TEST(testNpcJobTree);
		TEST(testExecutionBounds);
		TEST(testExecutionBinding);
	}

private:
	void testNpcJobTree()
	{
		using namespace fm_village_behavior_tree;
		auto result = tick_job({Phase::Traveling, false, true, true, true});
		UASSERT(result.action == Action::Travel && result.phase == Phase::Traveling);
		result = tick_job({Phase::Traveling, true, false, false, true});
		UASSERT(result.action == Action::Work && result.phase == Phase::Working &&
				result.start_work_deadline);
		result = tick_job({Phase::Working, true, false, false, true});
		UASSERT(result.action == Action::Release && result.phase == Phase::Released);
		result = tick_job({Phase::Working, true, false, true, false});
		UASSERT(result.action == Action::Release);
		result = tick_job({Phase::Completed, true, true, true, true});
		UASSERT(result.action == Action::Done);
		result = tick_job({Phase::Released, true, true, true, true});
		UASSERT(result.action == Action::Release);
	}

	static double distance_squared(double value) { return value * value; }

	static ClaimCandidate candidate(double id, double priority, bool available = true)
	{
		ClaimCandidate result;
		result.priority = result.base_priority = priority;
		result.id = id;
		result.available = available;
		result.target = v3opos_t(0, 0, 0);
		return result;
	}

	static void queue_indices(std::vector<ClaimCandidate> &candidates)
	{
		for (std::size_t i = 0; i < candidates.size(); ++i)
			candidates[i].source_index = i;
	}

	void testDependencyRepair()
	{
		std::vector<JobDependencyNode> jobs{
				{1, "build", "default:cobble", "", {2, 2, 1, 99, 3}},
				{2, "process", "", "default:stone", {}},
				{3, "gather", "", "", {1}},
		};
		const auto repaired = repair_job_dependencies(jobs);
		UASSERT(repaired && repaired->changed && repaired->changed_jobs.size() == 3);
		UASSERT(repaired->prerequisites[0] == std::vector<std::int64_t>{3});
		UASSERT(repaired->prerequisites[1].empty());
		UASSERT(repaired->prerequisites[2].empty());
		UASSERT(repaired->changed_jobs[0] && !repaired->changed_jobs[1] &&
				repaired->changed_jobs[2]);
		const auto clean = repair_job_dependencies({
				{1, "build", "default:cobble", "", {2}},
				{2, "gather", "", "default:cobble", {}},
		});
		UASSERT(clean && !clean->changed && !clean->changed_jobs[0] &&
				!clean->changed_jobs[1]);
		UASSERT(!repair_job_dependencies(
				{{1, "build", "", "", {}}, {1, "gather", "", "", {}}}));
	}

	void testDependencyLinkAdmission()
	{
		const std::vector<JobDependencyNode> jobs{
				{1, "build", "", "", {2}},
				{2, "gather", "", "", {3}},
				{3, "process", "", "", {}},
		};
		UASSERT(!can_link_job_dependency(jobs, 3, 1));
		UASSERT(can_link_job_dependency(jobs, 1, 3));
		UASSERT(can_link_job_dependency(jobs, 1, 2));
		UASSERT(!can_link_job_dependency(jobs, 8, 2));
		UASSERT(!can_link_job_dependency(jobs, 1, 8));
		UASSERT(!can_link_job_dependency(jobs, 2, 2));
		UASSERT(!can_link_job_dependency(
				{{1, "build", "", "", {2, 2}}, {2, "gather", "", "", {}}}, 1, 2));

		std::vector<std::int64_t> full_dependencies;
		for (std::int64_t id = 2; id <= 17; ++id)
			full_dependencies.push_back(id);
		std::vector<JobDependencyNode> full;
		full.push_back({1, "build", "", "", full_dependencies});
		for (std::int64_t id = 2; id <= 18; ++id)
			full.push_back({id, "gather", "", "", {}});
		UASSERT(can_link_job_dependency(full, 1, 2));
		UASSERT(!can_link_job_dependency(full, 1, 18));
	}

	void testGoalStepDependencyValidation()
	{
		UASSERT(!validate_goal_step_dependencies(
				{{"food", {}}, {"shelter", {"food"}}, {"recruit", {"food", "shelter"}}}));
		UASSERT(validate_goal_step_dependencies({{"self", {"self"}}}) ==
				"invalid goal prerequisite");
		UASSERT(validate_goal_step_dependencies({{"first", {"second"}},
						{"second", {"first"}}}) == "goal dependency cycle");
		UASSERT(validate_goal_step_dependencies({{"step", {"missing"}}}) ==
				"invalid goal prerequisite");
		UASSERT(validate_goal_step_dependencies({{"bad key", {}}}) ==
				"invalid or duplicate goal step key");
		std::vector<std::string> wide_dependencies;
		for (int i = 0; i < 17; ++i)
			wide_dependencies.push_back("leaf" + std::to_string(i));
		std::vector<GoalStepDependency> wide{{"root", wide_dependencies}};
		for (int i = 0; i < 17; ++i)
			wide.push_back({"leaf" + std::to_string(i), {}});
		UASSERT(validate_goal_step_dependencies(wide) ==
				"goal step has more than 16 prerequisites");
	}

	void testDependencyLinkAdmissionBinding()
	{
		lua_State *L = luaL_newstate();
		UASSERT(L);
		const int status =
				luaL_dostring(L, "return {{id=1,depends_on={2}}, {id=2,depends_on={3}}, "
								 "{id=3}}, 3, 1");
		UASSERT(status == 0 && lua_gettop(L) == 3);
		UASSERT(ModApiFmMob::l_native_mob_job_dependency_link_allowed(L) == 1);
		UASSERT(!lua_toboolean(L, -1));
		lua_settop(L, 0);
		UASSERT(luaL_dostring(L, "return {{id=1,depends_on={2}}, {id=2,depends_on={3}}, "
								 "{id=3}}, 1, 3") == 0);
		UASSERT(ModApiFmMob::l_native_mob_job_dependency_link_allowed(L) == 1);
		UASSERT(lua_toboolean(L, -1));
		lua_close(L);
	}

	void testDependencyRepairBinding()
	{
		struct Guard
		{
			lua_State *state = luaL_newstate();
			~Guard()
			{
				if (state)
					lua_close(state);
			}
		} lua;
		UASSERT(lua.state);
		lua_State *L = lua.state;
		lua_newtable(L);
		const int jobs = lua_gettop(L);
		const auto add_job = [L, jobs](int id, const char *kind, const char *item,
									 const char *output,
									 const std::vector<int> &dependencies, int index) {
			lua_createtable(L, 0, 5);
			put_number(L, "id", id);
			put_text(L, "kind", kind);
			if (item)
				put_text(L, "item", item);
			if (output)
				put_text(L, "output", output);
			if (!dependencies.empty()) {
				lua_createtable(L, dependencies.size(), 0);
				for (std::size_t i = 0; i < dependencies.size(); ++i) {
					lua_pushinteger(L, dependencies[i]);
					lua_rawseti(L, -2, i + 1);
				}
				lua_setfield(L, -2, "depends_on");
			}
			lua_rawseti(L, jobs, index);
		};
		add_job(1, "build", "default:cobble", nullptr, {2, 2, 1, 99, 3}, 1);
		add_job(2, "process", nullptr, "default:stone", {}, 2);
		add_job(3, "gather", nullptr, nullptr, {1}, 3);
		UASSERT(ModApiFmMob::l_native_mob_repair_job_dependencies(L) == 2);
		const int changed = lua_gettop(L);
		UASSERT(lua_isboolean(L, changed) && lua_toboolean(L, changed));
		const int repairs = changed - 1;
		UASSERT(lua_objlen(L, repairs) == 3);
		lua_rawgeti(L, repairs, 1);
		lua_getfield(L, -1, "changed");
		UASSERT(lua_toboolean(L, -1));
		lua_pop(L, 1);
		lua_getfield(L, -1, "depends_on");
		UASSERT(lua_objlen(L, -1) == 1);
		lua_rawgeti(L, -1, 1);
		UASSERT(lua_tointeger(L, -1) == 3);
		lua_pop(L, 3);
		lua_rawgeti(L, repairs, 2);
		lua_getfield(L, -1, "changed");
		UASSERT(!lua_toboolean(L, -1));
		lua_pop(L, 2);
		lua_rawgeti(L, repairs, 3);
		lua_getfield(L, -1, "depends_on");
		UASSERT(lua_objlen(L, -1) == 0);
	}

	void testRouteBatchBounds()
	{
		auto jobs = std::vector<ClaimCandidate>{candidate(1, 10), candidate(2, 10, false),
				candidate(3, 10, true), candidate(4, 10), candidate(5, 10),
				candidate(6, 10)};
		queue_indices(jobs);
		jobs[0].distance = distance_squared(4);
		jobs[2].distance = distance_squared(5);
		jobs[3].distance = distance_squared(6);
		jobs[4].distance = distance_squared(31);
		jobs[5].distance = distance_squared(40);
		auto plan = plan_claims(jobs, true, 16);
		UASSERT(plan);
		UASSERT(plan->at(0).route_index == 1);
		UASSERT(!plan->at(1).route_index);
		UASSERT(plan->at(2).route_index == 2);
		UASSERT(plan->at(3).route_index == 3);
		UASSERT(plan->at(4).route_index == 4);
		UASSERT(!plan->at(5).route_index);
		plan = plan_claims(jobs, false, 4);
		UASSERT(plan);
		for (const auto &job : *plan)
			UASSERT(!job.route_index);
		jobs[0].distance = std::numeric_limits<double>::quiet_NaN();
		UASSERT(!plan_claims(jobs, true, 4));
	}

	void testPriorityAndRoles()
	{
		auto jobs = std::vector<ClaimCandidate>{candidate(2, 40), candidate(10, 40)};
		queue_indices(jobs);
		jobs[0].distance = jobs[1].distance = distance_squared(5);
		jobs[0].preferred_role = true;
		UASSERT(select_claim(jobs, {}, false) == 1);
		jobs[1].distance = distance_squared(3);
		UASSERT(select_claim(jobs, {}, false) == 2);
		jobs[1].distance = distance_squared(5);
		jobs[1].preferred_role = true;
		UASSERT(select_claim(jobs, {}, false) == 1);
	}

	void testReachabilityAndCargoWork()
	{
		auto jobs = std::vector<ClaimCandidate>{candidate(1, 100), candidate(2, 30)};
		queue_indices(jobs);
		jobs[0].route_index = 1;
		jobs[1].route_index = 2;
		jobs[1].delivery = true;
		const RouteCosts inaccessible{{1, -1.0}, {2, 1.0}};
		UASSERT(select_claim(jobs, inaccessible, true) == 2);
		jobs[1].route_index.reset();
		UASSERT(select_claim(jobs, {{1, -1.0}}, false) == 1);
	}

	void testRecoveryDeliveryPriority()
	{
		auto jobs = std::vector<ClaimCandidate>{candidate(1, 65), candidate(2, 20)};
		queue_indices(jobs);
		jobs[0].base_priority = 15;
		for (auto &job : jobs)
			job.delivery = true;
		UASSERT(select_claim(jobs, {}, true) == 2);
		UASSERT(select_claim(jobs, {}, false) == 1);
	}

	void testLargeQueueOriginalIndices()
	{
		std::vector<ClaimCandidate> jobs;
		for (std::size_t i = 0; i < 512; ++i) {
			auto job = candidate(i + 1, i % 3 + 1);
			job.source_index = i;
			job.distance = 25;
			jobs.push_back(job);
		}
		UASSERT(select_claim(jobs, {}, false) == 3);
		jobs[100].priority = 70;
		UASSERT(select_claim(jobs, {}, false) == 101);
		auto plan = plan_claims(jobs, true, 4);
		UASSERT(plan);
		for (std::size_t i = 0; i < 4; ++i)
			UASSERT(plan->at(i).route_index == i + 1);
		UASSERT(!plan->at(100).route_index);
	}
	static void put_number(lua_State *L, const char *field, double value)
	{
		lua_pushnumber(L, value);
		lua_setfield(L, -2, field);
	}

	static void put_text(lua_State *L, const char *field, const char *value)
	{
		lua_pushstring(L, value);
		lua_setfield(L, -2, field);
	}

	// Build plain Lua tables, with no server or ObjectRef involved in this unit.
	static void put_candidate(
			lua_State *L, int index, int id, int priority, double x, double y, double z)
	{
		lua_createtable(L, 0, 2);
		lua_createtable(L, 0, 5);
		put_number(L, "id", id);
		put_number(L, "priority", priority);
		put_text(L, "kind", "visit");
		put_text(L, "role", "builder");
		lua_createtable(L, 0, 3);
		put_number(L, "x", x);
		put_number(L, "y", y);
		put_number(L, "z", z);
		lua_setfield(L, -2, "target");
		lua_setfield(L, -2, "job");
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "available");
		lua_rawseti(L, 1, index);
	}

	void testClaimBinding()
	{
		struct Guard
		{
			lua_State *state;
			Guard() : state(luaL_newstate()) {}
			~Guard()
			{
				if (state)
					lua_close(state);
			}
		} lua;
		UASSERT(lua.state);
		lua_State *L = lua.state;
		lua_newtable(L); // candidates
		put_candidate(L, 1, 100, 30, 8, 2, 0);
		put_candidate(L, 2, 200, 40, 2, 2, 4);
		lua_newtable(L); // resident
		put_text(L, "role", "builder");
		lua_newtable(L); // inherited priorities
		lua_pushnumber(L, 100);
		lua_pushnumber(L, 60);
		lua_settable(L, 3);
		lua_pushnumber(L, 200);
		lua_pushnumber(L, 70);
		lua_settable(L, 3);
		lua_newtable(L); // actor origin
		put_number(L, "x", 0);
		put_number(L, "y", 1);
		put_number(L, "z", 0);
		lua_pushboolean(L, true);
		UASSERT(ModApiFmMob::l_native_mob_plan_claim(L) == 1);
		const int plan = lua_gettop(L);
		lua_getfield(L, plan, "candidates");
		const int candidates = lua_gettop(L);
		UASSERT(lua_objlen(L, candidates) == 2);
		for (const auto &expected : {std::pair<int, double>(1, 65), {2, 21}}) {
			lua_rawgeti(L, candidates, expected.first);
			lua_getfield(L, -1, "distance");
			UASSERT(lua_tonumber(L, -1) == expected.second);
			lua_pop(L, 1);
		}
		lua_getfield(L, plan, "route_targets");
		UASSERT(lua_objlen(L, -1) == 2);
		lua_pop(L, 1);
		// Give rank the same fresh argument frame as a real Lua callback.
		lua_pushvalue(L, candidates);
		lua_replace(L, 1);
		lua_settop(L, 1);
		lua_pushnil(L);
		lua_createtable(L, 0, 0);
		lua_createtable(L, 0, 1);
		put_text(L, "role", "builder");
		lua_pushboolean(L, false);
		UASSERT(ModApiFmMob::l_native_mob_rank_claim(L) == 1);
		UASSERT(lua_isnumber(L, -1));
		UASSERT(lua_tointeger(L, -1) == 2);
	}
	void testLeaseBinding()
	{
		struct Guard
		{
			lua_State *state;
			Guard() : state(luaL_newstate()) {}
			~Guard()
			{
				if (state)
					lua_close(state);
			}
		} lua;
		UASSERT(lua.state);
		lua_State *L = lua.state;
		lua_pushliteral(L, "v");
		lua_newtable(L);
		lua_pushliteral(L, "worker");
		lua_pushinteger(L, 7);
		lua_pushinteger(L, 30);
		lua_newtable(L);
		put_number(L, "x", 3);
		put_number(L, "y", 2);
		put_number(L, "z", 7);
		lua_pushnil(L);
		lua_pushnumber(L, 20);
		UASSERT(ModApiFmMob::l_native_mob_acquire_lease(L) == 1);
		UASSERT(lua_isnumber(L, -1));
		UASSERT(lua_tointeger(L, -1) == 1);

		// The same registry rejects a competing worker before synchronization.
		lua_settop(L, 0);
		lua_pushliteral(L, "v");
		lua_newtable(L);
		lua_newtable(L);
		put_text(L, "resident", "worker");
		put_number(L, "token", 1);
		put_number(L, "expires", 50);
		lua_rawseti(L, 2, 7);
		lua_pushliteral(L, "other");
		lua_pushinteger(L, 7);
		lua_pushinteger(L, 30);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnumber(L, 20);
		UASSERT(ModApiFmMob::l_native_mob_acquire_lease(L) == 2);
		UASSERT(lua_isnil(L, -2));

		// A valid mirror preserves identity and ownership across Lua calls.
		lua_settop(L, 0);
		lua_pushliteral(L, "v");
		lua_newtable(L);
		lua_newtable(L);
		put_text(L, "resident", "worker");
		put_number(L, "token", 1);
		put_number(L, "expires", 50);
		lua_newtable(L);
		put_number(L, "x", 3);
		put_number(L, "y", 2);
		put_number(L, "z", 7);
		lua_setfield(L, -2, "target");
		lua_rawseti(L, 2, 7);
		lua_pushnumber(L, 30);
		UASSERT(ModApiFmMob::l_native_mob_sync_claim_leases(L) == 1);
		UASSERT(lua_isboolean(L, -1) && lua_toboolean(L, -1));

		lua_settop(L, 0);
		lua_pushliteral(L, "v");
		lua_newtable(L);
		lua_newtable(L);
		put_text(L, "resident", "worker");
		put_number(L, "token", 1);
		put_number(L, "expires", 50);
		lua_rawseti(L, 2, 7);
		lua_pushliteral(L, "worker");
		lua_pushinteger(L, 7);
		lua_pushinteger(L, 1);
		lua_pushinteger(L, 40); // Extends expiry from 50 to 70.
		lua_pushnumber(L, 30);
		UASSERT(ModApiFmMob::l_native_mob_renew_lease(L) == 1);
		UASSERT(lua_tonumber(L, -1) == 70);

		lua_settop(L, 0);
		lua_pushliteral(L, "v");
		lua_newtable(L);
		lua_newtable(L);
		put_text(L, "resident", "worker");
		put_number(L, "token", 1);
		put_number(L, "expires", 50);
		lua_rawseti(L, 2, 7);
		lua_pushliteral(L, "worker");
		lua_pushinteger(L, 7);
		lua_pushinteger(L, 99);
		lua_pushinteger(L, 40);
		lua_pushnumber(L, 30);
		UASSERT(ModApiFmMob::l_native_mob_renew_lease(L) == 2);
		UASSERT(lua_isnil(L, -2));

		lua_settop(L, 0);
		lua_pushliteral(L, "v");
		lua_newtable(L);
		lua_newtable(L);
		put_text(L, "resident", "worker");
		put_number(L, "token", 1);
		put_number(L, "expires", 70);
		lua_rawseti(L, 2, 7);
		lua_pushliteral(L, "worker");
		// Lookup by job ID, matching the inherited-priority table's numeric keys.
		lua_pushinteger(L, 7);
		lua_pushinteger(L, 1);
		lua_pushnumber(L, 60);
		UASSERT(ModApiFmMob::l_native_mob_release_lease(L) == 1);
		UASSERT(lua_toboolean(L, -1));
	}

	static LeaseRecord lease(std::int64_t id, std::int64_t token,
			const std::string &resident, double expires)
	{
		return {id, token, resident, expires, v3opos_t(3, 1, 7), std::nullopt};
	}

	void testLeaseLifecycle()
	{
		LeaseBook book;
		const auto target = v3opos_t(3, 2, 7);
		const auto first = book.acquire("town", "alice", 7, 30, target, {}, 20);
		UASSERT(first && first->token == 1 && first->expires == 50);
		UASSERT(first->target && first->target->Y == 2);
		UASSERT(!book.acquire("town", "bob", 7, 30, target, {}, 20));
		UASSERT(!book.acquire("town", "alice", 8, 30, target, {}, 20));
		const auto second = book.acquire("town", "bob", 8, 30, target, {}, 20);
		UASSERT(second && second->token == 2);
		UASSERT(book.renew("town", "alice", 7, 1, 30, 25));
		UASSERT(!book.release("town", "alice", 7, 99, 40));
		UASSERT(book.release("town", "bob", 8, 2, 30));

		// A snapshot from after expiry cannot leave a stale resident index.
		UASSERT(book.synchronize("town", {lease(8, 3, "bob", 55)}, 56));
		const auto reused = book.acquire("town", "bob", 8, 30, target, {}, 56);
		UASSERT(reused && reused->token == 4);
		UASSERT(book.synchronize("town", {}, 57));
		UASSERT(book.acquire("town", "alice", 7, 30, target, {}, 57));

		LeaseBook rolling;
		UASSERT(!rolling.synchronize(
				"town", {lease(9, 1, "alice", 99), lease(9, 2, "carol", 99)}, 1));
		UASSERT(rolling.acquire("town", "alice", 9, 10, target, {}, 1));
		UASSERT(!rolling.synchronize(
				"town", {lease(9, 2, "alice", 99), lease(9, 3, "alice", 99)}, 1));
		UASSERT(!rolling.acquire("town", "alice", 10, 10, target, {}, 1));
		UASSERT(rolling.release("town", "alice", 9, 1, 1));

		LeaseBook limited;
		std::vector<LeaseRecord> all;
		for (std::int64_t i = 1; i <= 128; ++i)
			all.push_back(lease(i, i, "worker_" + std::to_string(i), 100));
		UASSERT(limited.synchronize("large", all, 0));
		UASSERT(!limited.acquire("large", "another", 513, 10, target, {}, 0));

		LeaseBook capped;
		for (int i = 0; i < 256; ++i) {
			UASSERT(capped.synchronize(
					"cap_" + std::to_string(i), {lease(1, 1, "worker", 100)}, 0));
		}
		UASSERT(!capped.synchronize("cap_overflow", {lease(1, 1, "worker", 100)}, 0));
		UASSERT(capped.synchronize("cap_1", {}, 0));
		UASSERT(capped.synchronize("cap_overflow", {lease(1, 1, "worker", 100)}, 0));
	}
	void testExecutionBinding()
	{
		struct Guard
		{
			lua_State *state;
			Guard() : state(luaL_newstate()) {}
			~Guard()
			{
				if (state)
					lua_close(state);
			}
		} lua;
		UASSERT(lua.state);
		lua_State *L = lua.state;
		lua_newtable(L);
		const int api = lua_gettop(L);
		ModApiFmMob::Initialize(L, api);
		lua_getfield(L, api, "native_mob_execution_step");
		UASSERT(lua_type(L, -1) == LUA_TFUNCTION);
		lua_pop(L, 1);

		const auto lease =
				fm_village_core::registry(L).acquire("town", "worker", 7, 300, {}, {}, 0);
		UASSERT(lease && lease->token == 1);

		const auto key = [L]() {
			lua_settop(L, 0);
			lua_pushliteral(L, "town");
			lua_pushliteral(L, "worker");
			lua_pushinteger(L, 7);
			lua_pushinteger(L, 1);
		};
		const auto step = [L, &key](double now, const char *movement) {
			key();
			lua_pushnumber(L, now);
			lua_pushstring(L, movement);
			UASSERT(ModApiFmMob::l_native_mob_execution_step(L) == 3);
		};
		step(0, "moving");
		UASSERT(std::string(lua_tostring(L, -3)) == "travel");
		UASSERT(lua_tonumber(L, -1) == 60);
		step(10, "arrived");
		UASSERT(std::string(lua_tostring(L, -3)) == "work");
		UASSERT(lua_tointeger(L, -2) == 1 && lua_tonumber(L, -1) == 70);

		key();
		lua_pushinteger(L, 1);
		lua_pushliteral(L, "wait");
		lua_pushnumber(L, 10);
		UASSERT(ModApiFmMob::l_native_mob_execution_finish(L) == 3);
		UASSERT(std::string(lua_tostring(L, -3)) == "wait");

		key();
		lua_pushnumber(L, 20);
		UASSERT(ModApiFmMob::l_native_mob_execution_retarget(L) == 1);
		UASSERT(lua_toboolean(L, -1));
		step(20, "moving");
		UASSERT(std::string(lua_tostring(L, -3)) == "travel");
		UASSERT(lua_tonumber(L, -1) == 80);

		lua_settop(L, 0);
		lua_pushliteral(L, "town");
		lua_newtable(L);
		lua_newtable(L);
		put_text(L, "resident", "worker");
		put_number(L, "token", 1);
		put_number(L, "expires", 300);
		lua_rawseti(L, 2, 7);
		lua_pushliteral(L, "worker");
		lua_pushinteger(L, 7);
		lua_pushinteger(L, 1);
		lua_pushnumber(L, 30);
		UASSERT(ModApiFmMob::l_native_mob_release_lease(L) == 1);
		UASSERT(lua_toboolean(L, -1));
		key();
		UASSERT(ModApiFmMob::l_native_mob_execution_forget(L) == 1);
		UASSERT(!lua_toboolean(L, -1));
		step(30, "moving");
		UASSERT(std::string(lua_tostring(L, -3)) == "lost");
	}

	void testExecutionLifecycle()
	{
		LeaseBook leases;
		UASSERT(leases.acquire("town", "alice", 7, 300, {}, {}, 0));
		ExecutionBook work(leases);
		UASSERT(work.step("town", "alice", 7, 1, 0, false, true).command ==
				ExecutionCommand::Travel);
		auto decision = work.step("town", "alice", 7, 1, 10, true, false);
		UASSERT(decision.command == ExecutionCommand::Work);
		UASSERT(decision.receipt == 1 && decision.deadline == 70);
		decision = work.step("town", "alice", 7, 1, 11, true, false);
		UASSERT(decision.command == ExecutionCommand::Work && decision.receipt == 2);
		UASSERT(work.finish("town", "alice", 7, 1, 2, HandlerResult::Wait, 11).command ==
				ExecutionCommand::Wait);

		// A handler may retarget and then return wait with its current receipt.
		UASSERT(work.retarget("town", "alice", 7, 1, 20));
		UASSERT(work.finish("town", "alice", 7, 1, 2, HandlerResult::Wait, 20).command ==
				ExecutionCommand::Wait);
		UASSERT(work.step("town", "alice", 7, 1, 20, false, true).command ==
				ExecutionCommand::Travel);
		decision = work.step("town", "alice", 7, 1, 25, true, false);
		UASSERT(decision.command == ExecutionCommand::Work && decision.receipt == 3);
		UASSERT(work.finish("town", "alice", 7, 1, 1, HandlerResult::Done, 25).command ==
				ExecutionCommand::Lost);
		UASSERT(work.finish("town", "alice", 7, 1, 3, HandlerResult::Done, 25).command ==
				ExecutionCommand::Done);
		UASSERT(work.finish("town", "alice", 7, 1, 3, HandlerResult::Done, 25).command ==
				ExecutionCommand::Lost);
		UASSERT(work.step("town", "alice", 7, 1, 30, true, false).command ==
				ExecutionCommand::Done);
		UASSERT(!work.retarget("town", "alice", 7, 1, 30));
		UASSERT(leases.release("town", "alice", 7, 1, 30));
		UASSERT(work.forget("town", "alice", 7, 1));
		UASSERT(work.step("town", "alice", 7, 1, 30, true, false).command ==
				ExecutionCommand::Lost);
	}

	void testExecutionBounds()
	{
		LeaseBook leases;
		UASSERT(leases.acquire("town", "alice", 7, 300, {}, {}, 0));
		ExecutionBook work(leases);
		UASSERT(work.step("town", "alice", 7, 1, 0, false, true).deadline == 60);
		UASSERT(work.step("town", "alice", 7, 1, 60, false, true).command ==
				ExecutionCommand::Travel);
		UASSERT(work.step("town", "alice", 7, 1, 60.1, false, true).command ==
				ExecutionCommand::Release);
		UASSERT(work.step("town", "alice", 7, 1, 61, true, false).command ==
				ExecutionCommand::Release);

		LeaseBook independent_leases;
		UASSERT(independent_leases.acquire("town", "alice", 1, 300, {}, {}, 0));
		UASSERT(independent_leases.acquire("town", "bob", 2, 300, {}, {}, 0));
		ExecutionBook independent(independent_leases);
		UASSERT(independent.step("town", "alice", 1, 1, 1, true, false).receipt == 1);
		UASSERT(independent.step("town", "bob", 2, 2, 1, true, false).receipt == 1);
		UASSERT(independent.finish("town", "bob", 2, 1, 1, HandlerResult::Done, 1)
						.command == ExecutionCommand::Lost);
		UASSERT(independent.step("town", "bob", 2, 2, 61, true, false).command ==
				ExecutionCommand::Work);
		UASSERT(independent.step("town", "alice", 1, 1, 61.1, true, false).command ==
				ExecutionCommand::Release);

		LeaseBook bounded_leases;
		ExecutionBook bounded(bounded_leases);
		for (std::int64_t i = 1; i <= 128; ++i) {
			const auto resident = "worker_" + std::to_string(i);
			UASSERT(bounded_leases.acquire("town", resident, i, 300, {}, {}, 0));
			UASSERT(bounded.step("town", resident, i, i, 0, false, true).command ==
					ExecutionCommand::Travel);
		}
		UASSERT(bounded.resident_count("town") == 128);
		UASSERT(bounded_leases.synchronize("town", {}, 1));
		bounded.prune_village("town", 1);
		UASSERT(bounded.resident_count("town") == 0);
	}
};

static TestFmVillageCore g_test_instance;
