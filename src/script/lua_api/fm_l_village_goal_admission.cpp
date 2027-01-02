// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_admit_goal_jobs(lua_State *L)
{
	luaL_checkstack(L, 24, "native goal job admission stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	const int base = lua_gettop(L);
	auto fail = [&](const std::string &message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	const double requested_budget = lua_isnumber(L, 4) ? lua_tonumber(L, 4) : 4.0;
	const double normalized_budget =
			std::isfinite(requested_budget) ? std::floor(requested_budget) : 4.0;
	const lua_Integer budget =
			static_cast<lua_Integer>(std::clamp(normalized_budget, 1.0, 32.0));
	const char *id_text = lua_tostring(L, 2);
	const char *goal_key_text = lua_tostring(L, 3);
	const std::string village_id = id_text ? id_text : "";
	const std::string goal_key = goal_key_text ? goal_key_text : "";
	lua_getfield(L, 1, "_load");
	if (!lua_isfunction(L, -1))
		return fail("village storage is unavailable");
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
		return fail("unknown village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "goals");
	if (!lua_istable(L, -1))
		return fail("unknown goal");
	const int goals = absolute_index(L, -1);
	lua_pushlstring(L, goal_key.data(), goal_key.size());
	lua_gettable(L, goals);
	if (!lua_istable(L, -1))
		return fail("unknown goal");
	const int goal = absolute_index(L, -1);
	lua_getfield(L, goal, "steps");
	if (!lua_istable(L, -1))
		return fail("goal steps are unavailable");
	const int steps = absolute_index(L, -1);
	lua_getfield(L, village, "jobs");
	const int jobs = lua_istable(L, -1) ? absolute_index(L, -1) : 0;
	lua_getfield(L, goal, "priority");
	const double goal_priority =
			lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, goal, "revision");
	const lua_Number goal_revision = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);

	std::vector<std::string> ordered;
	lua_pushnil(L);
	while (lua_next(L, steps) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING) {
			const char *key = lua_tostring(L, -2);
			if (key)
				ordered.emplace_back(key);
		}
		lua_pop(L, 1);
	}
	std::sort(ordered.begin(), ordered.end());
	std::map<std::string, std::pair<bool, std::string>> blocker_changes;
	auto set_blocker = [&](const std::string &step_key, int step,
							   const std::string *blocker) {
		lua_getfield(L, step, "blocker");
		const bool old_is_string = lua_type(L, -1) == LUA_TSTRING;
		const char *old_text = old_is_string ? lua_tostring(L, -1) : nullptr;
		const std::string old_value = old_text ? old_text : "";
		const bool same =
				blocker ? old_is_string && old_value == *blocker : lua_isnil(L, -1);
		lua_pop(L, 1);
		if (same)
			return;
		blocker_changes[step_key] = {blocker != nullptr, blocker ? *blocker : ""};
		if (blocker)
			lua_pushlstring(L, blocker->data(), blocker->size());
		else
			lua_pushnil(L);
		lua_setfield(L, step, "blocker");
	};
	auto save_goals = [&]() {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_set_village_fields");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushlstring(L, village_id.data(), village_id.size());
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, goals);
		lua_setfield(L, -2, "goals");
		const bool called = lua_pcall(L, 2, 1, 0) == 0;
		const bool saved = called && lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return saved;
	};

	lua_Integer admitted = 0;
	for (const std::string &step_key : ordered) {
		if (admitted >= budget)
			break;
		lua_pushlstring(L, step_key.data(), step_key.size());
		lua_gettable(L, steps);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int step = absolute_index(L, -1);
		lua_getfield(L, step, "status");
		const char *status_text = lua_tostring(L, -1);
		const std::string status = status_text ? status_text : "";
		lua_pop(L, 1);
		if (status == "queued") {
			lua_getfield(L, step, "job_id");
			const lua_Integer job_id = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
			lua_pop(L, 1);
			bool exists = false;
			if (jobs && job_id > 0) {
				const std::size_t job_count = lua_objlen(L, jobs);
				for (std::size_t index = 1; index <= job_count; ++index) {
					lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
					if (lua_istable(L, -1)) {
						lua_getfield(L, -1, "id");
						const bool matches =
								lua_isnumber(L, -1) && lua_tointeger(L, -1) == job_id;
						lua_pop(L, 1);
						exists = matches;
					}
					lua_pop(L, 1);
					if (exists)
						break;
				}
			}
			if (!exists) {
				lua_pushliteral(L, "planned");
				lua_setfield(L, step, "status");
				lua_pushnil(L);
				lua_setfield(L, step, "job_id");
			}
			lua_getfield(L, step, "status");
			const char *updated_status = lua_tostring(L, -1);
			const bool planned =
					updated_status && std::strcmp(updated_status, "planned") == 0;
			lua_pop(L, 1);
			if (!planned) {
				lua_pop(L, 1);
				continue;
			}
		}
		if (status != "planned" && status != "queued") {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, step, "status");
		const char *current_status = lua_tostring(L, -1);
		const bool planned =
				current_status && std::strcmp(current_status, "planned") == 0;
		lua_pop(L, 1);
		if (!planned) {
			lua_pop(L, 1);
			continue;
		}

		std::vector<lua_Integer> prerequisite_ids;
		std::string blocked_reason;
		lua_getfield(L, step, "plan_blocker");
		const bool initially_ready = lua_isnil(L, -1);
		if (!initially_ready && lua_type(L, -1) == LUA_TSTRING)
			blocked_reason = lua_tostring(L, -1);
		else if (!initially_ready)
			blocked_reason = "goal step is blocked";
		lua_pop(L, 1);
		bool ready = initially_ready;
		lua_getfield(L, step, "depends_on");
		if (ready && lua_istable(L, -1)) {
			const std::size_t dependency_count = lua_objlen(L, -1);
			const int dependencies = absolute_index(L, -1);
			for (std::size_t index = 1; index <= dependency_count; ++index) {
				lua_rawgeti(L, dependencies, static_cast<lua_Integer>(index));
				const char *dependency_text = lua_tostring(L, -1);
				const std::string dependency_key = dependency_text ? dependency_text : "";
				lua_pop(L, 1);
				lua_pushlstring(L, dependency_key.data(), dependency_key.size());
				lua_gettable(L, steps);
				if (!lua_istable(L, -1)) {
					ready = false;
					blocked_reason = "goal prerequisite is missing: " + dependency_key;
					lua_pop(L, 1);
					break;
				}
				const int dependency = absolute_index(L, -1);
				lua_getfield(L, dependency, "status");
				const char *dependency_status_text = lua_tostring(L, -1);
				const std::string dependency_status =
						dependency_status_text ? dependency_status_text : "";
				lua_pop(L, 1);
				if (dependency_status == "queued") {
					lua_getfield(L, dependency, "job_id");
					const lua_Integer dependency_id =
							lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
					lua_pop(L, 1);
					if (dependency_id > 0)
						prerequisite_ids.push_back(dependency_id);
					else {
						ready = false;
						blocked_reason =
								"waiting for goal prerequisite: " + dependency_key;
					}
				} else if (dependency_status != "complete") {
					ready = false;
					blocked_reason = "waiting for goal prerequisite: " + dependency_key;
				}
				lua_pop(L, 1);
				if (!ready)
					break;
			}
		}
		lua_pop(L, 1);
		std::vector<lua_Integer> dependencies;
		std::set<lua_Integer> seen;
		int job = 0;
		if (ready) {
			lua_getfield(L, step, "action");
			const int action = absolute_index(L, -1);
			lua_getfield(L, 1, "_copy");
			if (!lua_isfunction(L, -1)) {
				lua_pop(L, 2);
				lua_pop(L, 1);
				return fail("goal action copy is unavailable");
			}
			lua_pushvalue(L, action);
			if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
				lua_pop(L, 2);
				lua_pop(L, 1);
				return fail("could not copy goal action");
			}
			lua_remove(L, action);
			job = absolute_index(L, -1);
			lua_getfield(L, job, "priority");
			const double job_priority = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			lua_pushnumber(L, std::max(job_priority, goal_priority));
			lua_setfield(L, job, "priority");
			lua_pushlstring(L, goal_key.data(), goal_key.size());
			lua_setfield(L, job, "goal_key");
			lua_pushlstring(L, step_key.data(), step_key.size());
			lua_setfield(L, job, "goal_step");
			lua_pushnumber(L, goal_revision);
			lua_setfield(L, job, "goal_revision");
			lua_getfield(L, step, "revision");
			lua_pushnumber(L, lua_isnumber(L, -1) ? lua_tonumber(L, -1) : goal_revision);
			lua_remove(L, -2);
			lua_setfield(L, job, "goal_step_revision");
			lua_getfield(L, job, "depends_on");
			if (lua_istable(L, -1)) {
				const std::size_t count = lua_objlen(L, -1);
				const int existing = absolute_index(L, -1);
				for (std::size_t index = 1; index <= count; ++index) {
					lua_rawgeti(L, existing, static_cast<lua_Integer>(index));
					if (lua_isnumber(L, -1)) {
						const lua_Integer dependency = lua_tointeger(L, -1);
						if (dependency > 0 && seen.insert(dependency).second)
							dependencies.push_back(dependency);
					}
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
			for (lua_Integer dependency : prerequisite_ids)
				if (seen.insert(dependency).second)
					dependencies.push_back(dependency);
			if (dependencies.size() > 16) {
				ready = false;
				blocked_reason = "waiting for prerequisite jobs to finish (limit 16)";
			}
		}
		if (ready) {
			set_blocker(step_key, step, nullptr);
			if (!dependencies.empty()) {
				lua_createtable(L, static_cast<int>(dependencies.size()), 0);
				for (std::size_t index = 0; index < dependencies.size(); ++index) {
					lua_pushinteger(L, dependencies[index]);
					lua_rawseti(L, -2, static_cast<int>(index + 1));
				}
				lua_setfield(L, job, "depends_on");
			}
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_village_store_append_job");
			lua_remove(L, -2);
			if (!lua_isfunction(L, -1)) {
				lua_pop(L, 2);
				return fail("native village job storage is unavailable");
			}
			lua_pushlstring(L, village_id.data(), village_id.size());
			lua_pushvalue(L, job);
			if (lua_pcall(L, 2, 2, 0) != 0) {
				lua_pop(L, 2);
				return fail("could not append admitted goal job");
			}
			if (lua_isnil(L, -2)) {
				const char *error_text = lua_tostring(L, -1);
				const std::string error =
						error_text ? error_text : "could not append admitted goal job";
				return fail(error);
			}
			const lua_Integer job_id = lua_tointeger(L, -2);
			lua_pop(L, 2);
			lua_pushliteral(L, "queued");
			lua_setfield(L, step, "status");
			lua_pushinteger(L, job_id);
			lua_setfield(L, step, "job_id");
			if (!save_goals())
				return fail("could not save admitted goal job");
			++admitted;
		} else {
			set_blocker(step_key, step, &blocked_reason);
		}
		lua_settop(L, base + 5);
	}
	if (!blocker_changes.empty() && !save_goals())
		return fail("could not save goal admission blockers");
	lua_settop(L, base);
	lua_pushinteger(L, admitted);
	return 1;
}
