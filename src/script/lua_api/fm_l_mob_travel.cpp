// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <sstream>
#include <string>
#include <string_view>

#include "lua_api/fm_l_village_leases.h"
#include "porting.h"

namespace
{
int absolute_index(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

std::string field_text(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	std::string result = value ? std::string(value, length) : std::string();
	lua_pop(L, 1);
	return result;
}

std::string display_value(lua_State *L, int index)
{
	index = absolute_index(L, index);
	if (lua_type(L, index) == LUA_TSTRING || lua_type(L, index) == LUA_TNUMBER) {
		std::size_t length = 0;
		const char *value = lua_tolstring(L, index, &length);
		return value ? std::string(value, length) : std::string("nil");
	}
	if (lua_isboolean(L, index))
		return lua_toboolean(L, index) ? "true" : "false";
	return "nil";
}

bool call_travel_api(lua_State *L, int api, const char *name,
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

bool position_values(lua_State *L, int position, double *x, double *y, double *z);

bool push_core_function(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}

bool positions_equal(lua_State *L, int first, int second)
{
	double ax = 0.0, ay = 0.0, az = 0.0;
	double bx = 0.0, by = 0.0, bz = 0.0;
	return position_values(L, first, &ax, &ay, &az) &&
		   position_values(L, second, &bx, &by, &bz) && ax == bx && ay == by && az == bz;
}

void push_position_copy(lua_State *L, int position)
{
	double x = 0.0, y = 0.0, z = 0.0;
	if (!position_values(L, position, &x, &y, &z)) {
		lua_pushnil(L);
		return;
	}
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool position_values(lua_State *L, int position, double *x, double *y, double *z)
{
	position = absolute_index(L, position);
	if (!lua_istable(L, position))
		return false;
	const char *axes[] = {"x", "y", "z"};
	double *values[] = {x, y, z};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, position, axes[i]);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*values[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

bool field_integer(lua_State *L, int table, const char *name, std::int64_t *result)
{
	lua_getfield(L, table, name);
	const bool valid = lua_type(L, -1) == LUA_TNUMBER;
	const double value = valid ? lua_tonumber(L, -1) : 0.0;
	const bool exact = valid && std::isfinite(value) && value >= 1.0 &&
					   value <= 9007199254740991.0 && std::floor(value) == value;
	if (exact)
		*result = static_cast<std::int64_t>(value);
	lua_pop(L, 1);
	return exact;
}

bool travel_is_current(lua_State *L, int context, int travel)
{
	context = absolute_index(L, context);
	travel = absolute_index(L, travel);
	lua_getfield(L, context, "travels");
	const int travels = absolute_index(L, -1);
	lua_getfield(L, travel, "object");
	lua_pushvalue(L, -1);
	lua_rawget(L, travels);
	const bool current = lua_rawequal(L, -1, travel);
	lua_pop(L, 3);
	return current;
}

std::string task_status(lua_State *L, int object)
{
	object = absolute_index(L, object);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_native_mob_task_status");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return {};
	}
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	const std::string result = value ? std::string(value, length) : std::string();
	lua_pop(L, 1);
	return result;
}

bool set_task_target(lua_State *L, int object, int target, double reach, bool clear)
{
	object = absolute_index(L, object);
	if (target != 0)
		target = absolute_index(L, target);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "set_native_mob_task_target");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	if (clear)
		lua_pushnil(L);
	else
		lua_pushvalue(L, target);
	if (!clear)
		lua_pushnumber(L, reach);
	lua_call(L, clear ? 2 : 3, 1);
	const bool accepted = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return accepted;
}

bool object_position(lua_State *L, int object, int *position)
{
	object = absolute_index(L, object);
	lua_getfield(L, object, "get_pos");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
	} else {
		lua_pushvalue(L, object);
		lua_call(L, 1, 1);
	}
	*position = absolute_index(L, -1);
	return lua_istable(L, *position);
}

bool delivery_range(lua_State *L, int context, int travel, bool check_waypoints,
		bool *has_stockpile, bool *has_position)
{
	context = absolute_index(L, context);
	travel = absolute_index(L, travel);
	const int base = lua_gettop(L);
	*has_stockpile = false;
	*has_position = false;
	lua_getfield(L, travel, "job");
	const int job = absolute_index(L, -1);
	if (field_text(L, job, "kind") != "deliver") {
		lua_settop(L, base);
		return false;
	}
	if (check_waypoints) {
		lua_getfield(L, travel, "waypoints");
		if (lua_istable(L, -1)) {
			const std::size_t count = lua_objlen(L, -1);
			lua_getfield(L, travel, "waypoint_index");
			const lua_Integer index = lua_tointeger(L, -1);
			if (index < static_cast<lua_Integer>(count)) {
				lua_settop(L, base);
				return false;
			}
		}
		lua_settop(L, base);
	}
	lua_getfield(L, context, "load");
	lua_getfield(L, travel, "village");
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "stockpile");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	*has_stockpile = true;
	const int stockpile = absolute_index(L, -1);
	lua_getfield(L, travel, "object");
	const int object = absolute_index(L, -1);
	int position = 0;
	const bool valid_position = object_position(L, object, &position);
	*has_position = valid_position;
	if (!valid_position) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, context, "api");
	lua_getfield(L, -1, "stockpile_target_in_range");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, stockpile);
		lua_pushvalue(L, position);
		lua_call(L, 2, 1);
		const bool result = lua_toboolean(L, -1) != 0;
		lua_settop(L, base);
		return result;
	}
	lua_pop(L, 1);
	const char *fields[] = {"x", "y", "z"};
	double delta[3] = {};
	bool numeric = true;
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, stockpile, fields[i]);
		const bool stock_number = lua_isnumber(L, -1);
		const double stock_value = stock_number ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_getfield(L, position, fields[i]);
		const bool pos_number = lua_isnumber(L, -1);
		const double pos_value = pos_number ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (!stock_number || !pos_number) {
			numeric = false;
			break;
		}
		delta[i] = stock_value - pos_value;
	}
	const bool result =
			numeric &&
			delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2] <= 4.0;
	lua_settop(L, base);
	return result;
}

void clear_travel(lua_State *L, int context, int travel)
{
	context = absolute_index(L, context);
	travel = absolute_index(L, travel);
	lua_getfield(L, context, "travels");
	const int travels = absolute_index(L, -1);
	lua_getfield(L, travel, "object");
	lua_pushvalue(L, -1);
	lua_pushnil(L);
	lua_rawset(L, travels);
	lua_pop(L, 2);
}
} // namespace

int ModApiFmMob::l_native_mob_travel_sweep(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int travels = absolute_index(L, 1);
	const double now = static_cast<double>(porting::getTimeUs()) / 1000000.0;
	std::size_t stale = 0;
	lua_pushnil(L);
	while (lua_next(L, travels) != 0) {
		const int travel = absolute_index(L, -1);
		if (lua_istable(L, travel)) {
			const std::string village = field_text(L, travel, "village");
			const std::string resident = field_text(L, travel, "resident");
			std::int64_t job = 0;
			std::int64_t token = 0;
			lua_getfield(L, travel, "job");
			const bool has_job = lua_istable(L, -1) &&
								 field_integer(L, absolute_index(L, -1), "id", &job);
			lua_pop(L, 1);
			const bool valid = !village.empty() && !resident.empty() && has_job &&
							   field_integer(L, travel, "token", &token);
			if (!valid || !fm_village_core::registry(L).holds(
								  village, resident, job, token, now)) {
				// Cancel the native movement task using the ObjectRef key itself.
				lua_pushcfunction(L, l_set_native_mob_task_target);
				lua_pushvalue(L, -3);
				lua_pushnil(L);
				if (lua_pcall(L, 2, 1, 0) != 0)
					lua_pop(L, 1);
				else
					lua_pop(L, 1);
				// Remove the current entry while retaining lua_next's iteration key.
				lua_pushvalue(L, -2);
				lua_pushnil(L);
				lua_settable(L, travels);
				++stale;
			}
		}
		lua_pop(L, 1);
	}
	lua_pushinteger(L, static_cast<lua_Integer>(stale));
	return 1;
}

int ModApiFmMob::l_native_mob_travel_sweep_dispatch(lua_State *L)
{
	lua_pushcfunction(L, l_native_mob_travel_sweep);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 1, 1);
	return 1;
}

int ModApiFmMob::l_native_mob_register_travel_sweep(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_travel_sweep_dispatch, 1);
	const int callback = absolute_index(L, -1);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "register_native_periodic_step");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushnumber(L, 1.0);
	lua_pushvalue(L, callback);
	lua_pushnumber(L, 1.0);
	lua_call(L, 3, 1);
	return 1;
}

int ModApiFmMob::l_native_mob_refresh_recovered_route(lua_State *L)
{
	luaL_checkstack(L, 12, "recovered villager route refresh stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checkany(L, 3);
	for (const char *name : {"refresh_gather_standing", "refresh_build_standing",
				 "refresh_soil_standing", "refresh_wheat_standing",
				 "refresh_cook_standing", "refresh_water_standing",
				 "refresh_bootstrap_standing", "refresh_stock_standing"}) {
		lua_getfield(L, 1, name);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 3);
		lua_pushboolean(L, std::string_view(name) == "refresh_build_standing");
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_pop(L, 1);
			continue;
		}
		const bool changed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (changed) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_villager_travel_poll(lua_State *L)
{
	luaL_checkstack(L, 32, "villager travel poll stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checknumber(L, 2);
	const int context = lua_upvalueindex(1);
	const int travel = 1;
	lua_getfield(L, travel, "object");
	const int object = absolute_index(L, -1);
	if (!travel_is_current(L, context, travel)) {
		lua_pushliteral(L, "lease_lost");
		return 1;
	}
	std::string status = task_status(L, object);
	bool has_stockpile = false;
	bool has_position = false;
	if (status == "blocked" &&
			delivery_range(L, context, travel, true, &has_stockpile, &has_position))
		status = "arrived";
	if (status != "moving" && status != "arrived") {
		if (status.empty())
			lua_pushliteral(L, "unloaded");
		else
			lua_pushlstring(L, status.data(), status.size());
		return 1;
	}
	lua_getfield(L, context, "api");
	lua_getfield(L, -1, "renew");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "villager travel renewal API is unavailable");
	lua_getfield(L, travel, "village");
	lua_getfield(L, travel, "resident");
	lua_getfield(L, travel, "job");
	lua_getfield(L, -1, "id");
	lua_remove(L, -2);
	lua_getfield(L, travel, "token");
	lua_pushvalue(L, 2);
	lua_call(L, 5, 1);
	const bool renewed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!renewed) {
		set_task_target(L, object, 0, 0.0, true);
		clear_travel(L, context, travel);
		lua_pushliteral(L, "lease_lost");
		return 1;
	}
	lua_getfield(L, travel, "waypoints");
	const int waypoints = absolute_index(L, -1);
	if (status == "arrived" && lua_istable(L, waypoints)) {
		const std::size_t count = lua_objlen(L, waypoints);
		lua_getfield(L, travel, "waypoint_index");
		const lua_Integer index = lua_tointeger(L, -1);
		lua_pop(L, 1);
		if (index < static_cast<lua_Integer>(count)) {
			const lua_Integer next_index = index + 1;
			lua_rawgeti(L, waypoints, static_cast<int>(next_index));
			const int target = absolute_index(L, -1);
			const bool final_waypoint = next_index == static_cast<lua_Integer>(count);
			lua_getfield(L, travel, "final_reach");
			const double final_reach = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1.0;
			lua_pop(L, 1);
			if (!set_task_target(L, object, 0, 0.0, true) ||
					!set_task_target(L, object, target,
							final_waypoint ? final_reach : 1.0, false)) {
				lua_pushliteral(L, "blocked");
				return 1;
			}
			lua_pushinteger(L, next_index);
			lua_setfield(L, travel, "waypoint_index");
			lua_pushliteral(L, "moving");
			return 1;
		}
	}
	lua_getfield(L, travel, "job");
	const int job = absolute_index(L, -1);
	const bool deliver = field_text(L, job, "kind") == "deliver";
	if (status == "arrived" && deliver) {
		const bool in_range =
				delivery_range(L, context, travel, false, &has_stockpile, &has_position);
		if (has_stockpile && !in_range) {
			lua_getfield(L, travel, "stockpile_close_approach");
			const bool already_approached = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (already_approached) {
				lua_pushliteral(L, "blocked");
				return 1;
			}
			lua_getfield(L, travel, "waypoints");
			if (lua_istable(L, -1)) {
				const int waypoint_table = absolute_index(L, -1);
				lua_getfield(L, travel, "waypoint_index");
				const int index = static_cast<int>(lua_tointeger(L, -1));
				lua_pop(L, 1);
				lua_rawgeti(L, waypoint_table, index);
			} else {
				lua_pop(L, 1);
				lua_getfield(L, job, "target");
			}
			const int target = absolute_index(L, -1);
			if (!set_task_target(L, object, 0, 0.0, true) ||
					!set_task_target(L, object, target, 0.25, false)) {
				lua_pushliteral(L, "blocked");
				return 1;
			}
			lua_pushboolean(L, true);
			lua_setfield(L, travel, "stockpile_close_approach");
			lua_pushliteral(L, "moving");
			return 1;
		}
	}
	lua_pushlstring(L, status.data(), status.size());
	return 1;
}

int ModApiFmMob::l_native_mob_villager_travel_end(lua_State *L)
{
	luaL_checkstack(L, 24, "villager travel end stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	const int context = lua_upvalueindex(1);
	const int travel = 1;
	if (!travel_is_current(L, context, travel)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "lease lost");
		return 2;
	}
	lua_getfield(L, travel, "object");
	const int object = absolute_index(L, -1);
	const bool completed = lua_toboolean(L, 2) != 0;
	if (completed && task_status(L, object) != "arrived") {
		bool has_stockpile = false;
		bool has_position = false;
		const bool in_range =
				delivery_range(L, context, travel, false, &has_stockpile, &has_position);
		if (!has_stockpile || !has_position || !in_range) {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "resident has not arrived");
			return 2;
		}
	}
	set_task_target(L, object, 0, 0.0, true);
	clear_travel(L, context, travel);
	lua_getfield(L, context, "api");
	lua_getfield(L, -1, completed ? "complete" : "release");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "villager travel completion API is unavailable");
	lua_getfield(L, travel, "village");
	lua_getfield(L, travel, "resident");
	lua_getfield(L, travel, "job");
	lua_getfield(L, -1, "id");
	lua_remove(L, -2);
	lua_getfield(L, travel, "token");
	lua_call(L, 4, LUA_MULTRET);
	return lua_gettop(L) - 2;
}

int ModApiFmMob::l_native_mob_villager_travel_context(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	lua_newtable(L);
	const int context = lua_gettop(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, context, "api");
	lua_pushvalue(L, 2);
	lua_setfield(L, context, "travels");
	lua_pushvalue(L, 3);
	lua_setfield(L, context, "load");
	lua_newtable(L);
	const int api = lua_gettop(L);
	lua_pushvalue(L, context);
	lua_pushcclosure(L, l_native_mob_villager_travel_poll, 1);
	lua_setfield(L, api, "poll");
	lua_pushvalue(L, context);
	lua_pushcclosure(L, l_native_mob_villager_travel_end, 1);
	lua_setfield(L, api, "end_travel");
	return 1;
}

int ModApiFmMob::l_native_mob_villager_refresh_seed_approach(lua_State *L)
{
	luaL_checkstack(L, 24, "villager seed approach refresh stack");
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isuserdata(L, 4))
		return luaL_error(L, "invalid villager seed approach refresh arguments");
	const int village_id = absolute_index(L, 1);
	const int api = absolute_index(L, 2);
	const int active = absolute_index(L, 3);
	const int object = absolute_index(L, 4);
	lua_getfield(L, api, "find_standing");
	const bool has_standing = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (!has_standing) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!push_core_function(L, "native_village_store_fields"))
		return luaL_error(L, "village field access is unavailable");
	lua_pushvalue(L, village_id);
	lua_createtable(L, 5, 0);
	const char *village_fields[] = {
			"jobs", "residents", "resource_areas", "setup_actor", "stockpile"};
	for (int i = 0; i < 5; ++i) {
		lua_pushstring(L, village_fields[i]);
		lua_rawseti(L, -2, i + 1);
	}
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "jobs");
	const int jobs = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	const int residents = absolute_index(L, -1);
	lua_getfield(L, village, "stockpile");
	const int stockpile = absolute_index(L, -1);
	int origin = 0;
	const bool has_origin = object_position(L, object, &origin);
	if (!has_origin) {
		lua_pop(L, 4);
		lua_pushboolean(L, false);
		return 1;
	}
	for (std::size_t i = 1; i <= lua_objlen(L, jobs); ++i) {
		lua_rawgeti(L, jobs, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = absolute_index(L, -1);
		if (field_text(L, job, "kind") != "replant") {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, job, "seed_before");
		const bool has_seed_before = !lua_isnil(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, job, "field_target");
		const bool has_field_target = !lua_isnil(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, job, "id");
		lua_pushvalue(L, -1);
		lua_rawget(L, active);
		const bool leased = !lua_isnil(L, -1);
		lua_pop(L, 2);
		if (has_seed_before || !has_field_target || leased) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, job, "resident");
		lua_pushvalue(L, -1);
		lua_rawget(L, residents);
		lua_remove(L, -2);
		const int resident = absolute_index(L, -1);
		bool transferring = false;
		bool carrying = false;
		if (lua_istable(L, resident)) {
			lua_getfield(L, resident, "transfer");
			transferring = !lua_isnil(L, -1) && lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, resident, "carried");
			carrying = lua_isstring(L, -1) && lua_tostring(L, -1)[0] != '\0';
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		lua_getfield(L, job, "plant_phase");
		const bool planting = !lua_isnil(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, job, "work_pos");
		const int work_pos = absolute_index(L, -1);
		lua_getfield(L, job, "expected");
		const int expected = absolute_index(L, -1);
		if (!transferring && !carrying && !planting && lua_istable(L, work_pos) &&
				lua_istable(L, expected)) {
			if (!push_core_function(L, "get_node_or_nil"))
				return luaL_error(L, "node lookup is unavailable");
			lua_pushvalue(L, work_pos);
			if (lua_pcall(L, 1, 1, 0) != 0)
				return lua_error(L);
			const int node = absolute_index(L, -1);
			const bool valid_node =
					lua_istable(L, node) && field_text(L, node, "name") != "ignore";
			if (valid_node) {
				lua_getfield(L, node, "name");
				lua_getfield(L, expected, "name");
				const bool name_changed = !lua_rawequal(L, -1, -2);
				lua_pop(L, 2);
				lua_getfield(L, node, "param2");
				const lua_Number node_param2 =
						lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
				lua_pop(L, 1);
				lua_getfield(L, expected, "param2");
				const lua_Number expected_param2 =
						lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
				lua_pop(L, 1);
				if (name_changed || node_param2 != expected_param2) {
					lua_getfield(L, job, "id");
					const int job_id = absolute_index(L, -1);
					if (!push_core_function(L, "native_village_store_set_job_fields"))
						return luaL_error(L, "village job update is unavailable");
					lua_pushvalue(L, village_id);
					lua_pushvalue(L, job_id);
					lua_createtable(L, 0, 1);
					lua_pushboolean(L, false);
					lua_setfield(L, -2, "resident");
					if (lua_pcall(L, 3, 1, 0) != 0)
						return lua_error(L);
					const bool stored = lua_toboolean(L, -1) != 0;
					lua_pop(L, 2);
					if (!stored) {
						lua_pushnil(L);
						lua_pushliteral(L, "village storage unavailable");
						lua_pushvalue(L, job);
						return 3;
					}
				}
			}
		}
		lua_getfield(L, job, "actor");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_getfield(L, village, "setup_actor");
		}
		const int actor = absolute_index(L, -1);
		if (!lua_istable(L, stockpile) ||
				!call_travel_api(
						L, api, "find_stockpile_standing", {stockpile, actor, origin}, 1))
			return luaL_error(L, "stockpile standing lookup failed");
		const int standing = absolute_index(L, -1);
		if (lua_istable(L, standing)) {
			lua_getfield(L, job, "target");
			const int old_target = absolute_index(L, -1);
			if (!positions_equal(L, standing, old_target)) {
				lua_getfield(L, job, "id");
				const int job_id = absolute_index(L, -1);
				if (!push_core_function(L, "native_village_store_set_job_fields"))
					return luaL_error(L, "village job update is unavailable");
				lua_pushvalue(L, village_id);
				lua_pushvalue(L, job_id);
				lua_createtable(L, 0, 1);
				push_position_copy(L, standing);
				lua_setfield(L, -2, "target");
				if (lua_pcall(L, 3, 1, 0) != 0)
					return lua_error(L);
				const bool stored = lua_toboolean(L, -1) != 0;
				lua_pop(L, 2);
				if (!stored) {
					lua_pushnil(L);
					lua_pushliteral(L, "village storage unavailable");
					lua_pushvalue(L, job);
					return 3;
				}
			}
		}
		lua_settop(L, 0);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_villager_prepare_claimed_job(lua_State *L)
{
	luaL_checkstack(L, 32, "villager claimed job preparation stack");
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_istable(L, 3) || !lua_isnumber(L, 4) || !lua_isuserdata(L, 5) ||
			(!lua_isnil(L, 6) && !lua_istable(L, 6)) || !lua_istable(L, 7) ||
			!lua_isfunction(L, 8))
		return luaL_error(L, "invalid villager claimed job preparation arguments");
	const int village_id = absolute_index(L, 1);
	const int resident_id = absolute_index(L, 2);
	const int job = absolute_index(L, 3);
	const int token = absolute_index(L, 4);
	const int object = absolute_index(L, 5);
	const int village = absolute_index(L, 6);
	const int api = absolute_index(L, 7);
	const int expire = absolute_index(L, 8);
	const std::string kind = field_text(L, job, "kind");
	const bool stock_kind = kind == "deliver" || kind == "process" || kind == "cook" ||
							kind == "return_fuel" || kind == "build" ||
							kind == "fetch_tool" || kind == "fetch_wheat_seed" ||
							kind == "fetch_crop_seed";
	// Build jobs retain a stock target when materials still need to be collected.
	lua_getfield(L, job, "build_item");
	const bool has_build_item = !lua_isnil(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, job, "stock_target");
	const int stock_target = absolute_index(L, -1);
	lua_getfield(L, job, "target");
	const int current_target = absolute_index(L, -1);
	const bool build_stock_target = kind == "build" && !has_build_item &&
									lua_istable(L, stock_target) &&
									positions_equal(L, current_target, stock_target);
	lua_pop(L, 2);
	int stockpile = 0;
	bool at_stockpile = false;
	if (lua_istable(L, village)) {
		lua_getfield(L, village, "stockpile");
		stockpile = absolute_index(L, -1);
		lua_getfield(L, job, "target");
		at_stockpile = lua_istable(L, stockpile) &&
					   positions_equal(L, absolute_index(L, -1), stockpile);
		lua_pop(L, 2);
	}
	const bool placing_stockpile =
			kind == "build" &&
			field_text(L, job, "managed_adapter") == "bootstrap_stockpile";
	const bool should_retarget = lua_istable(L, village) && stock_kind &&
								 !placing_stockpile &&
								 (at_stockpile || build_stock_target);
	lua_getfield(L, api, "find_standing");
	const bool has_standing_api = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (should_retarget && has_standing_api) {
		lua_getfield(L, job, "actor");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_getfield(L, village, "setup_actor");
		}
		const int actor = absolute_index(L, -1);
		lua_getfield(L, village, "stockpile");
		const int current_stockpile = absolute_index(L, -1);
		int origin = 0;
		object_position(L, object, &origin);
		const bool has_standing_function = [&]() {
			lua_getfield(L, api, "find_stockpile_standing");
			const bool result = lua_isfunction(L, -1);
			lua_pop(L, 1);
			return result;
		}();
		bool has_standing = false;
		if (has_standing_function && call_travel_api(L, api, "find_stockpile_standing",
											 {current_stockpile, actor, origin}, 1))
			has_standing = lua_istable(L, -1);
		if (!has_standing) {
			lua_settop(L, 8);
			lua_getfield(L, job, "id");
			const int job_id = absolute_index(L, -1);
			call_travel_api(
					L, api, "release", {village_id, resident_id, job_id, token}, 1);
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile inaccessible");
			lua_pushvalue(L, job);
			return 3;
		}
		const int standing = absolute_index(L, -1);
		lua_getfield(L, job, "id");
		const int job_id = absolute_index(L, -1);
		if (!push_core_function(L, "native_village_store_set_job_fields"))
			return luaL_error(L, "village job update is unavailable");
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, job_id);
		lua_createtable(L, 0, 3);
		push_position_copy(L, standing);
		lua_pushvalue(L, -1);
		lua_setfield(L, job, "target");
		lua_setfield(L, -2, "target");
		lua_pushnumber(L, 1);
		lua_pushvalue(L, -1);
		lua_setfield(L, job, "reach");
		lua_setfield(L, -2, "reach");
		push_position_copy(L, standing);
		lua_pushvalue(L, -1);
		lua_setfield(L, job, "stock_target");
		lua_setfield(L, -2, "stock_target");
		if (lua_pcall(L, 3, 1, 0) != 0)
			return lua_error(L);
		const bool stored = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!stored) {
			call_travel_api(
					L, api, "release", {village_id, resident_id, job_id, token}, 1);
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "village storage unavailable");
			lua_pushvalue(L, job);
			return 3;
		}
		lua_pushvalue(L, expire);
		lua_pushvalue(L, village_id);
		lua_call(L, 1, 1);
		lua_pushvalue(L, job_id);
		lua_rawget(L, -2);
		if (lua_istable(L, -1)) {
			push_position_copy(L, standing);
			lua_setfield(L, -2, "target");
		}
		lua_pop(L, 2);
		lua_pop(L, 4);
	}
	if (kind == "build" && !has_build_item) {
		lua_getfield(L, job, "standing");
		const int build_standing = absolute_index(L, -1);
		lua_getfield(L, job, "item");
		const int item = absolute_index(L, -1);
		if (lua_istable(L, village) && lua_istable(L, build_standing) &&
				push_core_function(L, "native_village_store_resident")) {
			lua_pushvalue(L, village_id);
			lua_pushvalue(L, resident_id);
			if (lua_pcall(L, 2, 1, 0) != 0)
				return lua_error(L);
			const int resident = absolute_index(L, -1);
			lua_getfield(L, api, "resident_inventory_item_count");
			const bool has_item_count = lua_isfunction(L, -1);
			lua_pop(L, 1);
			if (has_item_count &&
					!call_travel_api(
							L, api, "resident_inventory_item_count", {resident, item}, 1))
				return lua_error(L);
			if (has_item_count && lua_tonumber(L, -1) > 0) {
				lua_pop(L, 1);
				lua_getfield(L, job, "target");
				const int target = absolute_index(L, -1);
				if (!positions_equal(L, target, build_standing)) {
					lua_getfield(L, job, "id");
					const int job_id = absolute_index(L, -1);
					if (!push_core_function(L, "native_village_store_set_job_fields"))
						return luaL_error(L, "village job update is unavailable");
					lua_pushvalue(L, village_id);
					lua_pushvalue(L, job_id);
					lua_createtable(L, 0, 2);
					push_position_copy(L, build_standing);
					lua_pushvalue(L, -1);
					lua_setfield(L, job, "target");
					lua_setfield(L, -2, "target");
					lua_pushnumber(L, 1);
					lua_pushvalue(L, -1);
					lua_setfield(L, job, "reach");
					lua_setfield(L, -2, "reach");
					if (lua_pcall(L, 3, 1, 0) != 0)
						return lua_error(L);
					const bool stored = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					if (!stored) {
						call_travel_api(L, api, "release",
								{village_id, resident_id, job_id, token}, 1);
						lua_pop(L, 1);
						lua_pushnil(L);
						lua_pushliteral(L, "village storage unavailable");
						lua_pushvalue(L, job);
						return 3;
					}
					lua_pushvalue(L, expire);
					lua_pushvalue(L, village_id);
					lua_call(L, 1, 1);
					lua_pushvalue(L, job_id);
					lua_rawget(L, -2);
					if (lua_istable(L, -1)) {
						push_position_copy(L, build_standing);
						lua_setfield(L, -2, "target");
					}
					lua_pop(L, 2);
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 2);
	}
	lua_pushvalue(L, job);
	return 1;
}

int ModApiFmMob::l_native_mob_villager_travel_start(lua_State *L)
{
	luaL_checkstack(L, 24, "villager travel start stack");
	if (!lua_istable(L, 1) || !lua_isuserdata(L, 2) || !lua_istable(L, 5) ||
			(!lua_isnil(L, 7) && !lua_istable(L, 7)) || !lua_isnumber(L, 8) ||
			!lua_istable(L, 9) || !lua_isnumber(L, 10))
		return luaL_error(L, "invalid villager travel start arguments");
	const int travels = absolute_index(L, 1);
	const int object = absolute_index(L, 2);
	const int village = absolute_index(L, 3);
	const int resident = absolute_index(L, 4);
	const int job = absolute_index(L, 5);
	const int token = absolute_index(L, 6);
	const int waypoints = absolute_index(L, 7);
	const double final_reach = lua_tonumber(L, 8);
	const int movement_target = absolute_index(L, 9);
	const double movement_reach = lua_tonumber(L, 10);
	bool accepted = set_task_target(L, object, movement_target, movement_reach, false);
	if (!accepted && task_status(L, object) == "moving" &&
			set_task_target(L, object, 0, 0.0, true))
		accepted = set_task_target(L, object, movement_target, movement_reach, false);
	if (!accepted) {
		lua_pushnil(L);
		lua_pushliteral(L, "movement rejected");
		return 2;
	}
	lua_newtable(L);
	const int travel = absolute_index(L, -1);
	lua_pushvalue(L, village);
	lua_setfield(L, travel, "village");
	lua_pushvalue(L, resident);
	lua_setfield(L, travel, "resident");
	lua_pushvalue(L, job);
	lua_setfield(L, travel, "job");
	lua_pushvalue(L, token);
	lua_setfield(L, travel, "token");
	lua_pushvalue(L, object);
	lua_setfield(L, travel, "object");
	if (lua_istable(L, waypoints)) {
		lua_pushvalue(L, waypoints);
		lua_setfield(L, travel, "waypoints");
		lua_pushinteger(L, 1);
		lua_setfield(L, travel, "waypoint_index");
	}
	lua_pushnumber(L, final_reach);
	lua_setfield(L, travel, "final_reach");
	lua_pushvalue(L, object);
	lua_pushvalue(L, travel);
	lua_rawset(L, travels);
	lua_pushvalue(L, travel);
	return 1;
}

int ModApiFmMob::l_native_mob_villager_travel_launch(lua_State *L)
{
	luaL_checkstack(L, 36, "villager travel launch stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			lua_type(L, 4) != LUA_TSTRING || !lua_istable(L, 5) || !lua_isnumber(L, 6) ||
			!lua_isuserdata(L, 7) || (!lua_isnil(L, 8) && !lua_istable(L, 8)) ||
			(!lua_isnil(L, 9) && !lua_isnumber(L, 9)))
		return luaL_error(L, "invalid villager travel launch arguments");
	const int travels = absolute_index(L, 1);
	const int api = absolute_index(L, 2);
	const int village_id = absolute_index(L, 3);
	const int resident_id = absolute_index(L, 4);
	const int job = absolute_index(L, 5);
	const int token = absolute_index(L, 6);
	const int object = absolute_index(L, 7);
	const int village = absolute_index(L, 8);
	const double requested_reach = lua_isnumber(L, 9) ? lua_tonumber(L, 9) : 1.0;
	lua_getfield(L, job, "target");
	const int final_target = absolute_index(L, -1);
	lua_getfield(L, job, "reach");
	double final_reach = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : requested_reach;
	lua_pop(L, 1);
	if (final_reach <= 0.0)
		final_reach = 1.0;
	if (field_text(L, job, "managed_adapter") == "quarry_descent_clearance")
		final_reach = std::max(final_reach, 2.0);
	if (!std::isfinite(final_reach))
		return luaL_error(L, "invalid villager travel reach");
	lua_pushcfunction(L, l_native_mob_villager_travel_route);
	lua_pushvalue(L, api);
	lua_pushvalue(L, village);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, job);
	lua_pushvalue(L, object);
	lua_pushvalue(L, final_target);
	lua_pushnumber(L, final_reach);
	if (lua_pcall(L, 8, 4, 0) != 0)
		return lua_error(L);
	const int waypoints = absolute_index(L, -4);
	const bool route_blocked = lua_toboolean(L, -1) != 0;
	if (route_blocked) {
		lua_pop(L, 4);
		lua_getfield(L, job, "id");
		const int job_id = absolute_index(L, -1);
		if (call_travel_api(
					L, api, "release", {village_id, resident_id, job_id, token}, 1))
			lua_pop(L, 1);
		else if (lua_gettop(L) > job_id)
			return lua_error(L);
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "quarry route unavailable");
		lua_pushvalue(L, job);
		return 3;
	}
	int movement_target = final_target;
	double movement_reach = final_reach;
	if (lua_istable(L, waypoints)) {
		lua_rawgeti(L, waypoints, 1);
		movement_target = absolute_index(L, -1);
		movement_reach = 1.0;
	}
	lua_pushcfunction(L, l_native_mob_villager_travel_start);
	lua_pushvalue(L, travels);
	lua_pushvalue(L, object);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, job);
	lua_pushvalue(L, token);
	lua_pushvalue(L, waypoints);
	lua_pushnumber(L, final_reach);
	lua_pushvalue(L, movement_target);
	lua_pushnumber(L, movement_reach);
	if (lua_pcall(L, 10, 2, 0) != 0)
		return lua_error(L);
	if (!lua_isnil(L, -2)) {
		lua_pushvalue(L, -2);
		return 1;
	}
	const int movement_error = absolute_index(L, -1);
	lua_getfield(L, job, "id");
	const int job_id = absolute_index(L, -1);
	const int release_base = lua_gettop(L);
	if (call_travel_api(L, api, "release", {village_id, resident_id, job_id, token}, 1))
		lua_pop(L, 1);
	else if (lua_gettop(L) > release_base)
		return lua_error(L);
	lua_pushnil(L);
	lua_pushvalue(L, movement_error);
	lua_pushvalue(L, job);
	return 3;
}

int ModApiFmMob::l_native_mob_villager_start_travel(lua_State *L)
{
	luaL_checkstack(L, 40, "villager start travel stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			lua_type(L, 4) != LUA_TSTRING || !lua_isuserdata(L, 5) ||
			!lua_isnumber(L, 6) || !lua_isfunction(L, 10))
		return luaL_error(L, "invalid villager start travel arguments");
	const int travels = absolute_index(L, 1);
	const int api = absolute_index(L, 2);
	const int village_id = absolute_index(L, 3);
	const int resident_id = absolute_index(L, 4);
	const int object = absolute_index(L, 5);
	const int duration = absolute_index(L, 6);
	const int reach = absolute_index(L, 7);
	const int eligible = absolute_index(L, 8);
	const int neural_job_brain = absolute_index(L, 9);
	const int expire = absolute_index(L, 10);
	auto travel_error = [L](const char *stage) {
		const char *message = lua_tostring(L, -1);
		return luaL_error(
				L, "villager travel %s: %s", stage, message ? message : "unknown error");
	};

	lua_pushcfunction(L, l_native_mob_villager_travel_prepare);
	lua_pushvalue(L, travels);
	lua_pushvalue(L, api);
	lua_pushvalue(L, object);
	lua_pushvalue(L, duration);
	if (lua_pcall(L, 4, 2, 0) != 0)
		return travel_error("prepare");
	if (!lua_toboolean(L, -2))
		return 2;
	lua_pop(L, 2);

	if (!push_core_function(L, "native_village_store_fields"))
		return luaL_error(L, "village field access is unavailable");
	lua_pushvalue(L, village_id);
	lua_createtable(L, 5, 0);
	for (int i = 0; i < 5; ++i) {
		static const char *fields[] = {
				"jobs", "residents", "resource_areas", "setup_actor", "stockpile"};
		lua_pushstring(L, fields[i]);
		lua_rawseti(L, -2, i + 1);
	}
	if (lua_pcall(L, 2, 1, 0) != 0)
		return travel_error("load village");
	const int village = absolute_index(L, -1);

	lua_pushvalue(L, expire);
	lua_pushvalue(L, village_id);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return travel_error("expire leases");
	const int active = absolute_index(L, -1);
	lua_pushcfunction(L, l_native_mob_villager_refresh_seed_approach);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, api);
	lua_pushvalue(L, active);
	lua_pushvalue(L, object);
	if (lua_pcall(L, 4, 3, 0) != 0)
		return travel_error("refresh seed approach");
	if (lua_isnil(L, -3))
		return 3;
	lua_pop(L, 3);

	lua_getfield(L, api, "claim");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "villager job claim API is unavailable");
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, duration);
	lua_pushvalue(L, eligible);
	int origin = 0;
	object_position(L, object, &origin);
	lua_pushboolean(L, true);
	lua_pushvalue(L, object);
	lua_pushvalue(L, neural_job_brain);
	if (lua_pcall(L, 8, 2, 0) != 0)
		return travel_error("claim job");
	if (lua_isnil(L, -2))
		return 2;
	const int job = absolute_index(L, -2);
	const int token = absolute_index(L, -1);

	lua_pushcfunction(L, l_native_mob_villager_prepare_claimed_job);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, job);
	lua_pushvalue(L, token);
	lua_pushvalue(L, object);
	lua_pushvalue(L, village);
	lua_pushvalue(L, api);
	lua_pushvalue(L, expire);
	if (lua_pcall(L, 8, 3, 0) != 0)
		return travel_error("prepare claimed job");
	if (lua_isnil(L, -3))
		return 3;
	const int prepared_job = absolute_index(L, -3);

	lua_pushcfunction(L, l_native_mob_villager_travel_launch);
	lua_pushvalue(L, travels);
	lua_pushvalue(L, api);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, prepared_job);
	lua_pushvalue(L, token);
	lua_pushvalue(L, object);
	lua_pushvalue(L, village);
	lua_pushvalue(L, reach);
	if (lua_pcall(L, 9, 3, 0) != 0)
		return travel_error("launch");
	if (!lua_isnil(L, -3)) {
		lua_pushvalue(L, -3);
		return 1;
	}
	return 3;
}

int ModApiFmMob::l_native_mob_villager_travel_prepare(lua_State *L)
{
	luaL_checkstack(L, 20, "villager travel prepare stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 4))
		return luaL_error(L, "invalid villager travel prepare arguments");
	const int travels = absolute_index(L, 1);
	const int api = absolute_index(L, 2);
	const int object = absolute_index(L, 3);
	const int duration = absolute_index(L, 4);
	if (lua_isnil(L, object)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid object");
		return 2;
	}
	lua_pushvalue(L, object);
	lua_rawget(L, travels);
	if (lua_istable(L, -1)) {
		const int previous = absolute_index(L, -1);
		lua_getfield(L, api, "renew");
		if (!lua_isfunction(L, -1))
			return luaL_error(L, "villager travel renewal API is unavailable");
		lua_getfield(L, previous, "village");
		lua_getfield(L, previous, "resident");
		lua_getfield(L, previous, "job");
		if (lua_istable(L, -1))
			lua_getfield(L, -1, "id");
		else
			lua_pushnil(L);
		lua_remove(L, -2);
		lua_getfield(L, previous, "token");
		lua_pushvalue(L, duration);
		if (lua_pcall(L, 5, 1, 0) != 0)
			return lua_error(L);
		const bool renewed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (renewed) {
			lua_pushnil(L);
			lua_pushliteral(L, "object already assigned");
			return 2;
		}
		set_task_target(L, object, 0, 0.0, true);
		lua_pushvalue(L, object);
		lua_pushnil(L);
		lua_rawset(L, travels);
	} else {
		lua_pop(L, 1);
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_villager_travel_route(lua_State *L)
{
	luaL_checkstack(L, 32, "villager travel route stack");
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && !lua_istable(L, 2)) ||
			!lua_isstring(L, 3) || !lua_isstring(L, 4) || !lua_istable(L, 5) ||
			!lua_isuserdata(L, 6) || !lua_istable(L, 7) || !lua_isnumber(L, 8))
		return luaL_error(L, "invalid villager travel route arguments");
	const int api = absolute_index(L, 1);
	const int village = absolute_index(L, 2);
	const int village_id = absolute_index(L, 3);
	const int resident_id = absolute_index(L, 4);
	const int job = absolute_index(L, 5);
	const int object = absolute_index(L, 6);
	const int final_target = absolute_index(L, 7);
	const double final_reach = lua_tonumber(L, 8);
	double target_x = 0.0, target_y = 0.0, target_z = 0.0;
	if (!std::isfinite(final_reach) ||
			!position_values(L, final_target, &target_x, &target_y, &target_z))
		return luaL_error(L, "invalid villager travel destination");
	int origin = 0;
	const bool has_origin = object_position(L, object, &origin);
	const int waypoint_function_base = lua_gettop(L);
	const bool has_waypoint_callback = call_travel_api(L, api,
			"quarry_descent_travel_waypoints", {village_id, origin, final_target}, 2);
	if (!has_waypoint_callback && lua_gettop(L) > waypoint_function_base)
		return lua_error(L);
	int waypoints = 0;
	int route_reason = 0;
	if (has_waypoint_callback) {
		waypoints = absolute_index(L, -2);
		route_reason = absolute_index(L, -1);
	} else {
		lua_pushnil(L);
		waypoints = absolute_index(L, -1);
		lua_pushnil(L);
		route_reason = absolute_index(L, -1);
	}
	const int waypoint_state_top = lua_gettop(L);
	lua_getfield(L, api, "quarry_descent_area_id");
	const int quarry_area_id = absolute_index(L, -1);
	bool returning_from_quarry = false;
	bool destination_inside_quarry = false;
	double origin_x = 0.0, origin_y = 0.0, origin_z = 0.0;
	if (lua_istable(L, village) && !lua_isnil(L, quarry_area_id) && has_origin &&
			position_values(L, origin, &origin_x, &origin_y, &origin_z)) {
		const int origin_node_base = lua_gettop(L);
		lua_createtable(L, 0, 3);
		const int origin_node = absolute_index(L, -1);
		lua_pushnumber(L, std::floor(origin_x + 0.5));
		lua_setfield(L, origin_node, "x");
		lua_pushnumber(L, std::floor(origin_y + 0.5));
		lua_setfield(L, origin_node, "y");
		lua_pushnumber(L, std::floor(origin_z + 0.5));
		lua_setfield(L, origin_node, "z");
		if (call_travel_api(L, api, "in_approved_area",
					{village, origin_node, quarry_area_id}, 1))
			returning_from_quarry = lua_toboolean(L, -1) != 0;
		else if (lua_gettop(L) > origin_node_base)
			return lua_error(L);
		lua_settop(L, origin_node_base);
		lua_createtable(L, 0, 3);
		const int destination_node = absolute_index(L, -1);
		lua_pushnumber(L, std::floor(target_x + 0.5));
		lua_setfield(L, destination_node, "x");
		lua_pushnumber(L, std::floor(target_y + 0.5));
		lua_setfield(L, destination_node, "y");
		lua_pushnumber(L, std::floor(target_z + 0.5));
		lua_setfield(L, destination_node, "z");
		const int destination_node_base = lua_gettop(L) - 1;
		if (call_travel_api(L, api, "in_approved_area",
					{village, destination_node, quarry_area_id}, 1))
			destination_inside_quarry = lua_toboolean(L, -1) != 0;
		else if (lua_gettop(L) > destination_node_base)
			return lua_error(L);
		lua_settop(L, destination_node_base);
	}
	const bool quarry_route_required = returning_from_quarry || destination_inside_quarry;
	bool already_at_target = false;
	if (has_origin && call_travel_api(L, api, "near",
							  {origin, final_target, absolute_index(L, 8)}, 1)) {
		already_at_target = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	} else if (lua_gettop(L) > waypoint_state_top) {
		return lua_error(L);
	}
	const bool has_waypoints = lua_istable(L, waypoints);
	if (has_waypoint_callback && (quarry_route_required || has_waypoints)) {
		std::ostringstream message;
		message << "[fm_villagers] event=quarry_travel_route village="
				<< display_value(L, village_id)
				<< " resident=" << display_value(L, resident_id)
				<< " job=" << field_text(L, job, "id")
				<< " kind=" << field_text(L, job, "kind")
				<< " result=" << (has_waypoints ? "planned" : "unavailable")
				<< " legs=" << (has_waypoints ? lua_objlen(L, waypoints) : 0)
				<< " origin=";
		if (has_origin)
			message << origin_x << "," << origin_y << "," << origin_z;
		else
			message << "nil";
		message << " target=" << target_x << "," << target_y << "," << target_z
				<< " reason=" << display_value(L, route_reason);
		const int log_base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "log");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			const std::string text = message.str();
			lua_pushliteral(L, "action");
			lua_pushlstring(L, text.data(), text.size());
			if (lua_pcall(L, 2, 0, 0) != 0)
				return lua_error(L);
		} else {
			lua_pop(L, 1);
		}
		lua_settop(L, log_base);
	}
	const bool blocked = quarry_route_required && !has_waypoints && !already_at_target;
	lua_pushvalue(L, waypoints);
	lua_pushvalue(L, route_reason);
	lua_pushboolean(L, quarry_route_required);
	lua_pushboolean(L, blocked);
	return 4;
}
