// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_job_cargo_common.h"

int ModApiFmMob::l_native_mob_villager_claim_context(lua_State *L)
{
	luaL_checkstack(L, 24, "native villager claim context stack");
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_isnumber(L, 3) || !lua_istable(L, 4) || !lua_isfunction(L, 5) ||
			!lua_isfunction(L, 6) || !lua_isfunction(L, 7))
		return luaL_error(L, "invalid villager claim context arguments");
	const int village_id = 1;
	const int resident_id = 2;
	const int duration = 3;
	const int api = 4;
	const int load = 5;
	const int expire = 6;
	const int position = 7;
	const int origin = 8;
	const double duration_value = lua_tonumber(L, duration);
	lua_pushvalue(L, load);
	lua_pushvalue(L, village_id);
	if (lua_pcall(L, 1, 2, 0) != 0)
		return lua_error(L);
	const int village = absolute_index(L, -2);
	const int load_error = absolute_index(L, -1);
	if (!lua_istable(L, village)) {
		lua_pushnil(L);
		lua_pushvalue(L, load_error);
		return 2;
	}
	lua_pushvalue(L, position);
	lua_pushvalue(L, origin);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const int normalized_origin = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		lua_pushliteral(L, "unknown resident");
		return 2;
	}
	lua_pushvalue(L, resident_id);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	const int resident = absolute_index(L, -1);
	if (!lua_istable(L, resident)) {
		lua_pushnil(L);
		lua_pushliteral(L, "unknown resident");
		return 2;
	}
	lua_getfield(L, api, "repair_job_dependencies");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village);
		if (lua_pcall(L, 1, 2, 0) != 0)
			return lua_error(L);
		if (!lua_toboolean(L, -2)) {
			lua_pushnil(L);
			lua_pushvalue(L, -2);
			return 2;
		}
		lua_pop(L, 2);
	} else {
		lua_pop(L, 1);
	}
	if (!std::isfinite(duration_value) || duration_value < 1.0 ||
			duration_value > 300.0) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid lease duration");
		return 2;
	}
	lua_pushvalue(L, expire);
	lua_pushvalue(L, village_id);
	if (lua_pcall(L, 1, 2, 0) != 0)
		return lua_error(L);
	const int active = absolute_index(L, -2);
	const int now = absolute_index(L, -1);
	if (!lua_istable(L, active) || !lua_isnumber(L, now))
		return luaL_error(L, "invalid villager lease registry");
	lua_getfield(L, api, "recover_unleased_job_assignments");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village);
		lua_pushvalue(L, active);
		if (lua_pcall(L, 2, 2, 0) != 0)
			return lua_error(L);
		if (!lua_toboolean(L, -2)) {
			lua_pushnil(L);
			lua_pushvalue(L, -2);
			return 2;
		}
		lua_pop(L, 2);
	} else {
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	while (lua_next(L, active) != 0) {
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "resident");
			const bool assigned = lua_rawequal(L, -1, resident_id);
			lua_pop(L, 1);
			if (assigned) {
				lua_pushnil(L);
				lua_pushliteral(L, "resident already has a job");
				return 2;
			}
		}
		lua_pop(L, 1);
	}
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, active);
	lua_pushvalue(L, now);
	lua_pushvalue(L, normalized_origin);
	return 5;
}

int ModApiFmMob::l_native_mob_job_claim_candidates(lua_State *L)
{
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (!lua_isnoneornil(L, 3) && !lua_isfunction(L, 3))
		return fail("eligibility callback must be a function or nil");
	luaL_checktype(L, 4, LUA_TFUNCTION);
	if (!lua_isnoneornil(L, 5) && !lua_isfunction(L, 5))
		return fail("gather callback must be a function or nil");
	luaL_checktype(L, 6, LUA_TSTRING);
	luaL_checktype(L, 7, LUA_TSTRING);
	luaL_checktype(L, 8, LUA_TTABLE);
	luaL_checktype(L, 9, LUA_TTABLE);
	if (!lua_isnoneornil(L, 10) && !lua_isuserdata(L, 10))
		return fail("worker object must be userdata or nil");
	luaL_checktype(L, 11, LUA_TBOOLEAN);
	const std::size_t count = lua_objlen(L, 1);
	if (count > 512)
		return fail("claim batch exceeds 512 jobs");
	const int state = 2;
	const bool wielded_hoe = lua_toboolean(L, 11);
	auto state_array = [&](const char *field) {
		lua_getfield(L, state, field);
		if (!lua_istable(L, -1) || lua_objlen(L, -1) != count) {
			lua_pop(L, 1);
			return 0;
		}
		return lua_gettop(L);
	};
	const int occupied = state_array("occupied");
	const int dependencies = state_array("dependencies");
	const int cargo = state_array("cargo");
	const int resident = state_array("resident");
	const int bootstrap = state_array("bootstrap");
	const int tool = state_array("tool");
	if (!occupied || !dependencies || !cargo || !resident || !bootstrap || !tool)
		return fail("invalid native job-state arrays");
	auto read_boolean = [&](int table, std::size_t index, bool &value) {
		lua_rawgeti(L, table, static_cast<int>(index));
		const bool valid = lua_isboolean(L, -1);
		value = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return valid;
	};
	auto field_string = [&](int table, const char *field) {
		lua_getfield(L, table, field);
		std::string value;
		if (lua_type(L, -1) == LUA_TSTRING || lua_type(L, -1) == LUA_TNUMBER)
			value = lua_tostring(L, -1);
		lua_pop(L, 1);
		return value;
	};
	auto stringify_field = [&](int table,
								   const char *field) -> std::optional<std::string> {
		lua_getfield(L, table, field);
		if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			return std::nullopt;
		}
		lua_getglobal(L, "tostring");
		lua_insert(L, -2);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 1);
			return std::string("?");
		}
		std::string value = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "?";
		lua_pop(L, 1);
		return value;
	};
	lua_createtable(L, static_cast<int>(count), 0);
	const int candidates = lua_gettop(L);
	lua_createtable(L, 4, 0);
	const int unavailable = lua_gettop(L);
	std::size_t unavailable_count = 0;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1))
			return fail("invalid claim job");
		const int job = lua_gettop(L);
		bool occupied_job, cargo_ready, resident_ready, bootstrap_ready, tool_ready;
		if (!read_boolean(occupied, i, occupied_job) ||
				!read_boolean(cargo, i, cargo_ready) ||
				!read_boolean(resident, i, resident_ready) ||
				!read_boolean(bootstrap, i, bootstrap_ready) ||
				!read_boolean(tool, i, tool_ready))
			return fail("malformed native job-state value");
		lua_rawgeti(L, dependencies, static_cast<int>(i));
		if (!lua_istable(L, -1))
			return fail("malformed native dependency state");
		const int dependency = lua_gettop(L);
		lua_getfield(L, dependency, "retry_ready");
		const bool retry_valid = lua_isboolean(L, -1);
		const bool retry_ready = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, dependency, "dependencies_ready");
		const bool dependencies_valid = lua_isboolean(L, -1);
		const bool dependencies_ready = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		if (!retry_valid || !dependencies_valid)
			return fail("malformed native dependency readiness");
		lua_getfield(L, job, "kind");
		const std::string kind =
				lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
		lua_pop(L, 1);
		const bool inventory_delivery = kind == "deliver" && [&]() {
			lua_getfield(L, job, "inventory_delivery");
			const bool enabled = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return enabled;
		}();
		if (inventory_delivery) {
			lua_pushvalue(L, 4);
			lua_pushvalue(L, job);
			lua_pushvalue(L, 8);
			lua_pushvalue(L, 6);
			lua_pushvalue(L, 9);
			if (lua_pcall(L, 4, 1, 0) != 0) {
				lua_pop(L, 1);
				return fail("inventory-delivery eligibility callback failed");
			}
			cargo_ready = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		bool eligible_job = true;
		std::string eligibility_reason;
		if (lua_isfunction(L, 3)) {
			lua_pushvalue(L, 3);
			lua_pushvalue(L, job);
			if (lua_pcall(L, 1, 2, 0) != 0) {
				lua_pop(L, 1);
				return fail("job eligibility callback failed");
			}
			eligible_job = lua_toboolean(L, -2) != 0;
			if (lua_toboolean(L, -1)) {
				if (lua_type(L, -1) == LUA_TSTRING || lua_type(L, -1) == LUA_TNUMBER)
					eligibility_reason = lua_tostring(L, -1);
				else
					eligibility_reason = "job requirements";
			}
			lua_pop(L, 2);
		}
		const bool tool_ok = tool_ready || (wielded_hoe && kind == "prepare_soil");
		const bool available = eligible_job && !occupied_job && retry_ready &&
							   dependencies_ready && cargo_ready && resident_ready &&
							   bootstrap_ready && tool_ok;
		if (!available && unavailable_count < 4) {
			const char *reason =
					!retry_ready		  ? "retry delay"
					: !dependencies_ready ? "prerequisite pending"
					: !cargo_ready		  ? "cargo mismatch"
					: !tool_ok			  ? "required farming hoe unavailable"
					: !resident_ready	  ? "assigned to another resident"
					: !bootstrap_ready ? "waiting for first resident to place stockpile"
					: !eligible_job
							? (eligibility_reason.empty() ? "job requirements"
														  : eligibility_reason.c_str())
					: occupied_job ? "already claimed"
								   : "unavailable";
			std::string detail;
			if (!cargo_ready) {
				std::vector<std::string> fields;
				for (const char *key : {"phase", "harvest_phase", "plant_phase"}) {
					lua_getfield(L, job, key);
					if (lua_type(L, -1) == LUA_TSTRING)
						fields.emplace_back(std::string(key) + "=" + lua_tostring(L, -1));
					lua_pop(L, 1);
				}
				for (const auto &[key, label] :
						std::array<std::pair<const char *, const char *>, 3>{
								{{"item", "item"}, {"input_item", "input"},
										{"output", "output"}}}) {
					if (auto value = stringify_field(job, key))
						fields.emplace_back(std::string(label) + "=" + *value);
				}
				if (auto owner = stringify_field(job, "resident"))
					fields.emplace_back("owner=" + *owner);
				lua_getfield(L, 8, "transfer");
				const bool transfer = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (transfer)
					fields.emplace_back("transfer=pending");
				if (!fields.empty()) {
					detail = "(";
					for (std::size_t j = 0; j < fields.size(); ++j) {
						if (j)
							detail += ",";
						detail += fields[j];
					}
					detail += ")";
				}
			}
			const std::string message = field_string(job, "id") + ":" +
										field_string(job, "kind") + ":" + reason + detail;
			lua_pushlstring(L, message.data(), message.size());
			lua_rawseti(L, unavailable, static_cast<int>(++unavailable_count));
		}
		lua_getfield(L, job, "kind");
		const bool gather_job = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "gather";
		lua_pop(L, 1);
		double dig_time = 0;
		bool has_dig_time = false;
		bool final_available = available;
		if (available && gather_job && !lua_isnoneornil(L, 10) && lua_isfunction(L, 5)) {
			lua_pushvalue(L, 5);
			lua_pushvalue(L, job);
			lua_pushvalue(L, 10);
			lua_pushvalue(L, 7);
			lua_pushvalue(L, 6);
			lua_pushvalue(L, 8);
			if (lua_pcall(L, 5, 2, 0) != 0) {
				lua_pop(L, 1);
				return fail("gather eligibility callback failed");
			}
			final_available = lua_type(L, -2) == LUA_TBOOLEAN && lua_toboolean(L, -2);
			if (lua_type(L, -1) == LUA_TNUMBER) {
				dig_time = lua_tonumber(L, -1);
				has_dig_time = dig_time >= 0 && dig_time == dig_time;
			}
			lua_pop(L, 2);
		}
		lua_createtable(L, 0, 3);
		const int candidate = lua_gettop(L);
		lua_pushvalue(L, job);
		lua_setfield(L, candidate, "job");
		lua_pushboolean(L, final_available);
		lua_setfield(L, candidate, "available");
		if (has_dig_time)
			lua_pushnumber(L, dig_time);
		else
			lua_pushnil(L);
		lua_setfield(L, candidate, "gather_dig_time");
		lua_rawseti(L, candidates, static_cast<int>(i));
		lua_pop(L, 1);
	}
	return 2;
}
