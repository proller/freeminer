// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <string>

namespace
{
bool call_object_method(lua_State *L, int object, const char *name, bool *called)
{
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		*called = false;
		return false;
	}
	*called = true;
	lua_pushvalue(L, object);
	return lua_pcall(L, 1, 1, 0) == 0;
}

bool call_api_method(
		lua_State *L, int api, const char *name, int first, int second, int result_count)
{
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, first);
	if (second != 0)
		lua_pushvalue(L, second);
	return lua_pcall(L, second == 0 ? 1 : 2, result_count, 0) == 0;
}
} // namespace

int ModApiFmMob::l_native_mob_worker_stuck_clearance(lua_State *L)
{
	luaL_checkstack(L, 24, "native worker stuck clearance stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			!lua_isnumber(L, 4) || !lua_istable(L, 5)) {
		lua_pushnil(L);
		return 1;
	}
	const int worker = 1;
	const int travel = 2;
	const int api = 5;
	const bool blocked = std::string(lua_tostring(L, 3)) == "blocked";
	const bool timed_out =
			std::string(lua_tostring(L, 3)) == "moving" && lua_tonumber(L, 4) - ([&]() {
				lua_getfield(L, worker, "started");
				const lua_Number started = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
				lua_pop(L, 1);
				return started;
			}()) > 60;
	if (!blocked && !timed_out) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, travel, "waypoints");
	const bool has_waypoints = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (has_waypoints) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, api, "plan_stuck_path_cut");
	const bool can_plan = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (!can_plan) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, worker, "object");
	if (!lua_isuserdata(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int object = lua_gettop(L);
	lua_getfield(L, object, "get_pos");
	const bool can_get_position = lua_isfunction(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, object, "get_properties");
	const bool can_get_properties = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (!can_get_position || !can_get_properties) {
		lua_pushnil(L);
		return 1;
	}
	bool method_called = false;
	if (!call_object_method(L, object, "get_pos", &method_called)) {
		if (method_called)
			return lua_error(L);
		lua_pushnil(L);
		return 1;
	}
	const int position = lua_gettop(L);
	if (!lua_istable(L, position)) {
		lua_pushnil(L);
		return 1;
	}
	if (!call_object_method(L, object, "get_properties", &method_called)) {
		if (method_called)
			return lua_error(L);
		lua_pushnil(L);
		return 1;
	}
	const int properties = lua_gettop(L);
	if (!lua_istable(L, properties)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, properties, "collisionbox");
	const int collisionbox = lua_gettop(L);
	if (!lua_istable(L, collisionbox) || lua_objlen(L, collisionbox) < 6) {
		lua_pushnil(L);
		return 1;
	}
	lua_rawgeti(L, collisionbox, 2);
	const lua_Number min_y = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	lua_getfield(L, position, "x");
	const lua_Number pos_x = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, position, "y");
	const lua_Number pos_y = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, position, "z");
	const lua_Number pos_z = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(pos_x) || !std::isfinite(pos_y) || !std::isfinite(pos_z) ||
			!std::isfinite(min_y)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer feet_x = static_cast<lua_Integer>(std::floor(pos_x + 0.5));
	const lua_Integer feet_y =
			static_cast<lua_Integer>(std::floor(pos_y + min_y + 0.5 + 0.001));
	const lua_Integer feet_z = static_cast<lua_Integer>(std::floor(pos_z + 0.5));
	lua_newtable(L);
	const int feet = lua_gettop(L);
	lua_pushinteger(L, feet_x);
	lua_setfield(L, feet, "x");
	lua_pushinteger(L, feet_y);
	lua_setfield(L, feet, "y");
	lua_pushinteger(L, feet_z);
	lua_setfield(L, feet, "z");
	lua_getfield(L, travel, "job");
	const int job = lua_gettop(L);
	lua_getfield(L, job, "id");
	const int job_id = lua_gettop(L);
	lua_getglobal(L, "tostring");
	lua_pushvalue(L, job_id);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, -1, &id_length);
	const std::string attempt_key =
			std::string(id_text ? id_text : "nil", id_text ? id_length : 3) + ":" +
			std::to_string(feet_x) + ":" + std::to_string(feet_y) + ":" +
			std::to_string(feet_z);
	lua_pop(L, 1);
	lua_getfield(L, worker, "stuck_clearance_attempted_key");
	const bool already_attempted =
			lua_type(L, -1) == LUA_TSTRING && attempt_key == lua_tostring(L, -1);
	lua_pop(L, 1);
	if (already_attempted) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, attempt_key.data(), attempt_key.size());
	lua_setfield(L, worker, "stuck_clearance_attempted_key");
	if (!call_api_method(L, api, "plan_stuck_path_cut", worker, feet, 1))
		return lua_error(L);
	const int clear_job = lua_gettop(L);
	if (!lua_toboolean(L, clear_job)) {
		lua_pushnil(L);
		return 1;
	}
	bool linked = false;
	lua_getfield(L, api, "link_stuck_path_clearance");
	const bool can_link = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (can_link) {
		if (!call_api_method(L, api, "link_stuck_path_clearance", worker, clear_job, 1))
			return lua_error(L);
		linked = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	lua_pushvalue(L, clear_job);
	lua_pushboolean(L, linked);
	lua_pushvalue(L, feet);
	return 3;
}

int ModApiFmMob::l_native_mob_worker_quarry_blocked_route(lua_State *L)
{
	luaL_checkstack(L, 12, "native blocked quarry route stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int worker = 1;
	const int travel = 2;
	lua_getfield(L, travel, "waypoints");
	const bool has_waypoints = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!has_waypoints) {
		lua_pushboolean(L, false);
		return 1;
	}
	const lua_Number now = lua_tonumber(L, 3);
	lua_getfield(L, worker, "object");
	const int object = lua_gettop(L);
	bool has_position = false;
	if (lua_isuserdata(L, object)) {
		lua_getfield(L, object, "get_pos");
		const bool has_get_pos = lua_isfunction(L, -1);
		lua_pop(L, 1);
		if (has_get_pos) {
			bool method_called = false;
			if (!call_object_method(L, object, "get_pos", &method_called)) {
				if (method_called)
					return lua_error(L);
			} else {
				has_position = lua_istable(L, -1);
			}
		}
	}
	const int current = has_position ? lua_gettop(L) : 0;
	lua_getfield(L, worker, "quarry_route_blocked_pos");
	const int previous = lua_gettop(L);
	bool reset_timer = !lua_toboolean(L, previous) || !has_position;
	if (!reset_timer) {
		double delta[3] = {};
		const char *components[] = {"x", "y", "z"};
		for (int i = 0; i < 3; ++i) {
			lua_getfield(L, current, components[i]);
			const lua_Number current_value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, previous, components[i]);
			const lua_Number previous_value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			delta[i] = current_value - previous_value;
		}
		reset_timer = delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2] > 4;
	}
	if (reset_timer) {
		lua_pushnumber(L, now);
		lua_setfield(L, worker, "quarry_route_blocked_at");
	}
	if (has_position) {
		lua_newtable(L);
		const int position_copy = lua_gettop(L);
		const char *components[] = {"x", "y", "z"};
		for (const char *component : components) {
			lua_getfield(L, current, component);
			lua_setfield(L, position_copy, component);
		}
		lua_setfield(L, worker, "quarry_route_blocked_pos");
	} else {
		lua_pushnil(L);
		lua_setfield(L, worker, "quarry_route_blocked_pos");
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_quarry_route_unavailable(lua_State *L)
{
	luaL_checkstack(L, 12, "native unavailable quarry route stack");
	if (!lua_istable(L, 1) || !lua_isnumber(L, 3)) {
		lua_pushboolean(L, false);
		lua_pushnumber(L, 0);
		lua_pushnil(L);
		return 3;
	}
	const int worker = 1;
	const int object = 2;
	const lua_Number now = lua_tonumber(L, 3);
	bool has_position = false;
	if (lua_isuserdata(L, object)) {
		lua_getfield(L, object, "get_pos");
		const bool has_get_pos = lua_isfunction(L, -1);
		lua_pop(L, 1);
		if (has_get_pos) {
			bool method_called = false;
			if (!call_object_method(L, object, "get_pos", &method_called)) {
				if (method_called)
					return lua_error(L);
			} else {
				has_position = lua_istable(L, -1);
			}
		}
	}
	if (!has_position)
		lua_pushnil(L);
	const int current = lua_gettop(L);
	lua_getfield(L, worker, "quarry_route_blocked_pos");
	const int previous = lua_gettop(L);
	bool reset_timer = !lua_toboolean(L, previous) || !has_position;
	if (!reset_timer) {
		double delta[3] = {};
		const char *components[] = {"x", "y", "z"};
		for (int i = 0; i < 3; ++i) {
			lua_getfield(L, current, components[i]);
			const lua_Number current_value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, previous, components[i]);
			const lua_Number previous_value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			delta[i] = current_value - previous_value;
		}
		reset_timer = delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2] > 4;
	}
	if (reset_timer) {
		lua_pushnumber(L, now);
		lua_setfield(L, worker, "quarry_route_blocked_at");
	}
	if (has_position) {
		lua_newtable(L);
		const int position_copy = lua_gettop(L);
		const char *components[] = {"x", "y", "z"};
		for (const char *component : components) {
			lua_getfield(L, current, component);
			lua_setfield(L, position_copy, component);
		}
		lua_setfield(L, worker, "quarry_route_blocked_pos");
	} else {
		lua_pushnil(L);
		lua_setfield(L, worker, "quarry_route_blocked_pos");
	}
	lua_getfield(L, worker, "quarry_route_blocked_at");
	const lua_Number blocked_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : now;
	lua_pop(L, 1);
	lua_getfield(L, worker, "quarry_route_blocked_log_at");
	const lua_Number log_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	const bool should_log = now >= log_at;
	if (should_log) {
		lua_pushnumber(L, now + 30);
		lua_setfield(L, worker, "quarry_route_blocked_log_at");
	}
	lua_pushboolean(L, should_log);
	lua_pushnumber(L, now - blocked_at);
	lua_pushvalue(L, current);
	return 3;
}
