// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_upsert_goal(lua_State *L)
{
	luaL_checkstack(L, 20, "native goal upsert stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checktype(L, 4, LUA_TTABLE);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto valid_key = [&](int index, std::size_t limit) {
		if (lua_type(L, index) != LUA_TSTRING)
			return false;
		size_t length = 0;
		const char *value = lua_tolstring(L, index, &length);
		if (!value || length == 0 || length > limit)
			return false;
		for (size_t i = 0; i < length; ++i) {
			const unsigned char ch = static_cast<unsigned char>(value[i]);
			if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
						(ch >= '0' && ch <= '9') || ch == '_' || ch == ':' || ch == '/' ||
						ch == '-' || ch == '.'))
				return false;
		}
		return true;
	};
	auto copy_value = [&](int index) {
		index = absolute_index(L, index);
		lua_getfield(L, 1, "_copy");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, index);
		return lua_pcall(L, 1, 1, 0) == 0;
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
		if (value)
			out->assign(value, length);
		lua_pop(L, 1);
		return value != nullptr;
	};
	const int key = absolute_index(L, 3);
	lua_getfield(L, 4, "kind");
	if (!valid_key(-1, 64))
		return fail("invalid goal specification");
	const int kind = absolute_index(L, -1);
	lua_getfield(L, 4, "revision");
	const double revision = lua_tonumber(L, -1);
	const bool valid_revision = lua_type(L, -1) == LUA_TNUMBER &&
								std::isfinite(revision) &&
								std::floor(revision) == revision && revision >= 1.0 &&
								revision <= 2147483647.0;
	lua_pop(L, 1);
	lua_getfield(L, 4, "priority");
	const double priority = lua_tonumber(L, -1);
	const bool valid_priority =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(priority) &&
			std::floor(priority) == priority && priority >= 0.0 && priority <= 100.0;
	lua_pop(L, 1);
	if (!valid_key(key, 128) || !valid_revision || !valid_priority)
		return fail("invalid goal specification");
	lua_getfield(L, 4, "owner");
	const int owner = absolute_index(L, -1);
	if (!lua_isnil(L, owner) &&
			(lua_type(L, owner) != LUA_TSTRING || lua_objlen(L, owner) > 64))
		return fail("invalid goal specification");
	lua_getfield(L, 4, "desired");
	const int desired = absolute_index(L, -1);
	std::string desired_text;
	if (!lua_isnil(L, desired) && !serialize_value(desired, &desired_text))
		return fail("invalid goal specification");
	if (!copy_value(desired))
		return fail("goal value copy is unavailable");
	const int desired_copy = absolute_index(L, -1);

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_fields");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 2);
		lua_createtable(L, 2, 0);
		lua_pushliteral(L, "goals");
		lua_rawseti(L, -2, 1);
		lua_pushliteral(L, "jobs");
		lua_rawseti(L, -2, 2);
		if (lua_pcall(L, 2, 1, 0) != 0)
			lua_pop(L, 1);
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
	lua_getfield(L, village, "goals");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, village, "goals");
	}
	if (!lua_istable(L, -1))
		return fail("invalid goal specification");
	const int goals = absolute_index(L, -1);
	lua_pushvalue(L, key);
	lua_gettable(L, goals);
	const bool new_goal = lua_isnil(L, -1);
	if (!new_goal && !lua_istable(L, -1))
		return fail("goal kind cannot change");
	int goal = absolute_index(L, -1);
	if (!new_goal) {
		lua_getfield(L, goal, "kind");
		const bool kind_matches = lua_rawequal(L, -1, kind) != 0;
		lua_pop(L, 1);
		if (!kind_matches)
			return fail("goal kind cannot change");
		lua_getfield(L, goal, "revision");
		const bool same_revision = lua_isnumber(L, -1) && lua_tonumber(L, -1) == revision;
		lua_pop(L, 1);
		if (same_revision) {
			lua_createtable(L, 0, 2);
			lua_pushvalue(L, owner);
			lua_setfield(L, -2, "owner");
			lua_pushvalue(L, desired);
			lua_setfield(L, -2, "desired");
			std::string requested_state;
			if (!serialize_value(-1, &requested_state))
				return fail("invalid goal specification");
			lua_createtable(L, 0, 2);
			lua_getfield(L, goal, "owner");
			lua_setfield(L, -2, "owner");
			lua_getfield(L, goal, "desired");
			lua_setfield(L, -2, "desired");
			std::string current_state;
			if (!serialize_value(-1, &current_state))
				return fail("invalid goal specification");
			lua_pop(L, 2);
			if (requested_state != current_state)
				return fail("goal changes require a new revision");
		}
		lua_getfield(L, goal, "revision");
		const bool revision_changed =
				!lua_isnumber(L, -1) || lua_tonumber(L, -1) != revision;
		lua_pop(L, 1);
		if (revision_changed) {
			lua_getfield(L, village, "jobs");
			if (lua_istable(L, -1)) {
				const int jobs = absolute_index(L, -1);
				const std::size_t count = lua_objlen(L, jobs);
				for (std::size_t index = 1; index <= count; ++index) {
					lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
					if (lua_istable(L, -1)) {
						lua_getfield(L, -1, "goal_key");
						const bool matches = lua_rawequal(L, -1, key) != 0;
						lua_pop(L, 2);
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
		lua_pushvalue(L, desired_copy);
		lua_setfield(L, goal, "desired");
		if (revision_changed) {
			lua_pushnumber(L, revision);
			lua_setfield(L, goal, "revision");
			lua_newtable(L);
			lua_setfield(L, goal, "steps");
			lua_getfield(L, 4, "phase");
			if (!lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				lua_pushliteral(L, "planned");
			}
			lua_setfield(L, goal, "phase");
			lua_pushnil(L);
			lua_setfield(L, goal, "blocker");
		}
	} else {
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
		lua_pushvalue(L, key);
		lua_setfield(L, goal, "key");
		lua_pushvalue(L, kind);
		lua_setfield(L, goal, "kind");
		lua_pushnumber(L, revision);
		lua_setfield(L, goal, "revision");
		lua_pushnumber(L, priority);
		lua_setfield(L, goal, "priority");
		lua_pushvalue(L, owner);
		lua_setfield(L, goal, "owner");
		lua_pushvalue(L, desired_copy);
		lua_setfield(L, goal, "desired");
		lua_getfield(L, 4, "phase");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "planned");
		}
		lua_setfield(L, goal, "phase");
		lua_newtable(L);
		lua_setfield(L, goal, "steps");
		lua_pushvalue(L, key);
		lua_pushvalue(L, goal);
		lua_settable(L, goals);
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_set_village_fields");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("could not save goal");
	lua_pushvalue(L, 2);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, goals);
	lua_setfield(L, -2, "goals");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1))
		return fail("could not save goal");
	if (!copy_value(goal))
		return fail("could not copy goal");
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_reconcile_goal_plan(lua_State *L)
{
	luaL_checkstack(L, 24, "native goal reconciliation stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checknumber(L, 4);
	luaL_checktype(L, 5, LUA_TTABLE);
	const int base = lua_gettop(L);
	auto fail = [&](const std::string &message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, message.data(), message.size());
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
		const char *text = lua_tolstring(L, -1, &length);
		if (text)
			out->assign(text, length);
		lua_pop(L, 1);
		return text != nullptr;
	};
	const double requested_budget = lua_tonumber(L, 4);
	if (!std::isfinite(requested_budget))
		return fail("invalid goal reconciliation budget");
	const int budget = static_cast<int>(
			std::max(1.0, std::min(256.0, std::floor(requested_budget))));
	lua_getfield(L, 1, "_load");
	if (!lua_isfunction(L, -1))
		return fail("goal planner unavailable");
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
		return fail("goal planner unavailable");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "goals");
	if (!lua_istable(L, -1))
		return fail("goal planner unavailable");
	const int goals = absolute_index(L, -1);
	lua_pushvalue(L, 3);
	lua_gettable(L, goals);
	if (!lua_istable(L, -1))
		return fail("goal planner unavailable");
	const int goal = absolute_index(L, -1);
	lua_getfield(L, 5, "steps");
	if (!lua_istable(L, -1))
		return fail("planner returned no plan");
	const int definitions = absolute_index(L, -1);
	const std::size_t definition_count = lua_objlen(L, definitions);
	if (definition_count > static_cast<std::size_t>(budget))
		return fail("goal plan exceeds reconciliation budget");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_validate_goal_dependencies");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("native goal plan validation failed");
	lua_pushvalue(L, definitions);
	if (lua_pcall(L, 1, 2, 0) != 0)
		return fail("native goal plan validation failed");
	if (!lua_isboolean(L, -2) || !lua_toboolean(L, -2)) {
		const char *reason = lua_tostring(L, -1);
		return fail(reason ? reason : "native goal plan validation failed");
	}
	lua_pop(L, 2);
	if (!copy_value(goal))
		return fail("could not copy goal state");
	const int old_goal = absolute_index(L, -1);
	lua_getfield(L, goal, "steps");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int old_steps = absolute_index(L, -1);
	lua_newtable(L);
	const int next_steps = absolute_index(L, -1);
	bool completed = true;
	for (std::size_t index = 1; index <= definition_count; ++index) {
		lua_rawgeti(L, definitions, static_cast<lua_Integer>(index));
		const int definition = absolute_index(L, -1);
		lua_getfield(L, definition, "key");
		const int step_key = absolute_index(L, -1);
		lua_getfield(L, definition, "action");
		const int action = absolute_index(L, -1);
		lua_getfield(L, definition, "depends_on");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		const int dependencies = absolute_index(L, -1);
		lua_getfield(L, definition, "revision");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_getfield(L, goal, "revision");
		}
		const int step_revision = absolute_index(L, -1);
		lua_createtable(L, 0, 3);
		const int signature = absolute_index(L, -1);
		lua_pushvalue(L, action);
		lua_setfield(L, signature, "action");
		lua_pushvalue(L, dependencies);
		lua_setfield(L, signature, "depends_on");
		lua_pushvalue(L, step_revision);
		lua_setfield(L, signature, "revision");
		std::string definition_text;
		const bool has_definition_text = serialize_value(signature, &definition_text);
		lua_pushvalue(L, step_key);
		lua_gettable(L, old_steps);
		const int previous = absolute_index(L, -1);
		bool same = false;
		if (lua_istable(L, previous)) {
			lua_getfield(L, previous, "definition");
			const size_t previous_length = lua_objlen(L, -1);
			const char *previous_text = lua_tostring(L, -1);
			same = previous_text && previous_length == definition_text.size() &&
				   std::string_view(previous_text, previous_length) == definition_text;
			lua_pop(L, 1);
		}
		lua_getfield(L, definition, "complete");
		const bool verified = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, definition, "invalid");
		const bool invalid = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, definition, "blocker");
		const int blocker = absolute_index(L, -1);
		if (lua_istable(L, previous))
			lua_getfield(L, previous, "status");
		else
			lua_pushnil(L);
		const int previous_status = absolute_index(L, -1);
		if (lua_istable(L, previous))
			lua_getfield(L, previous, "job_id");
		else
			lua_pushnil(L);
		const int previous_job_id = absolute_index(L, -1);
		bool old_job_exists = false;
		if (same && lua_tostring(L, previous_status) &&
				std::strcmp(lua_tostring(L, previous_status), "queued") == 0 &&
				lua_toboolean(L, previous_job_id)) {
			lua_getfield(L, village, "jobs");
			if (lua_istable(L, -1)) {
				const int jobs = absolute_index(L, -1);
				const std::size_t job_count = lua_objlen(L, jobs);
				for (std::size_t job_index = 1; job_index <= job_count; ++job_index) {
					lua_rawgeti(L, jobs, static_cast<lua_Integer>(job_index));
					if (lua_istable(L, -1)) {
						lua_getfield(L, -1, "id");
						const bool id_matches = lua_rawequal(L, -1, previous_job_id) != 0;
						lua_pop(L, 1);
						lua_getfield(L, -1, "goal_key");
						const bool goal_matches = lua_rawequal(L, -1, 3) != 0;
						lua_pop(L, 1);
						lua_getfield(L, -1, "goal_step");
						const bool step_matches = lua_rawequal(L, -1, step_key) != 0;
						lua_pop(L, 2);
						if (id_matches && goal_matches && step_matches) {
							old_job_exists = true;
							break;
						}
					} else {
						lua_pop(L, 1);
					}
				}
			}
			lua_pop(L, 1);
		}
		lua_createtable(L, 0, 9);
		const int step = absolute_index(L, -1);
		lua_pushvalue(L, step_key);
		lua_setfield(L, step, "key");
		lua_pushvalue(L, step_revision);
		lua_setfield(L, step, "revision");
		if (has_definition_text)
			lua_pushlstring(L, definition_text.data(), definition_text.size());
		else
			lua_pushnil(L);
		lua_setfield(L, step, "definition");
		if (invalid) {
			lua_pushliteral(L, "planned");
		} else if (verified) {
			lua_pushliteral(L, "complete");
		} else if (same && lua_toboolean(L, previous_status)) {
			lua_pushvalue(L, previous_status);
		} else {
			lua_pushliteral(L, "planned");
		}
		lua_setfield(L, step, "status");
		if (invalid) {
			lua_pushnil(L);
		} else if (verified) {
			lua_getfield(L, definition, "receipt");
			if (!copy_value(-1))
				return fail("could not copy goal receipt");
			lua_remove(L, -2);
		} else if (same) {
			lua_getfield(L, previous, "receipt");
			if (!copy_value(-1))
				return fail("could not copy goal receipt");
			lua_remove(L, -2);
		} else {
			lua_pushnil(L);
		}
		lua_setfield(L, step, "receipt");
		lua_getfield(L, step, "status");
		const char *status_text = lua_tostring(L, -1);
		const bool queued = status_text && std::strcmp(status_text, "queued") == 0;
		lua_pop(L, 1);
		if (queued && same && old_job_exists)
			lua_pushvalue(L, previous_job_id);
		else
			lua_pushnil(L);
		lua_setfield(L, step, "job_id");
		if (!invalid && !verified && queued && same && !old_job_exists) {
			lua_pushliteral(L, "planned");
			lua_setfield(L, step, "status");
		}
		lua_pushvalue(L, dependencies);
		if (!copy_value(-1))
			return fail("could not copy goal prerequisites");
		lua_remove(L, -2);
		lua_setfield(L, step, "depends_on");
		lua_pushvalue(L, action);
		if (!copy_value(-1))
			return fail("could not copy goal action");
		lua_remove(L, -2);
		lua_setfield(L, step, "action");
		lua_pushvalue(L, blocker);
		lua_setfield(L, step, "plan_blocker");
		lua_pushvalue(L, blocker);
		lua_setfield(L, step, "blocker");
		lua_pushvalue(L, step_key);
		lua_pushvalue(L, step);
		lua_settable(L, next_steps);
		lua_getfield(L, step, "status");
		const char *final_status = lua_tostring(L, -1);
		if (!final_status || std::strcmp(final_status, "complete") != 0)
			completed = false;
		lua_pop(L, 1);
		lua_settop(L, step_key);
		lua_pop(L, 2);
	}
	lua_getfield(L, 5, "complete");
	const bool plan_complete = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (plan_complete && !completed)
		return fail("planner completed a goal with pending steps");
	lua_getfield(L, goal, "steps");
	if (lua_istable(L, -1)) {
		const int previous_steps = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, previous_steps) != 0) {
			const int previous_key = absolute_index(L, -2);
			const int previous_step = absolute_index(L, -1);
			lua_pushvalue(L, previous_key);
			lua_gettable(L, next_steps);
			const bool retained = !lua_isnil(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, previous_step, "status");
			const char *status = lua_tostring(L, -1);
			const bool queued = status && std::strcmp(status, "queued") == 0;
			lua_pop(L, 1);
			lua_getfield(L, previous_step, "job_id");
			const bool has_job = lua_toboolean(L, -1) != 0;
			const int job_id = absolute_index(L, -1);
			if (!retained && queued && has_job) {
				lua_getfield(L, village, "jobs");
				if (lua_istable(L, -1)) {
					const int jobs = absolute_index(L, -1);
					const std::size_t count = lua_objlen(L, jobs);
					for (std::size_t index = 1; index <= count; ++index) {
						lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
						if (lua_istable(L, -1)) {
							lua_getfield(L, -1, "id");
							const bool id_matches = lua_rawequal(L, -1, job_id) != 0;
							lua_pop(L, 1);
							lua_getfield(L, -1, "goal_key");
							const bool goal_matches = lua_rawequal(L, -1, 3) != 0;
							lua_pop(L, 1);
							lua_getfield(L, -1, "goal_step");
							const bool step_matches =
									lua_rawequal(L, -1, previous_key) != 0;
							lua_pop(L, 2);
							if (id_matches && goal_matches && step_matches) {
								size_t key_length = 0;
								const char *key_text =
										lua_tolstring(L, previous_key, &key_length);
								const std::string removed_key =
										key_text ? std::string(key_text, key_length)
												 : std::string();
								lua_pop(L, 4);
								return fail(
										"goal plan removes queued step: " + removed_key);
							}
						} else {
							lua_pop(L, 1);
						}
					}
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 2);
		}
	}
	lua_pushvalue(L, next_steps);
	lua_setfield(L, goal, "steps");
	lua_getfield(L, 5, "phase");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_getfield(L, goal, "phase");
	}
	lua_setfield(L, goal, "phase");
	lua_getfield(L, 5, "blocker");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	lua_setfield(L, goal, "blocker");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_gametime");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		if (lua_pcall(L, 0, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pushnumber(L, 0);
		}
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushnumber(L, 0);
		}
	} else {
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
	}
	lua_setfield(L, goal, "updated_at");
	if (plan_complete) {
		lua_pushliteral(L, "complete");
		lua_setfield(L, goal, "phase");
		lua_pushnil(L);
		lua_setfield(L, goal, "blocker");
	}
	lua_getfield(L, 1, "_save");
	if (!lua_isfunction(L, -1)) {
		lua_pushvalue(L, old_goal);
		lua_setfield(L, goals, lua_tostring(L, 3));
		return fail("could not save reconciled goal");
	}
	lua_pushvalue(L, village);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_pushvalue(L, old_goal);
		lua_setfield(L, goals, lua_tostring(L, 3));
		return fail("could not save reconciled goal");
	}
	if (!copy_value(goal))
		return fail("could not copy reconciled goal");
	return 1;
}
