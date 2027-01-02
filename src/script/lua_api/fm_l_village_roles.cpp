// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>

namespace
{
constexpr lua_Integer FM_ROLE_SCAN_LIMIT = 4096;
constexpr lua_Integer FM_ROLE_PRIORITY_LIMIT = 100000;

bool pushCoreFunction(lua_State *L, const char *name)
{
	if (!lua_checkstack(L, 4))
		return false;
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool validRole(lua_State *L, int index)
{
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	if (length == 0 || length > 64)
		return false;
	for (std::size_t i = 0; i < length; ++i) {
		const unsigned char byte = static_cast<unsigned char>(text[i]);
		if (!((byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') ||
					(byte >= 'a' && byte <= 'z') || text[i] == '_' || text[i] == '-'))
			return false;
	}
	return true;
}

std::string roleName(lua_State *L, int index)
{
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	return std::string(text, length);
}

lua_Integer jobPriority(lua_State *L, int job)
{
	lua_Integer priority = 0;
	const char *fields[] = {"inherited_priority", "effective_priority", "priority"};
	for (const char *field : fields) {
		lua_getfield(L, job, field);
		if (lua_isnumber(L, -1)) {
			const lua_Number value = lua_tonumber(L, -1);
			if (std::isfinite(value) && value > priority)
				priority = std::min<lua_Integer>(
						static_cast<lua_Integer>(value), FM_ROLE_PRIORITY_LIMIT);
		}
		lua_pop(L, 1);
	}
	return priority;
}

void setNumberField(lua_State *L, int table, const char *name, lua_Number value)
{
	lua_pushnumber(L, value);
	lua_setfield(L, table, name);
}

void setIntegerField(lua_State *L, int table, const char *name, lua_Integer value)
{
	lua_pushinteger(L, value);
	lua_setfield(L, table, name);
}
} // namespace

int ModApiFmMob::l_native_village_select_resident_role(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_isnumber(L, 2) ||
			(!lua_isnil(L, 3) && !lua_istable(L, 3))) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number population_number = lua_tonumber(L, 2);
	if (!std::isfinite(population_number) || population_number < 0 ||
			population_number > 100000 ||
			std::floor(population_number) != population_number) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer population = static_cast<lua_Integer>(population_number);

	std::map<std::string, lua_Integer> counts, demands, jobs;
	lua_getfield(L, 1, "residents");
	if (lua_istable(L, -1)) {
		lua_pushnil(L);
		while (lua_next(L, -2) != 0) {
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "role");
				if (validRole(L, -1))
					++counts[roleName(L, -1)];
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, 1, "jobs");
	if (lua_istable(L, -1)) {
		const lua_Integer count = std::min<lua_Integer>(
				static_cast<lua_Integer>(lua_objlen(L, -1)), FM_ROLE_SCAN_LIMIT);
		for (lua_Integer index = 1; index <= count; ++index) {
			lua_rawgeti(L, -1, index);
			if (lua_istable(L, -1)) {
				const int job = lua_gettop(L);
				lua_getfield(L, job, "role");
				if (validRole(L, -1)) {
					const std::string role = roleName(L, -1);
					demands[role] = std::max(demands[role], jobPriority(L, job));
					++jobs[role];
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, 1, "alarm");
	const bool threat = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (threat)
		demands["guard"] = FM_ROLE_PRIORITY_LIMIT;

	bool food_pressure = false;
	if (lua_istable(L, 3)) {
		lua_getfield(L, 3, "reliable");
		const bool reliable = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, 3, "meals");
		const bool has_meals = lua_isnumber(L, -1);
		const lua_Number meals = lua_tonumber(L, -1);
		lua_pop(L, 1);
		food_pressure = reliable && has_meals && std::isfinite(meals) &&
						meals < static_cast<lua_Number>(population) * 4.0;
	}
	if (food_pressure)
		demands["farmer"] = std::max<lua_Integer>(demands["farmer"], 100);

	const lua_Integer farmer_target = std::max<lua_Integer>(1, (population + 5) / 6);
	const lua_Integer worker_target = std::max<lua_Integer>(1, (population + 7) / 8);
	const lua_Integer targets[3] = {farmer_target, worker_target, worker_target};
	const char *order[3] = {"farmer", "lumberjack", "guard"};

	const int request_base = lua_gettop(L);
	if (pushCoreFunction(L, "native_village_select_role")) {
		lua_newtable(L);
		const int request = lua_gettop(L);
		setIntegerField(L, request, "population", population);
		lua_pushboolean(L, threat);
		lua_setfield(L, request, "threat");
		lua_pushliteral(L, "gatherer");
		lua_setfield(L, request, "fallback");
		lua_newtable(L);
		const int roles = lua_gettop(L);
		const char *role_order[] = {
				"farmer", "lumberjack", "guard", "builder", "miner", "gatherer"};
		for (int i = 0; i < 6; ++i) {
			lua_newtable(L);
			const int entry = lua_gettop(L);
			lua_pushstring(L, role_order[i]);
			lua_setfield(L, entry, "role");
			setIntegerField(L, entry, "current", counts[role_order[i]]);
			lua_Integer target = 0;
			for (int j = 0; j < 3; ++j)
				if (std::string(role_order[i]) == order[j])
					target = targets[j];
			setIntegerField(L, entry, "target", target);
			setIntegerField(L, entry, "demand", demands[role_order[i]]);
			setIntegerField(L, entry, "jobs", jobs[role_order[i]]);
			lua_rawseti(L, roles, i + 1);
		}
		lua_setfield(L, request, "roles");
		if (lua_pcall(L, 1, 1, 0) == 0 && lua_istable(L, -1)) {
			lua_getfield(L, -1, "role");
			if (validRole(L, -1)) {
				const std::string selected = roleName(L, -1);
				lua_settop(L, request_base);
				for (const char *role : role_order) {
					if (selected == role) {
						lua_pushlstring(L, selected.data(), selected.size());
						return 1;
					}
				}
			}
		}
	}
	lua_settop(L, request_base);
	for (int i = 0; i < 3; ++i) {
		if (counts[order[i]] < targets[i]) {
			lua_pushstring(L, order[i]);
			return 1;
		}
	}
	lua_pushliteral(L, "gatherer");
	return 1;
}
