#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include "lua_api/l_object.h"
#include "server/fm_mob_sao.h"
#include "server/fm_village_needs.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

int absolute_index(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

bool call_api(lua_State *L, int api, const char *name,
		std::initializer_list<int> arguments, int results)
{
	api = absolute_index(L, api);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	for (int argument : arguments)
		lua_pushvalue(L, absolute_index(L, argument));
	return lua_pcall(L, static_cast<int>(arguments.size()), results, 0) == 0;
}

bool call_core(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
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
	for (int argument : arguments)
		lua_pushvalue(L, absolute_index(L, argument));
	return lua_pcall(L, static_cast<int>(arguments.size()), results, 0) == 0;
}

bool clear_survival(lua_State *L, int worker, int object, bool cancel_task)
{
	worker = absolute_index(L, worker);
	object = absolute_index(L, object);
	lua_getfield(L, worker, "survival_action");
	const bool cancel = cancel_task && lua_type(L, -1) == LUA_TSTRING &&
						(std::string_view(lua_tostring(L, -1)) == "seek_shelter" ||
								std::string_view(lua_tostring(L, -1)) == "flee" ||
								std::string_view(lua_tostring(L, -1)) == "forage");
	lua_pop(L, 1);
	for (const char *field : {"survival_action", "survival_reason",
				 "survival_route_retry", "survival_started_at", "survival_last_hunger",
				 "survival_shelter_candidate"}) {
		lua_pushnil(L);
		lua_setfield(L, worker, field);
	}
	if (cancel) {
		lua_pushnil(L);
		const int target = absolute_index(L, -1);
		const bool ok = call_core(L, "set_native_mob_task_target", {object, target}, 0);
		lua_pop(L, 1);
		if (!ok)
			return false;
	}
	return true;
}

int survival_standing_accept(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int village = lua_upvalueindex(2);
	const int api = lua_upvalueindex(3);
	if (lua_isfunction(L, lua_upvalueindex(1))) {
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushvalue(L, 1);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const bool allowed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!allowed) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_getfield(L, api, "inside_village");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village);
		lua_pushvalue(L, 1);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		const bool inside = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!inside) {
			lua_pushboolean(L, false);
			return 1;
		}
	} else {
		lua_pop(L, 1);
	}
	if (!call_core(L, "is_protected",
				{1,
						[&]() {
							lua_pushliteral(L, "");
							return absolute_index(L, -1);
						}()},
				1))
		return lua_error(L);
	const bool protected_position = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushboolean(L, !protected_position);
	return 1;
}

int survival_climate_reject(lua_State *L)
{
	lua_pushboolean(L, false);
	return 1;
}

int survival_climate_accept(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "get_native_mob_climate");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushboolean(L, false);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 3, 1, 0) != 0)
		return lua_error(L);
	if (lua_type(L, -1) != LUA_TNUMBER || lua_tonumber(L, -1) != lua_tonumber(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const double heat = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!lua_isnil(L, lua_upvalueindex(1)) &&
			heat <= lua_tonumber(L, lua_upvalueindex(1)) + 2.0) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!lua_isnil(L, lua_upvalueindex(2)) &&
			heat >= lua_tonumber(L, lua_upvalueindex(2)) - 2.0) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, true);
	return 1;
}

int push_survival_climate_filter(lua_State *L, int info)
{
	info = absolute_index(L, info);
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	if (!lua_istable(L, core)) {
		lua_pop(L, 1);
		lua_pushcfunction(L, survival_climate_reject);
		return absolute_index(L, -1);
	}
	lua_getfield(L, core, "registered_native_mobs");
	const int definitions = absolute_index(L, -1);
	lua_getfield(L, core, "get_native_mob_climate");
	const bool has_climate = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (!lua_istable(L, definitions) || !has_climate) {
		lua_pop(L, 2);
		lua_pushcfunction(L, survival_climate_reject);
		return absolute_index(L, -1);
	}
	lua_getfield(L, info, "name");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 3);
		lua_pushcfunction(L, survival_climate_reject);
		return absolute_index(L, -1);
	}
	lua_gettable(L, definitions);
	const int definition = absolute_index(L, -1);
	if (!lua_istable(L, definition)) {
		lua_pop(L, 3);
		lua_pushcfunction(L, survival_climate_reject);
		return absolute_index(L, -1);
	}
	lua_getfield(L, definition, "cold_damage_rate");
	const bool has_cold = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0.0;
	lua_pop(L, 1);
	lua_getfield(L, definition, "cold_below");
	const bool cold_valid = has_cold && lua_isnumber(L, -1);
	const double cold = cold_valid ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, definition, "hot_damage_rate");
	const bool has_hot = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0.0;
	lua_pop(L, 1);
	lua_getfield(L, definition, "hot_above");
	const bool hot_valid = has_hot && lua_isnumber(L, -1);
	const double hot = hot_valid ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_pop(L, 3);
	if (!cold_valid && !hot_valid) {
		lua_pushnil(L);
		return absolute_index(L, -1);
	}
	if (cold_valid)
		lua_pushnumber(L, cold);
	else
		lua_pushnil(L);
	if (hot_valid)
		lua_pushnumber(L, hot);
	else
		lua_pushnil(L);
	lua_pushcclosure(L, survival_climate_accept, 2);
	return absolute_index(L, -1);
}

int invalid(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}

bool read_number(lua_State *L, int table, const char *field, double fallback,
		bool required, double *value)
{
	lua_getfield(L, table, field);
	const bool absent = lua_isnil(L, -1);
	const bool valid = !absent && lua_type(L, -1) == LUA_TNUMBER;
	if (valid)
		*value = lua_tonumber(L, -1);
	else if (absent && !required)
		*value = fallback;
	lua_pop(L, 1);
	return valid || (absent && !required);
}

bool read_boolean(lua_State *L, int table, const char *field, bool fallback,
		bool required, bool *value)
{
	lua_getfield(L, table, field);
	const bool absent = lua_isnil(L, -1);
	const bool valid = !absent && lua_type(L, -1) == LUA_TBOOLEAN;
	if (valid)
		*value = lua_toboolean(L, -1) != 0;
	else if (absent && !required)
		*value = fallback;
	lua_pop(L, 1);
	return valid || (absent && !required);
}

bool read_string(lua_State *L, int table, const char *field, const char *fallback,
		bool required, std::string *value)
{
	lua_getfield(L, table, field);
	const bool absent = lua_isnil(L, -1);
	const bool valid = !absent && lua_type(L, -1) == LUA_TSTRING;
	if (valid) {
		std::size_t size = 0;
		const char *text = lua_tolstring(L, -1, &size);
		if (size > 64) {
			lua_pop(L, 1);
			return false;
		}
		value->assign(text, size);
	} else if (absent && !required) {
		*value = fallback;
	}
	lua_pop(L, 1);
	return valid || (absent && !required);
}

bool read_integer(lua_State *L, int table, const char *field, std::uint32_t minimum,
		std::uint32_t maximum, std::uint32_t *value)
{
	double number = 0.0;
	if (!read_number(L, table, field, 0.0, true, &number) || !std::isfinite(number) ||
			number < minimum || number > maximum || std::floor(number) != number)
		return false;
	*value = static_cast<std::uint32_t>(number);
	return true;
}

void push_survival_decision(
		lua_State *L, const fm_village_needs::SurvivalDecision &decision)
{
	lua_createtable(L, 0, 4);
	lua_pushlstring(L, decision.action.data(), decision.action.size());
	lua_setfield(L, -2, "action");
	lua_pushlstring(L, decision.reason.data(), decision.reason.size());
	lua_setfield(L, -2, "reason");
	lua_pushnumber(L, decision.hunger_seconds);
	lua_setfield(L, -2, "hunger_seconds");
	lua_pushnumber(L, decision.environment_seconds);
	lua_setfield(L, -2, "environment_seconds");
}

} // namespace
