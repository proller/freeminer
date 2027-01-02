// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_reconcile_goals(lua_State *L)
{
	luaL_checkstack(L, 24, "native goal reconciliation scheduler stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto load_view = [&]() {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_fields");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, 2);
			lua_createtable(L, 1, 0);
			lua_pushliteral(L, "goals");
			lua_rawseti(L, -2, 1);
			if (lua_pcall(L, 2, 1, 0) != 0) {
				lua_pop(L, 1);
				lua_pushnil(L);
			}
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
		if (lua_istable(L, -1))
			return true;
		lua_pop(L, 1);
		lua_getfield(L, 1, "_load");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return false;
		}
		lua_pushvalue(L, 2);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return false;
		}
		return lua_istable(L, -1);
	};
	auto stringify = [&](int index) {
		index = absolute_index(L, index);
		if (lua_type(L, index) == LUA_TSTRING)
			return std::string(lua_tostring(L, index), lua_objlen(L, index));
		lua_getglobal(L, "tostring");
		lua_pushvalue(L, index);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 1);
			return std::string("unknown error");
		}
		size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		const std::string result = text ? std::string(text, length) : std::string();
		lua_pop(L, 1);
		return result;
	};
	auto log_diagnostic = [&](const char *event, const std::string &key,
								  const std::string &reason) {
		const int log_base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "log");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, log_base);
			return;
		}
		double now = 0.0;
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "get_gametime");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			if (lua_pcall(L, 0, 1, 0) == 0 && lua_isnumber(L, -1))
				now = lua_tonumber(L, -1);
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		const int diagnostic_times =
				push_registry_table(L, "freeminer_village_goal_diagnostic_log_after");
		const std::string throttle_key =
				std::string(event) + ":" + stringify(2) + ":" + key;
		lua_getfield(L, diagnostic_times, throttle_key.c_str());
		const double after = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (now < after) {
			lua_settop(L, log_base);
			return;
		}
		lua_pushnumber(L, now + 60.0);
		lua_setfield(L, diagnostic_times, throttle_key.c_str());
		lua_remove(L, diagnostic_times);
		const std::string message = "[fm_villagers] event=" + std::string(event) +
									" village=" + stringify(2) + " goal=" + key +
									" reason=" + reason;
		lua_pushliteral(L, "action");
		lua_pushlstring(L, message.data(), message.size());
		if (lua_pcall(L, 2, 0, 0) != 0)
			lua_pop(L, 1);
		lua_settop(L, log_base);
	};
	const double requested_budget = lua_isnumber(L, 3) ? lua_tonumber(L, 3) : 8.0;
	const double bounded_budget =
			std::isfinite(requested_budget)
					? std::max(1.0, std::min(256.0, std::floor(requested_budget)))
					: 8.0;
	const int remaining = static_cast<int>(bounded_budget);
	if (!load_view() || !lua_istable(L, -1))
		return fail("unknown village");
	const int initial_view = absolute_index(L, -1);
	lua_getfield(L, initial_view, "goals");
	std::vector<std::string> keys;
	if (lua_istable(L, -1)) {
		const int goals = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, goals) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING) {
				size_t length = 0;
				const char *key = lua_tolstring(L, -2, &length);
				if (key)
					keys.emplace_back(key, length);
			}
			lua_pop(L, 1);
		}
	}
	std::sort(keys.begin(), keys.end());
	const int admission_budget = std::min(32, remaining);
	int total = 0;
	int processed = 0;
	for (const std::string &key : keys) {
		if (processed >= remaining)
			break;
		lua_settop(L, base);
		if (!load_view() || !lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int view = absolute_index(L, -1);
		lua_getfield(L, view, "goals");
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			continue;
		}
		const int goals = absolute_index(L, -1);
		lua_pushlstring(L, key.data(), key.size());
		lua_gettable(L, goals);
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			continue;
		}
		const int goal = absolute_index(L, -1);
		lua_getfield(L, goal, "kind");
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_settop(L, base);
			continue;
		}
		const int kind = absolute_index(L, -1);
		lua_getfield(L, 1, "_goal_planners");
		bool has_planner = false;
		if (lua_istable(L, -1)) {
			const int planners = absolute_index(L, -1);
			lua_pushvalue(L, kind);
			lua_gettable(L, planners);
			has_planner = lua_isfunction(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (!has_planner) {
			lua_settop(L, base);
			continue;
		}
		++processed;
		lua_getfield(L, 1, "reconcile_goal");
		if (!lua_isfunction(L, -1)) {
			log_diagnostic(
					"goal_reconcile_blocked", key, "goal reconciler is unavailable");
			lua_settop(L, base);
			continue;
		}
		lua_pushvalue(L, 2);
		lua_pushlstring(L, key.data(), key.size());
		lua_pushinteger(L, remaining);
		if (lua_pcall(L, 3, 2, 0) != 0) {
			const std::string reason = stringify(-1);
			log_diagnostic("goal_reconcile_blocked", key, reason);
			lua_settop(L, base);
			continue;
		}
		if (!lua_istable(L, -2)) {
			const std::string reason = lua_toboolean(L, -1)
											   ? stringify(-1)
											   : "planner returned no reconciled goal";
			log_diagnostic("goal_reconcile_blocked", key, reason);
			lua_settop(L, base);
			continue;
		}
		const int available = admission_budget - total;
		if (available <= 0) {
			lua_settop(L, base);
			continue;
		}
		lua_getfield(L, 1, "_goal_admissions");
		bool custom_admission = false;
		if (lua_istable(L, -1)) {
			const int admissions = absolute_index(L, -1);
			lua_pushvalue(L, kind);
			lua_gettable(L, admissions);
			custom_admission = lua_isfunction(L, -1);
		} else {
			lua_pushnil(L);
		}
		if (!custom_admission) {
			lua_pop(L, 2);
			lua_getfield(L, 1, "admit_goal_jobs");
		}
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, base);
			continue;
		}
		lua_pushvalue(L, 2);
		lua_pushlstring(L, key.data(), key.size());
		lua_pushinteger(L, std::min(4, available));
		if (lua_pcall(L, 3, 2, 0) != 0) {
			const std::string reason = stringify(-1);
			log_diagnostic("goal_admission_blocked", key, reason);
		} else if (lua_type(L, -2) == LUA_TNUMBER && lua_tonumber(L, -2) > 0.0) {
			total += std::min(available, static_cast<int>(lua_tonumber(L, -2)));
		} else if (lua_toboolean(L, -1)) {
			log_diagnostic("goal_admission_blocked", key, stringify(-1));
		}
		lua_settop(L, base);
	}
	lua_settop(L, base);
	lua_pushinteger(L, total);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_explain_goal(lua_State *L)
{
	luaL_checkstack(L, 20, "native goal explanation stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto copy_value = [&](int index) {
		index = absolute_index(L, index);
		lua_getfield(L, 1, "_copy");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, index);
		return lua_pcall(L, 1, 1, 0) == 0;
	};
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_fields");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 2);
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "goals");
		lua_rawseti(L, -2, 1);
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, 1, "_load");
		if (!lua_isfunction(L, -1))
			return fail("unknown goal");
		lua_pushvalue(L, 2);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return fail("unknown goal");
	}
	if (!lua_istable(L, -1))
		return fail("unknown goal");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "goals");
	if (!lua_istable(L, -1))
		return fail("unknown goal");
	const int goals = absolute_index(L, -1);
	lua_pushvalue(L, 3);
	lua_gettable(L, goals);
	if (!lua_istable(L, -1))
		return fail("unknown goal");
	const int goal = absolute_index(L, -1);
	lua_createtable(L, 0, 9);
	const int result = absolute_index(L, -1);
	for (const char *field :
			{"key", "kind", "revision", "priority", "phase", "blocker", "owner"}) {
		lua_getfield(L, goal, field);
		lua_setfield(L, result, field);
	}
	lua_getfield(L, goal, "desired");
	if (!copy_value(-1))
		return fail("could not copy goal summary");
	lua_remove(L, -2);
	lua_setfield(L, result, "desired");
	lua_getfield(L, goal, "steps");
	std::vector<std::string> step_keys;
	if (lua_istable(L, -1)) {
		const int steps = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, steps) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING) {
				size_t length = 0;
				const char *text = lua_tolstring(L, -2, &length);
				if (text)
					step_keys.emplace_back(text, length);
			}
			lua_pop(L, 1);
		}
	} else {
		lua_pop(L, 1);
	}
	std::sort(step_keys.begin(), step_keys.end());
	lua_createtable(L, static_cast<int>(step_keys.size()), 0);
	const int summaries = absolute_index(L, -1);
	for (std::size_t index = 0; index < step_keys.size(); ++index) {
		const std::string &step_key = step_keys[index];
		lua_getfield(L, goal, "steps");
		const int steps = absolute_index(L, -1);
		lua_pushlstring(L, step_key.data(), step_key.size());
		lua_gettable(L, steps);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		const int source = absolute_index(L, -1);
		lua_createtable(L, 0, 6);
		const int summary = absolute_index(L, -1);
		for (const char *field : {"key", "status", "job_id", "blocker"}) {
			lua_getfield(L, source, field);
			lua_setfield(L, summary, field);
		}
		for (const char *field : {"depends_on", "receipt"}) {
			lua_getfield(L, source, field);
			if (!copy_value(-1))
				return fail("could not copy goal summary");
			lua_remove(L, -2);
			lua_setfield(L, summary, field);
		}
		lua_rawseti(L, summaries, static_cast<lua_Integer>(index + 1));
		lua_pop(L, 2);
	}
	lua_pushvalue(L, summaries);
	lua_setfield(L, result, "steps");
	lua_pushvalue(L, result);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_plan_sector_goal(lua_State *L)
{
	luaL_checkstack(L, 24, "native sector goal plan stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	lua_getfield(L, 3, "desired");
	if (!lua_istable(L, -1))
		return fail("authorized sector is missing");
	const int desired = absolute_index(L, -1);
	lua_getfield(L, desired, "sector");
	const int sector_id = absolute_index(L, -1);
	lua_getfield(L, 2, "sectors");
	if (!lua_istable(L, -1))
		return fail("authorized sector is missing");
	const int sectors = absolute_index(L, -1);
	lua_pushvalue(L, sector_id);
	lua_gettable(L, sectors);
	if (!lua_istable(L, -1))
		return fail("authorized sector is missing");
	const int sector = absolute_index(L, -1);
	lua_getfield(L, 1, "_sector_goal_data");
	if (!lua_istable(L, -1))
		return fail("sector goal data is unavailable");
	const int data = absolute_index(L, -1);
	auto call_receipt = [&](const char *name, int *receipt, int *error) {
		lua_getfield(L, data, name);
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, 2);
		lua_pushvalue(L, sector);
		if (lua_pcall(L, 2, 2, 0) != 0)
			return false;
		*receipt = absolute_index(L, -2);
		*error = absolute_index(L, -1);
		return true;
	};
	int road = 0;
	int road_error = 0;
	if (!call_receipt("road_receipt", &road, &road_error))
		return fail("sector road receipt lookup failed");
	const bool has_road = lua_toboolean(L, road) != 0;
	int houses = 0;
	int house_error = 0;
	if (has_road) {
		if (!call_receipt("houses_receipt", &houses, &house_error))
			return fail("sector house receipt lookup failed");
	} else {
		lua_pushnil(L);
		houses = absolute_index(L, -1);
		lua_pushnil(L);
		house_error = absolute_index(L, -1);
	}
	const bool has_houses = lua_toboolean(L, houses) != 0;
	lua_getfield(L, 2, "residents");
	double residents = 0.0;
	if (lua_istable(L, -1)) {
		const int resident_table = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, resident_table) != 0) {
			residents += 1.0;
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, desired, "population_target");
	const double population =
			lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : residents;
	lua_pop(L, 1);
	const bool complete = has_road && has_houses && residents >= population;
	lua_createtable(L, 0, 5);
	const int recruit = absolute_index(L, -1);
	if (complete) {
		lua_pushboolean(L, true);
		lua_setfield(L, recruit, "verified");
		lua_pushliteral(L, "verified_population");
		lua_setfield(L, recruit, "kind");
		lua_getfield(L, sector, "id");
		lua_setfield(L, recruit, "sector");
		lua_pushnumber(L, residents);
		lua_setfield(L, recruit, "count");
		lua_pushnumber(L, population);
		lua_setfield(L, recruit, "target");
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	const int recruit_receipt = absolute_index(L, -1);
	const char *phase = !has_road	  ? "access"
						: !has_houses ? "housing"
						: !complete	  ? "recruitment"
									  : "complete";
	lua_createtable(L, 3, 3);
	const int plan = absolute_index(L, -1);
	lua_pushstring(L, phase);
	lua_setfield(L, plan, "phase");
	lua_pushboolean(L, complete);
	lua_setfield(L, plan, "complete");
	if (!has_road && lua_toboolean(L, road_error))
		lua_pushvalue(L, road_error);
	else if (!has_houses && lua_toboolean(L, house_error))
		lua_pushvalue(L, house_error);
	else
		lua_pushnil(L);
	lua_setfield(L, plan, "blocker");
	lua_createtable(L, 3, 0);
	const int steps = absolute_index(L, -1);
	auto make_step = [&](int index, const char *key, bool step_complete, bool invalid,
							 int receipt, int blocker, const char *dependency) {
		lua_createtable(L, 0, 8);
		const int step = absolute_index(L, -1);
		lua_pushstring(L, key);
		lua_setfield(L, step, "key");
		lua_pushinteger(L, 1);
		lua_setfield(L, step, "revision");
		lua_pushboolean(L, step_complete);
		lua_setfield(L, step, "complete");
		lua_pushboolean(L, invalid);
		lua_setfield(L, step, "invalid");
		lua_pushvalue(L, receipt);
		lua_setfield(L, step, "receipt");
		if (blocker > 0 && lua_toboolean(L, blocker))
			lua_pushvalue(L, blocker);
		else
			lua_pushnil(L);
		lua_setfield(L, step, "blocker");
		if (dependency) {
			lua_createtable(L, 1, 0);
			lua_pushstring(L, dependency);
			lua_rawseti(L, -2, 1);
		} else {
			lua_newtable(L);
		}
		lua_setfield(L, step, "depends_on");
		lua_createtable(L, 0, 3);
		lua_pushliteral(L, "sector_observe");
		lua_setfield(L, -2, "kind");
		lua_getfield(L, sector, "anchor");
		lua_getfield(L, 1, "_copy");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, -2);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return false;
		lua_remove(L, -2);
		lua_setfield(L, -2, "target");
		lua_pushinteger(L, 75);
		lua_setfield(L, -2, "priority");
		lua_setfield(L, step, "action");
		lua_rawseti(L, steps, index);
		return true;
	};
	if (!make_step(1, "road", has_road, !has_road, road, road_error, nullptr))
		return fail("could not copy sector goal plan");
	int house_blocker = lua_toboolean(L, house_error) ? house_error : road_error;
	if (!make_step(2, "houses", has_houses, !has_road || !has_houses, houses,
				house_blocker, "road"))
		return fail("could not copy sector goal plan");
	int recruit_blocker = 0;
	if (!complete) {
		if (!has_houses && lua_toboolean(L, house_error))
			recruit_blocker = house_error;
		else if (!has_houses && lua_toboolean(L, road_error))
			recruit_blocker = road_error;
	}
	if (!make_step(3, "recruit", complete, !complete, recruit_receipt, recruit_blocker,
				"houses"))
		return fail("could not copy sector goal plan");
	if (!complete && !lua_toboolean(L, recruit_blocker)) {
		lua_rawgeti(L, steps, 3);
		lua_pushliteral(
				L, "waiting for vacant beds, healthy food and the recruitment cooldown");
		lua_setfield(L, -2, "blocker");
		lua_pop(L, 1);
	}
	lua_pushvalue(L, steps);
	lua_setfield(L, plan, "steps");
	lua_pushvalue(L, plan);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_ensure_sector_goals(lua_State *L)
{
	luaL_checkstack(L, 20, "native sector goal initialization stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const int base = lua_gettop(L);
	auto fail = [&](const std::string &message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_fields");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 2);
		lua_createtable(L, 4, 0);
		for (const char *field :
				{"population_cap", "residents", "sectors", "setup_actor"}) {
			lua_pushstring(L, field);
			lua_rawseti(L, -2, lua_objlen(L, -2) + 1);
		}
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, 1, "_load");
		if (!lua_isfunction(L, -1))
			return fail("unknown village");
		lua_pushvalue(L, 2);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return fail("unknown village");
	}
	if (!lua_istable(L, -1))
		return fail("unknown village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "sectors");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
		return 1;
	}
	const int sectors = absolute_index(L, -1);
	std::vector<std::string> ids;
	lua_pushnil(L);
	while (lua_next(L, sectors) != 0) {
		lua_getglobal(L, "tostring");
		lua_pushvalue(L, -3);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 2);
			return fail("invalid sector identifier");
		}
		size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		if (text)
			ids.emplace_back(text, length);
		lua_pop(L, 2);
	}
	std::sort(ids.begin(), ids.end());
	const int residents = [&]() {
		lua_getfield(L, village, "residents");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return 0;
		}
		const int table = absolute_index(L, -1);
		int count = 0;
		lua_pushnil(L);
		while (lua_next(L, table) != 0) {
			++count;
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		return count;
	}();
	for (const std::string &id : ids) {
		lua_pushlstring(L, id.data(), id.size());
		lua_gettable(L, sectors);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int sector = absolute_index(L, -1);
		lua_getfield(L, sector, "population_base");
		const double population = lua_type(L, -1) == LUA_TNUMBER
										  ? lua_tonumber(L, -1)
										  : static_cast<double>(residents);
		lua_pop(L, 1);
		lua_getfield(L, village, "population_cap");
		const double capacity = lua_toboolean(L, -1) ? lua_tonumber(L, -1) : 4.0;
		lua_pop(L, 1);
		lua_getfield(L, sector, "population_target");
		const double target = lua_type(L, -1) == LUA_TNUMBER
									  ? lua_tonumber(L, -1)
									  : std::min(capacity, population + 4.0);
		lua_pop(L, 1);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_upsert_goal");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1))
			return fail("native goal storage is unavailable");
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		const std::string key = "sector:" + id;
		lua_pushlstring(L, key.data(), key.size());
		lua_createtable(L, 0, 5);
		lua_pushliteral(L, "sector");
		lua_setfield(L, -2, "kind");
		lua_pushinteger(L, 1);
		lua_setfield(L, -2, "revision");
		lua_pushinteger(L, 75);
		lua_setfield(L, -2, "priority");
		lua_getfield(L, village, "setup_actor");
		lua_setfield(L, -2, "owner");
		lua_createtable(L, 0, 3);
		lua_pushlstring(L, id.data(), id.size());
		lua_setfield(L, -2, "sector");
		lua_pushnumber(L, population);
		lua_setfield(L, -2, "population_base");
		lua_pushnumber(L, target);
		lua_setfield(L, -2, "population_target");
		lua_setfield(L, -2, "desired");
		if (lua_pcall(L, 4, 2, 0) != 0) {
			const char *reason = lua_tostring(L, -1);
			return fail(reason ? reason : "could not save sector goal");
		}
		if (lua_isnil(L, -2)) {
			const char *reason = lua_tostring(L, -1);
			return fail(reason ? reason : "could not save sector goal");
		}
		lua_pop(L, 2);
		lua_pop(L, 1);
	}
	lua_pushinteger(L, static_cast<lua_Integer>(ids.size()));
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_sector_offsets(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (!lua_isboolean(L, 2))
		return luaL_error(L, "sector offset mode must be boolean");
	const bool housing = lua_toboolean(L, 2) != 0;
	lua_getfield(L, 1, "sectors");
	std::vector<std::string> ids;
	if (lua_istable(L, -1)) {
		const int sectors = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, sectors) != 0) {
			lua_getglobal(L, "tostring");
			lua_pushvalue(L, -3);
			if (lua_pcall(L, 1, 1, 0) != 0) {
				lua_pop(L, 2);
				lua_pushnil(L);
				return 1;
			}
			size_t length = 0;
			const char *id = lua_tolstring(L, -1, &length);
			if (id)
				ids.emplace_back(id, length);
			lua_pop(L, 2);
		}
	}
	std::sort(ids.begin(), ids.end());
	lua_getfield(L, 1, "meeting");
	const int meeting = absolute_index(L, -1);
	double meeting_x = 0.0, meeting_y = 0.0, meeting_z = 0.0;
	if (lua_istable(L, meeting)) {
		lua_getfield(L, meeting, "x");
		meeting_x = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, meeting, "y");
		meeting_y = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, meeting, "z");
		meeting_z = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	lua_getfield(L, 1, "sectors");
	const int sectors = absolute_index(L, -1);
	const std::size_t capacity = ids.size() * (housing ? 4 : 1);
	lua_createtable(L, static_cast<int>(capacity), 0);
	const int result = absolute_index(L, -1);
	lua_Integer result_index = 1;
	for (const std::string &id : ids) {
		lua_pushlstring(L, id.data(), id.size());
		lua_gettable(L, sectors);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int sector = absolute_index(L, -1);
		lua_getfield(L, sector, "anchor");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		const int anchor = absolute_index(L, -1);
		lua_getfield(L, anchor, "x");
		const double anchor_x = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, anchor, "z");
		const double anchor_z = lua_tonumber(L, -1);
		lua_pop(L, 1);
		const double relative_x = anchor_x - meeting_x;
		const double relative_z = anchor_z - meeting_z;
		if (!housing) {
			lua_createtable(L, 0, 2);
			lua_pushnumber(L, relative_x);
			lua_setfield(L, -2, "x");
			lua_pushnumber(L, relative_z);
			lua_setfield(L, -2, "z");
			lua_rawseti(L, result, result_index++);
		} else {
			const std::array<double, 2> x_offsets =
					anchor_x >= meeting_x ? std::array<double, 2>{-6.0, 2.0}
										  : std::array<double, 2>{2.0, -6.0};
			const std::array<double, 2> z_offsets =
					anchor_z >= meeting_z ? std::array<double, 2>{-6.0, 2.0}
										  : std::array<double, 2>{2.0, -6.0};
			for (double x_offset : x_offsets) {
				for (double z_offset : z_offsets) {
					lua_createtable(L, 0, 2);
					lua_pushnumber(L, relative_x + x_offset);
					lua_setfield(L, -2, "x");
					lua_pushnumber(L, relative_z + z_offset);
					lua_setfield(L, -2, "z");
					lua_rawseti(L, result, result_index++);
				}
			}
		}
		lua_pop(L, 2);
	}
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_sector_for_origin(lua_State *L)
{
	luaL_checkstack(L, 12, "native sector origin lookup stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (!lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 1, "_position");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int point = absolute_index(L, -1);
	lua_getfield(L, 2, "sectors");
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int sectors = absolute_index(L, -1);
	lua_pushnil(L);
	while (lua_next(L, sectors) != 0) {
		const int sector_id = absolute_index(L, -2);
		const int sector = absolute_index(L, -1);
		const bool requested_id_matches = lua_isnoneornil(L, 4) || !lua_toboolean(L, 4) ||
										  lua_rawequal(L, sector_id, 4) != 0;
		bool inside = false;
		if (requested_id_matches && lua_istable(L, sector)) {
			lua_getfield(L, sector, "boundary");
			if (lua_istable(L, -1)) {
				const int boundary = absolute_index(L, -1);
				lua_getfield(L, boundary, "min");
				const int minimum = absolute_index(L, -1);
				lua_getfield(L, boundary, "max");
				const int maximum = absolute_index(L, -1);
				inside = lua_istable(L, minimum) && lua_istable(L, maximum);
				if (inside) {
					for (const char *axis : {"x", "y", "z"}) {
						lua_getfield(L, point, axis);
						const double coordinate = lua_tonumber(L, -1);
						lua_pop(L, 1);
						lua_getfield(L, minimum, axis);
						const double low = lua_tonumber(L, -1);
						lua_pop(L, 1);
						lua_getfield(L, maximum, axis);
						const double high = lua_tonumber(L, -1);
						lua_pop(L, 1);
						if (!std::isfinite(coordinate) || !std::isfinite(low) ||
								!std::isfinite(high) || coordinate < low ||
								coordinate > high)
							inside = false;
					}
				}
			}
			lua_pop(L, 1);
		}
		if (inside) {
			lua_pushvalue(L, sector_id);
			lua_pushvalue(L, sector);
			return 2;
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_sector_plots(lua_State *L)
{
	luaL_checkstack(L, 16, "native sector plot selection stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const int base = lua_gettop(L);
	auto fail = [&]() {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	};
	lua_getfield(L, 1, "sectors");
	if (!lua_istable(L, -1))
		return fail();
	const int sectors = absolute_index(L, -1);
	std::vector<std::string> ids;
	lua_pushnil(L);
	while (lua_next(L, sectors) != 0) {
		lua_getglobal(L, "tostring");
		lua_pushvalue(L, -3);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 2);
			return fail();
		}
		size_t length = 0;
		const char *id = lua_tolstring(L, -1, &length);
		if (id)
			ids.emplace_back(id, length);
		lua_pop(L, 2);
	}
	std::sort(ids.begin(), ids.end());
	const std::string requested_id(lua_tostring(L, 2), lua_objlen(L, 2));
	const auto found = std::find(ids.begin(), ids.end(), requested_id);
	if (found == ids.end())
		return fail();
	const std::size_t offset_index =
			static_cast<std::size_t>(std::distance(ids.begin(), found)) * 4;
	lua_getfield(L, 1, "meeting");
	if (!lua_istable(L, -1))
		return fail();
	const int meeting = absolute_index(L, -1);
	lua_getfield(L, meeting, "x");
	const double meeting_x = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, meeting, "y");
	const double meeting_y = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, meeting, "z");
	const double meeting_z = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_village_sector_offsets);
	lua_pushvalue(L, 1);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
		return fail();
	const int offsets = absolute_index(L, -1);
	lua_createtable(L, 4, 0);
	const int result = absolute_index(L, -1);
	for (lua_Integer slot = 1; slot <= 4; ++slot) {
		lua_rawgeti(L, offsets, static_cast<lua_Integer>(offset_index) + slot);
		if (!lua_istable(L, -1))
			return fail();
		const int offset = absolute_index(L, -1);
		lua_getfield(L, offset, "x");
		const double x = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, offset, "z");
		const double z = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_createtable(L, 0, 2);
		lua_pushnumber(L, meeting_x + x);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, meeting_y);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, meeting_z + z);
		lua_setfield(L, -2, "z");
		const int origin = absolute_index(L, -1);
		lua_createtable(L, 0, 2);
		lua_pushinteger(L, slot);
		lua_setfield(L, -2, "slot");
		lua_pushvalue(L, origin);
		lua_setfield(L, -2, "origin");
		lua_rawseti(L, result, slot);
		lua_pop(L, 2);
	}
	lua_pushvalue(L, result);
	return 1;
}
