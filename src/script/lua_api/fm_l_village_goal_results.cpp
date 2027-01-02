// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_record_goal_result(lua_State *L)
{
	luaL_checkstack(L, 20, "native goal result recording stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checktype(L, 4, LUA_TSTRING);
	luaL_checknumber(L, 5);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushstring(L, message);
		return 2;
	};
	const double requested_revision = lua_tonumber(L, 5);
	if (!std::isfinite(requested_revision) ||
			std::floor(requested_revision) != requested_revision ||
			requested_revision < 1.0)
		return fail("goal result is stale or unverified");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("goal receipt serializer is unavailable");
	lua_pushvalue(L, 6);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING ||
			lua_objlen(L, -1) > 32768)
		return fail("goal result is stale or unverified");
	lua_pop(L, 1);
	lua_getfield(L, 1, "_load");
	if (!lua_isfunction(L, -1))
		return fail("village storage is unavailable");
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
		return fail("goal result is stale or unverified");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "goals");
	if (!lua_istable(L, -1))
		return fail("goal result is stale or unverified");
	const int goals = absolute_index(L, -1);
	lua_pushvalue(L, 3);
	lua_gettable(L, goals);
	if (!lua_istable(L, -1))
		return fail("goal result is stale or unverified");
	const int goal = absolute_index(L, -1);
	lua_getfield(L, goal, "revision");
	const bool goal_revision_matches =
			lua_isnumber(L, -1) && lua_tonumber(L, -1) == requested_revision;
	lua_pop(L, 1);
	lua_getfield(L, goal, "steps");
	if (!lua_istable(L, -1))
		return fail("goal result is stale or unverified");
	const int steps = absolute_index(L, -1);
	lua_pushvalue(L, 4);
	lua_gettable(L, steps);
	if (!lua_istable(L, -1))
		return fail("goal result is stale or unverified");
	const int step = absolute_index(L, -1);
	lua_getfield(L, step, "revision");
	const bool step_revision_matches =
			lua_isnumber(L, -1) && lua_tonumber(L, -1) == requested_revision;
	lua_pop(L, 1);
	if (!goal_revision_matches || !step_revision_matches)
		return fail("goal result is stale or unverified");
	lua_getfield(L, step, "depends_on");
	if (!lua_isnil(L, -1) && !lua_istable(L, -1))
		return fail("goal prerequisites are not complete");
	if (lua_istable(L, -1)) {
		const int dependencies = absolute_index(L, -1);
		const std::size_t count = lua_objlen(L, dependencies);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, dependencies, static_cast<lua_Integer>(index));
			if (lua_type(L, -1) != LUA_TSTRING) {
				lua_pop(L, 1);
				return fail("goal prerequisites are not complete");
			}
			lua_gettable(L, steps);
			bool complete = false;
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "status");
				const char *status = lua_tostring(L, -1);
				complete = status && std::strcmp(status, "complete") == 0;
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
			if (!complete)
				return fail("goal prerequisites are not complete");
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, step, "job_id");
	const bool has_job_id = !lua_isnil(L, -1) && lua_toboolean(L, -1) != 0;
	const int job_id = absolute_index(L, -1);
	if (has_job_id) {
		lua_getfield(L, village, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absolute_index(L, -1);
			const std::size_t count = lua_objlen(L, jobs);
			for (std::size_t index = 1; index <= count; ++index) {
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				if (lua_istable(L, -1)) {
					lua_getfield(L, -1, "id");
					const bool matches = lua_rawequal(L, -1, job_id) != 0;
					lua_pop(L, 1);
					lua_pop(L, 1);
					if (matches)
						return fail("goal job is still pending");
				} else {
					lua_pop(L, 1);
				}
			}
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_getfield(L, 1, "_copy");
	if (!lua_isfunction(L, -1))
		return fail("goal receipt copy is unavailable");
	lua_pushvalue(L, 6);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return fail("could not copy goal receipt");
	const int receipt = absolute_index(L, -1);
	lua_pushliteral(L, "complete");
	lua_setfield(L, step, "status");
	lua_pushnil(L);
	lua_setfield(L, step, "job_id");
	lua_pushvalue(L, receipt);
	lua_setfield(L, step, "receipt");
	bool goal_complete = true;
	lua_pushnil(L);
	while (lua_next(L, steps) != 0) {
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "status");
			const char *status = lua_tostring(L, -1);
			const bool complete = status && std::strcmp(status, "complete") == 0;
			lua_pop(L, 1);
			if (!complete)
				goal_complete = false;
		} else {
			goal_complete = false;
		}
		lua_pop(L, 1);
	}
	if (goal_complete) {
		lua_pushliteral(L, "complete");
		lua_setfield(L, goal, "phase");
		lua_pushnil(L);
		lua_setfield(L, goal, "blocker");
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_set_village_fields");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("village storage is unavailable");
	lua_pushvalue(L, 2);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, goals);
	lua_setfield(L, -2, "goals");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1))
		return fail("could not save goal result");
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_apply_goal_job_result(lua_State *L)
{
	luaL_checkstack(L, 16, "native goal job result application stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	lua_getfield(L, 3, "goal_key");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int key = absolute_index(L, -1);
	lua_getfield(L, 3, "goal_step");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int step_key = absolute_index(L, -1);
	lua_getfield(L, 3, "goal_receipt");
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int receipt = absolute_index(L, -1);
	lua_getfield(L, receipt, "verified");
	const bool verified = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!verified) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 2, "goals");
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int goals = absolute_index(L, -1);
	lua_pushvalue(L, key);
	lua_gettable(L, goals);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int goal = absolute_index(L, -1);
	lua_getfield(L, goal, "steps");
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int steps = absolute_index(L, -1);
	lua_pushvalue(L, step_key);
	lua_gettable(L, steps);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int step = absolute_index(L, -1);
	lua_getfield(L, goal, "revision");
	lua_getfield(L, 3, "goal_revision");
	const bool goal_revision_matches = lua_rawequal(L, -1, -2) != 0;
	lua_pop(L, 2);
	lua_getfield(L, step, "revision");
	lua_getfield(L, 3, "goal_step_revision");
	const bool step_revision_matches = lua_rawequal(L, -1, -2) != 0;
	lua_pop(L, 2);
	lua_getfield(L, step, "job_id");
	lua_getfield(L, 3, "id");
	const bool job_id_matches = lua_rawequal(L, -1, -2) != 0;
	lua_pop(L, 2);
	if (!goal_revision_matches || !step_revision_matches || !job_id_matches) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, 7);
	const int change = absolute_index(L, -1);
	lua_pushvalue(L, goal);
	lua_setfield(L, change, "goal");
	lua_pushvalue(L, step);
	lua_setfield(L, change, "step");
	lua_getfield(L, step, "status");
	lua_setfield(L, change, "status");
	lua_getfield(L, step, "job_id");
	lua_setfield(L, change, "job_id");
	lua_getfield(L, step, "receipt");
	lua_setfield(L, change, "receipt");
	lua_getfield(L, goal, "phase");
	lua_setfield(L, change, "phase");
	lua_getfield(L, goal, "blocker");
	lua_setfield(L, change, "blocker");
	lua_getfield(L, 1, "_copy");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "goal receipt copy is unavailable");
	lua_pushvalue(L, receipt);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	const int copied_receipt = absolute_index(L, -1);
	lua_pushliteral(L, "complete");
	lua_setfield(L, step, "status");
	lua_pushnil(L);
	lua_setfield(L, step, "job_id");
	lua_pushvalue(L, copied_receipt);
	lua_setfield(L, step, "receipt");
	bool complete = true;
	lua_pushnil(L);
	while (lua_next(L, steps) != 0) {
		bool candidate_complete = false;
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "status");
			const char *status = lua_tostring(L, -1);
			candidate_complete = status && std::strcmp(status, "complete") == 0;
			lua_pop(L, 1);
		}
		if (!candidate_complete)
			complete = false;
		lua_pop(L, 1);
	}
	if (complete) {
		lua_pushliteral(L, "complete");
		lua_setfield(L, goal, "phase");
		lua_pushnil(L);
		lua_setfield(L, goal, "blocker");
	}
	lua_pushvalue(L, change);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_restore_goal_job_result(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "step");
	if (!lua_istable(L, -1))
		return 0;
	const int step = absolute_index(L, -1);
	lua_getfield(L, 1, "status");
	lua_setfield(L, step, "status");
	lua_getfield(L, 1, "job_id");
	lua_setfield(L, step, "job_id");
	lua_getfield(L, 1, "receipt");
	lua_setfield(L, step, "receipt");
	lua_getfield(L, 1, "goal");
	if (lua_istable(L, -1)) {
		const int goal = absolute_index(L, -1);
		lua_getfield(L, 1, "phase");
		lua_setfield(L, goal, "phase");
		lua_getfield(L, 1, "blocker");
		lua_setfield(L, goal, "blocker");
	}
	return 0;
}

int ModApiFmVillagePlanning::l_native_village_mark_goal_job_queued(lua_State *L)
{
	luaL_checkstack(L, 16, "native goal job queue marking stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	lua_getfield(L, 3, "goal_key");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, 3, "goal_step");
		const bool has_goal_step = !lua_isnil(L, -1) && lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!has_goal_step) {
			lua_pushnil(L);
			return 1;
		}
		lua_getfield(L, 3, "goal_key");
	}
	const int key = absolute_index(L, -1);
	lua_getfield(L, 3, "goal_step");
	const int step_key = absolute_index(L, -1);
	lua_getfield(L, 2, "goals");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "goal step is unavailable");
		return 2;
	}
	const int goals = absolute_index(L, -1);
	lua_pushvalue(L, key);
	lua_gettable(L, goals);
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "goal step is unavailable");
		return 2;
	}
	const int goal = absolute_index(L, -1);
	lua_getfield(L, goal, "steps");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "goal step is unavailable");
		return 2;
	}
	const int steps = absolute_index(L, -1);
	lua_pushvalue(L, step_key);
	lua_gettable(L, steps);
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "goal step is unavailable");
		return 2;
	}
	const int step = absolute_index(L, -1);
	lua_getfield(L, goal, "revision");
	lua_getfield(L, 3, "goal_revision");
	const bool goal_revision_matches = lua_rawequal(L, -1, -2) != 0;
	lua_pop(L, 2);
	lua_getfield(L, step, "revision");
	lua_getfield(L, 3, "goal_step_revision");
	const bool step_revision_matches = lua_rawequal(L, -1, -2) != 0;
	lua_pop(L, 2);
	lua_getfield(L, step, "status");
	const char *status_text = lua_tostring(L, -1);
	const bool is_planned = status_text && std::strcmp(status_text, "planned") == 0;
	lua_pop(L, 1);
	if (!goal_revision_matches || !step_revision_matches || !is_planned) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "goal step is unavailable");
		return 2;
	}
	lua_createtable(L, 0, 5);
	const int change = absolute_index(L, -1);
	lua_pushvalue(L, goal);
	lua_setfield(L, change, "goal");
	lua_pushvalue(L, step);
	lua_setfield(L, change, "step");
	lua_getfield(L, step, "status");
	lua_setfield(L, change, "status");
	lua_getfield(L, step, "job_id");
	lua_setfield(L, change, "job_id");
	lua_getfield(L, 3, "priority");
	lua_setfield(L, change, "priority");
	lua_getfield(L, 3, "priority");
	const double current_priority = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, goal, "priority");
	const double goal_priority =
			lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_pushnumber(L, std::max(current_priority, goal_priority));
	lua_setfield(L, 3, "priority");
	lua_pushliteral(L, "queued");
	lua_setfield(L, step, "status");
	lua_getfield(L, 3, "id");
	lua_setfield(L, step, "job_id");
	lua_pushvalue(L, change);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_ensure_build_project_goal(lua_State *L)
{
	luaL_checkstack(L, 24, "native build project goal stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto stringify = [&](int index, std::string *out) {
		index = absolute_index(L, index);
		lua_getglobal(L, "tostring");
		lua_pushvalue(L, index);
		if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return false;
		}
		size_t length = 0;
		const char *value = lua_tolstring(L, -1, &length);
		*out = value ? std::string(value, length) : std::string();
		lua_pop(L, 1);
		return value != nullptr;
	};
	auto copy_value = [&](int index) {
		index = absolute_index(L, index);
		lua_getfield(L, 1, "_copy");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, index);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return false;
		return true;
	};
	auto serialize_value = [&](int index, std::string *out) {
		index = absolute_index(L, index);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "serialize");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, index);
		if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING ||
				lua_objlen(L, -1) > 32768) {
			lua_pop(L, 1);
			return false;
		}
		size_t length = 0;
		const char *value = lua_tolstring(L, -1, &length);
		*out = value ? std::string(value, length) : std::string();
		lua_pop(L, 1);
		return value != nullptr;
	};

	lua_getfield(L, 4, "steps");
	if (!lua_istable(L, -1))
		return fail("invalid build project goal");
	const int template_steps = absolute_index(L, -1);
	lua_getfield(L, 3, "id");
	if (lua_isnil(L, -1))
		return fail("invalid build project goal");
	const int project_id = absolute_index(L, -1);
	std::string project_id_text;
	if (!stringify(project_id, &project_id_text))
		return fail("invalid build project goal");
	lua_getfield(L, 3, "template");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, 3, "base_template");
	}
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	if (lua_type(L, -1) != LUA_TSTRING)
		return fail("invalid build project goal");
	const std::string template_id = lua_tostring(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 3, "repair");
	const bool repair = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	std::string key = "project:" + project_id_text + ":";
	if (repair) {
		lua_getfield(L, 2, "next_job");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushinteger(L, 1);
		}
		std::string next_job_text;
		if (!stringify(-1, &next_job_text))
			return fail("invalid build project goal");
		lua_pop(L, 1);
		key += "repair:" + next_job_text;
	} else {
		key += "build";
	}
	if (key.size() > 128 || key.empty() ||
			!std::all_of(key.begin(), key.end(), [](unsigned char ch) {
				return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
					   (ch >= '0' && ch <= '9') || ch == '_' || ch == ':' || ch == '/' ||
					   ch == '-' || ch == '.';
			}))
		return fail("invalid goal specification");

	lua_getfield(L, 3, "template_version");
	const double revision = lua_isnil(L, -1) ? 1.0 : lua_tonumber(L, -1);
	const bool valid_revision =
			lua_isnil(L, -1) ||
			(lua_type(L, -1) == LUA_TNUMBER && std::isfinite(revision) &&
					std::floor(revision) == revision && revision >= 1.0 &&
					revision <= 2147483647.0);
	lua_pop(L, 1);
	if (!valid_revision)
		return fail("invalid goal specification");
	const bool housing_project = template_id.rfind("starter_room", 0) == 0 ||
								 template_id.rfind("starter_house", 0) == 0;
	const bool bootstrap_food_project =
			template_id == "bootstrap_cistern" || template_id == "bootstrap_furnace";
	const double priority = housing_project ? 95.0 : bootstrap_food_project ? 90.0 : 75.0;
	lua_getfield(L, 3, "actor");
	if (!lua_isnil(L, -1) && (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) > 64))
		return fail("invalid goal specification");
	const int owner = absolute_index(L, -1);

	lua_getfield(L, 2, "goals");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, 2, "goals");
	}
	if (!lua_istable(L, -1))
		return fail("invalid goal specification");
	const int goals = absolute_index(L, -1);
	lua_pushlstring(L, key.data(), key.size());
	lua_gettable(L, goals);
	const bool new_goal = lua_isnil(L, -1);
	if (!new_goal && !lua_istable(L, -1))
		return fail("goal kind cannot change");
	int goal = absolute_index(L, -1);
	if (new_goal) {
		size_t count = 0;
		lua_pushnil(L);
		while (lua_next(L, goals) != 0) {
			++count;
			lua_pop(L, 1);
		}
		if (count >= 512)
			return fail("goal limit reached");
		lua_createtable(L, 0, 9);
		goal = absolute_index(L, -1);
		lua_pushlstring(L, key.data(), key.size());
		lua_setfield(L, goal, "key");
		lua_pushliteral(L, "build_project");
		lua_setfield(L, goal, "kind");
		lua_pushnumber(L, revision);
		lua_setfield(L, goal, "revision");
		lua_pushnumber(L, priority);
		lua_setfield(L, goal, "priority");
		lua_pushvalue(L, owner);
		lua_setfield(L, goal, "owner");
		lua_createtable(L, 0, 3);
		lua_pushvalue(L, project_id);
		lua_setfield(L, -2, "project");
		lua_getfield(L, 3, "template");
		if (!lua_isnil(L, -1))
			lua_setfield(L, -2, "template");
		else
			lua_pop(L, 1);
		lua_getfield(L, 3, "origin");
		if (!copy_value(-1))
			return fail("goal value copy is unavailable");
		lua_remove(L, -2);
		if (!lua_isnil(L, -1))
			lua_setfield(L, -2, "origin");
		else
			lua_pop(L, 1);
		std::string desired_text;
		if (!serialize_value(-1, &desired_text))
			return fail("invalid goal specification");
		lua_setfield(L, goal, "desired");
		lua_pushliteral(L, "planned");
		lua_setfield(L, goal, "phase");
		lua_newtable(L);
		lua_setfield(L, goal, "steps");
		lua_pushlstring(L, key.data(), key.size());
		lua_pushvalue(L, goal);
		lua_settable(L, goals);
	} else {
		lua_getfield(L, goal, "kind");
		const char *kind_text = lua_tostring(L, -1);
		const bool kind_matches =
				kind_text && std::strcmp(kind_text, "build_project") == 0;
		lua_pop(L, 1);
		if (!kind_matches)
			return fail("goal kind cannot change");
		lua_getfield(L, goal, "revision");
		const bool revision_matches =
				lua_isnumber(L, -1) && lua_tonumber(L, -1) == revision;
		lua_pop(L, 1);
		if (revision_matches) {
			lua_createtable(L, 0, 2);
			lua_pushvalue(L, owner);
			lua_setfield(L, -2, "owner");
			lua_createtable(L, 0, 3);
			lua_pushvalue(L, project_id);
			lua_setfield(L, -2, "project");
			lua_getfield(L, 3, "template");
			if (!lua_isnil(L, -1))
				lua_setfield(L, -2, "template");
			else
				lua_pop(L, 1);
			lua_getfield(L, 3, "origin");
			if (!copy_value(-1))
				return fail("goal value copy is unavailable");
			lua_remove(L, -2);
			if (!lua_isnil(L, -1))
				lua_setfield(L, -2, "origin");
			else
				lua_pop(L, 1);
			lua_setfield(L, -2, "desired");
			const int requested_state = absolute_index(L, -1);
			std::string requested_text;
			if (!serialize_value(requested_state, &requested_text))
				return fail("invalid goal specification");
			lua_createtable(L, 0, 2);
			lua_getfield(L, goal, "owner");
			lua_setfield(L, -2, "owner");
			lua_getfield(L, goal, "desired");
			lua_setfield(L, -2, "desired");
			std::string current_text;
			if (!serialize_value(-1, &current_text))
				return fail("invalid goal specification");
			lua_pop(L, 2);
			if (requested_text != current_text)
				return fail("goal changes require a new revision");
		}
		lua_getfield(L, goal, "revision");
		const bool revision_changed =
				!lua_isnumber(L, -1) || lua_tonumber(L, -1) != revision;
		lua_pop(L, 1);
		if (revision_changed) {
			lua_getfield(L, 2, "jobs");
			if (lua_istable(L, -1)) {
				const int jobs = absolute_index(L, -1);
				const std::size_t count = lua_objlen(L, jobs);
				for (std::size_t index = 1; index <= count; ++index) {
					lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
					if (lua_istable(L, -1)) {
						lua_getfield(L, -1, "goal_key");
						lua_pushlstring(L, key.data(), key.size());
						const bool matches = lua_rawequal(L, -1, -2) != 0;
						lua_pop(L, 2);
						lua_pop(L, 1);
						if (matches)
							return fail("goal revision has queued work");
					} else {
						lua_pop(L, 1);
					}
				}
			}
			lua_pop(L, 1);
		}
		lua_pushnumber(L, priority);
		lua_setfield(L, goal, "priority");
		lua_pushvalue(L, owner);
		lua_setfield(L, goal, "owner");
		lua_createtable(L, 0, 3);
		lua_pushvalue(L, project_id);
		lua_setfield(L, -2, "project");
		lua_getfield(L, 3, "template");
		if (!lua_isnil(L, -1))
			lua_setfield(L, -2, "template");
		else
			lua_pop(L, 1);
		lua_getfield(L, 3, "origin");
		if (!copy_value(-1))
			return fail("goal value copy is unavailable");
		lua_remove(L, -2);
		if (!lua_isnil(L, -1))
			lua_setfield(L, -2, "origin");
		else
			lua_pop(L, 1);
		lua_setfield(L, goal, "desired");
		if (revision_changed) {
			lua_pushnumber(L, revision);
			lua_setfield(L, goal, "revision");
			lua_newtable(L);
			lua_setfield(L, goal, "steps");
			lua_pushliteral(L, "planned");
			lua_setfield(L, goal, "phase");
			lua_pushnil(L);
			lua_setfield(L, goal, "blocker");
		}
	}

	std::vector<lua_Integer> indices;
	if (repair) {
		if (!lua_isnil(L, 5) && lua_isnumber(L, 5))
			indices.push_back(lua_tointeger(L, 5));
	} else {
		const std::size_t step_count = lua_objlen(L, template_steps);
		indices.reserve(step_count);
		for (std::size_t index = 1; index <= step_count; ++index)
			indices.push_back(static_cast<lua_Integer>(index));
	}
	lua_createtable(L, 0, 0);
	const int next_steps = absolute_index(L, -1);
	std::string previous;
	for (lua_Integer index : indices) {
		lua_rawgeti(L, template_steps, index);
		if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int template_step = absolute_index(L, -1);
		const std::string step_key = std::to_string(index);
		lua_createtable(L, 0, 7);
		const int action = absolute_index(L, -1);
		lua_pushliteral(L, "build");
		lua_setfield(L, action, "kind");
		lua_pushvalue(L, project_id);
		lua_setfield(L, action, "project");
		lua_pushinteger(L, index);
		lua_setfield(L, action, "step");
		for (const char *field : {"item", "node", "pos", "support"}) {
			lua_getfield(L, template_step, field);
			if (std::strcmp(field, "item") != 0) {
				if (!copy_value(-1))
					return fail("goal value copy is unavailable");
				lua_remove(L, -2);
			}
			if (!lua_isnil(L, -1))
				lua_setfield(L, action, field);
			else
				lua_pop(L, 1);
		}
		std::string action_text;
		const bool action_serialized = serialize_value(action, &action_text);
		lua_getfield(L, goal, "steps");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		const int old_steps = absolute_index(L, -1);
		lua_pushlstring(L, step_key.data(), step_key.size());
		lua_gettable(L, old_steps);
		const int old_step = absolute_index(L, -1);
		bool same = false;
		std::string old_action_text;
		if (action_serialized && lua_istable(L, old_step)) {
			lua_getfield(L, old_step, "revision");
			const bool revision_matches =
					lua_isnumber(L, -1) && lua_tonumber(L, -1) == revision;
			lua_pop(L, 1);
			lua_getfield(L, old_step, "action");
			const bool old_action_serialized = serialize_value(-1, &old_action_text);
			lua_pop(L, 1);
			same = revision_matches && old_action_serialized &&
				   old_action_text == action_text;
		}
		bool old_job_exists = false;
		if (same) {
			lua_getfield(L, old_step, "status");
			const char *old_status_text = lua_tostring(L, -1);
			const bool was_queued =
					old_status_text && std::strcmp(old_status_text, "queued") == 0;
			lua_pop(L, 1);
			if (was_queued) {
				lua_getfield(L, old_step, "job_id");
				const int old_job_id = absolute_index(L, -1);
				lua_getfield(L, 2, "jobs");
				if (lua_istable(L, -1)) {
					const int jobs = absolute_index(L, -1);
					const std::size_t job_count = lua_objlen(L, jobs);
					for (std::size_t job_index = 1; job_index <= job_count; ++job_index) {
						lua_rawgeti(L, jobs, static_cast<lua_Integer>(job_index));
						if (lua_istable(L, -1)) {
							lua_getfield(L, -1, "id");
							const bool matches = lua_rawequal(L, -1, old_job_id) != 0;
							lua_pop(L, 2);
							if (matches)
								old_job_exists = true;
						} else {
							lua_pop(L, 1);
						}
						if (old_job_exists)
							break;
					}
				}
				lua_pop(L, 2);
			}
		}
		lua_createtable(L, 0, 7);
		const int new_step = absolute_index(L, -1);
		lua_pushlstring(L, step_key.data(), step_key.size());
		lua_setfield(L, new_step, "key");
		lua_pushnumber(L, revision);
		lua_setfield(L, new_step, "revision");
		bool old_is_queued = false;
		if (same) {
			lua_getfield(L, old_step, "status");
			const char *old_status = lua_tostring(L, -1);
			old_is_queued = old_status && std::strcmp(old_status, "queued") == 0;
			lua_pop(L, 1);
		}
		if (same && (!old_is_queued || old_job_exists))
			lua_getfield(L, old_step, "status");
		else
			lua_pushliteral(L, "planned");
		lua_setfield(L, new_step, "status");
		if (same && old_job_exists)
			lua_getfield(L, old_step, "job_id");
		else
			lua_pushnil(L);
		lua_setfield(L, new_step, "job_id");
		if (same) {
			lua_getfield(L, old_step, "receipt");
			if (!copy_value(-1))
				return fail("goal value copy is unavailable");
			lua_remove(L, -2);
		} else {
			lua_pushnil(L);
		}
		lua_setfield(L, new_step, "receipt");
		lua_createtable(L, previous.empty() ? 0 : 1, 0);
		if (!previous.empty()) {
			lua_pushlstring(L, previous.data(), previous.size());
			lua_rawseti(L, -2, 1);
		}
		lua_setfield(L, new_step, "depends_on");
		lua_pushvalue(L, action);
		lua_setfield(L, new_step, "action");
		lua_pushvalue(L, new_step);
		lua_setfield(L, next_steps, step_key.c_str());
		previous = step_key;
		lua_pop(L, 5);
	}
	lua_pushvalue(L, next_steps);
	lua_setfield(L, goal, "steps");
	lua_getfield(L, 3, "complete");
	if (lua_toboolean(L, -1))
		lua_pushliteral(L, "complete");
	else
		lua_pushliteral(L, "construction");
	lua_remove(L, -2);
	lua_setfield(L, goal, "phase");
	lua_pushlstring(L, key.data(), key.size());
	return 1;
}
