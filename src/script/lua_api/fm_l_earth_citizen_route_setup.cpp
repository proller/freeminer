// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace
{
bool settingEnabled(lua_State *L, const char *name, bool fallback)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return fallback;
	}
	lua_getfield(L, -1, "settings");
	const int settings = lua_gettop(L);
	if (!lua_istable(L, settings)) {
		lua_settop(L, base);
		return fallback;
	}
	lua_getfield(L, settings, "get_bool");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return fallback;
	}
	lua_pushvalue(L, settings);
	lua_pushstring(L, name);
	lua_pushboolean(L, fallback);
	lua_call(L, 3, 1);
	const bool result = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return result;
}

void copyField(lua_State *L, int source, int destination, const char *name)
{
	lua_getfield(L, source, name);
	lua_setfield(L, destination, name);
}

int boundFirstCall(lua_State *L)
{
	const int supplied = lua_gettop(L);
	lua_pushvalue(L, lua_upvalueindex(1)); // Native function.
	lua_pushvalue(L, lua_upvalueindex(2)); // Configured brain.
	for (int i = 1; i <= supplied; ++i)
		lua_pushvalue(L, i);
	lua_call(L, supplied + 1, LUA_MULTRET);
	return lua_gettop(L) - supplied;
}

int routeWeekdayOrigin(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushliteral(L, "fm_earth_mob_weekday_origin");
	lua_pushinteger(L, 0);
	lua_pushinteger(L, 0);
	lua_pushinteger(L, 6);
	lua_call(L, 4, 1);
	return 1;
}
} // namespace

int ModApiFmMob::l_native_earth_mob_route_setting(lua_State *L)
{
	const lua_Integer mode = lua_tointeger(L, lua_upvalueindex(2));
	if (mode == 0) {
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushinteger(L, 0);
		lua_pushvalue(L, 3);
		lua_call(L, 4, 1);
		return 1;
	}
	if (mode == 2) {
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushliteral(L, "fm_earth_mob_route_graph_anchor_limit");
		lua_pushinteger(L, 2048);
		lua_pushinteger(L, 512);
		lua_pushinteger(L, 4096);
		lua_call(L, 4, 1);
		const double anchor_limit = lua_tonumber(L, -1);
		lua_pop(L, 1);
		const lua_Integer route_limit = static_cast<lua_Integer>(
				std::min(2048.0, std::max(512.0, std::floor(anchor_limit / 2.0))));
		lua_pushinteger(L, route_limit);
		return 1;
	}
	lua_pushvalue(L, lua_upvalueindex(1));
	if (mode == 1) {
		lua_pushliteral(L, "fm_earth_mob_route_graph_anchor_limit");
		lua_pushinteger(L, 2048);
		lua_pushinteger(L, 512);
		lua_pushinteger(L, 4096);
	} else if (mode == 3) {
		lua_pushliteral(L, "fm_earth_mob_route_graph_batch_limit");
		lua_pushinteger(L, 128);
		lua_pushinteger(L, 16);
		lua_pushinteger(L, 256);
	} else {
		lua_pushliteral(L, "fm_earth_mob_route_graph_search_radius");
		lua_pushvalue(L, lua_upvalueindex(3));
		lua_pushinteger(L, 256);
		lua_pushinteger(L, 4096);
	}
	lua_call(L, 4, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_route_settings_factory(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	luaL_checknumber(L, 2);
	lua_newtable(L);
	const int settings = lua_gettop(L);
	auto bind = [&](const char *name, lua_Integer mode) {
		lua_pushvalue(L, 1);
		lua_pushinteger(L, mode);
		lua_pushvalue(L, 2);
		lua_pushcclosure(L, l_native_earth_mob_route_setting, 3);
		lua_setfield(L, settings, name);
	};
	bind("bounded_count_setting", 0);
	bind("route_graph_anchor_limit", 1);
	bind("route_graph_route_limit", 2);
	bind("route_graph_persistent_batch_limit", 3);
	bind("route_graph_persistent_radius", 4);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_actor_spawn(lua_State *L)
{
	luaL_checkstack(L, 24, "Earth citizen actor spawn dispatch stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int base = lua_gettop(L);
	const int state = lua_upvalueindex(1);
	lua_pushcfunction(L, l_native_earth_citizen_spawn_pedestrian);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_getfield(L, state, "actors");
	lua_getfield(L, state, "actor_count");
	lua_getfield(L, state, "maximum");
	lua_getfield(L, state, "retry_seconds");
	lua_getfield(L, state, "spawn_deps");
	lua_call(L, 7, 2);
	lua_pushvalue(L, base + 2);
	lua_setfield(L, state, "actor_count");
	lua_pushvalue(L, base + 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_actor_count(lua_State *L)
{
	luaL_checkstack(L, 32, "Earth citizen actor count dispatch stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int base = lua_gettop(L);
	const int state = lua_upvalueindex(1);
	lua_pushcfunction(L, l_native_earth_citizen_population_count);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	for (const char *field : {"population_radius", "actors", "actor_count", "maximum",
				 "read_spawn_record", "get_native_mob_identities_near",
				 "get_objects_inside_radius", "get_native_mob_identity",
				 "persist_citizen_identity", "log", "schedule_state",
				 "citizen_workplace_kind", "route_component_for", "work_shift_for"})
		lua_getfield(L, state, field);
	lua_getfield(L, state, "release");
	for (const char *field : {"set_native_mob_task_target", "position_key"})
		lua_getfield(L, state, field);
	lua_call(L, 19, 2);
	lua_pushvalue(L, base + 4);
	lua_setfield(L, state, "actor_count");
	lua_pushvalue(L, base + 3);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_actor_release(lua_State *L)
{
	luaL_checkstack(L, 12, "Earth citizen actor release dispatch stack");
	const int state = lua_upvalueindex(1);
	lua_pushcfunction(L, l_native_earth_citizen_release_route_actor);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_getfield(L, state, "actors");
	lua_call(L, 3, 1);
	if (lua_toboolean(L, -1)) {
		lua_getfield(L, state, "actor_count");
		const lua_Integer count = std::max<lua_Integer>(0, lua_tointeger(L, -1) - 1);
		lua_pop(L, 1);
		lua_pushinteger(L, count);
		lua_setfield(L, state, "actor_count");
	}
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_actor_runtime_factory(lua_State *L)
{
	luaL_checkstack(L, 32, "Earth citizen actor runtime factory stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checknumber(L, 2);
	luaL_checknumber(L, 3);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	lua_newtable(L);
	const int state = lua_gettop(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, state, "actors");
	lua_pushinteger(L, 0);
	lua_setfield(L, state, "actor_count");
	lua_pushvalue(L, 2);
	lua_setfield(L, state, "maximum");
	lua_pushvalue(L, 3);
	lua_setfield(L, state, "retry_seconds");
	lua_pushvalue(L, 4);
	lua_setfield(L, state, "spawn_deps");
	for (const char *field : {"population_radius", "read_spawn_record",
				 "get_native_mob_identities_near", "get_objects_inside_radius",
				 "get_native_mob_identity", "persist_citizen_identity", "log",
				 "schedule_state", "citizen_workplace_kind", "route_component_for",
				 "work_shift_for", "set_native_mob_task_target", "position_key"}) {
		lua_getfield(L, 5, field);
		lua_setfield(L, state, field);
	}
	lua_pushvalue(L, state);
	lua_pushcclosure(L, l_native_earth_citizen_actor_release, 1);
	lua_pushvalue(L, -1);
	lua_setfield(L, state, "release");
	lua_setfield(L, state, "release_route_actor");
	lua_pushvalue(L, state);
	lua_pushcclosure(L, l_native_earth_citizen_actor_spawn, 1);
	lua_setfield(L, state, "spawn");
	lua_pushvalue(L, state);
	lua_pushcclosure(L, l_native_earth_citizen_actor_count, 1);
	lua_setfield(L, state, "count");
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_route_tick_callback(lua_State *L)
{
	lua_settop(L, 0);
	lua_pushcfunction(L, l_native_earth_citizen_route_tick);
	lua_pushvalue(L, lua_upvalueindex(1)); // Route actors.
	lua_pushvalue(L, lua_upvalueindex(2)); // Maximum actors.
	lua_pushboolean(L, settingEnabled(L, "fm_earth_mob_hide_sleeping_residents", true));
	lua_pushvalue(L, lua_upvalueindex(3)); // Route tick dependencies.
	lua_call(L, 4, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_route_tick_factory(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checkstack(L, 48, "Earth citizen route setup stack");
	const int deps = 1;
	auto dep = [&](const char *name) {
		lua_getfield(L, deps, name);
		return lua_gettop(L);
	};

	const int actors = dep("route_actors");
	const int maximum = dep("MAX_ROUTE_ACTORS");
	const int bounded_integer = dep("bounded_integer_setting");
	const int next_workplace_leg = dep("next_workplace_leg");
	const int venue_routes = dep("venue_routes");
	luaL_checktype(L, actors, LUA_TTABLE);
	luaL_checktype(L, maximum, LUA_TNUMBER);
	luaL_checktype(L, bounded_integer, LUA_TFUNCTION);
	luaL_checktype(L, next_workplace_leg, LUA_TFUNCTION);
	luaL_checktype(L, venue_routes, LUA_TTABLE);

	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "native_village_brain_configured_context");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "citizen brain configuration API is unavailable");
	lua_pushliteral(L, "earth_citizen");
	lua_call(L, 1, 2);
	const int brain = lua_gettop(L) - 1;
	const int has_job_model = lua_gettop(L);
	lua_pushliteral(L, "rules");
	const int brain_mode_fallback = lua_gettop(L);
	if (lua_toboolean(L, brain)) {
		lua_getfield(L, core, "native_village_brain_context_mode");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, brain);
			lua_call(L, 1, 1);
		} else {
			lua_pop(L, 1);
			lua_pushvalue(L, brain_mode_fallback);
		}
	} else {
		lua_pushvalue(L, brain_mode_fallback);
	}
	const int brain_mode = lua_gettop(L);
	if (!lua_toboolean(L, brain)) {
		lua_getfield(L, core, "log");
		if (lua_isfunction(L, -1)) {
			lua_pushliteral(L, "warning");
			lua_pushliteral(
					L, "[freeminer_earth_mobs] citizen brain unavailable; using rules");
			lua_call(L, 2, 0);
		} else {
			lua_pop(L, 1);
		}
	}

	// Build the native venue-reach context once, with its bounded setting getter.
	lua_newtable(L);
	const int venue_context = lua_gettop(L);
	for (const char *field : {"route_component_for", "anchor_in_route_component",
				 "nearby_anchors", "venue_is_open"})
		copyField(L, deps, venue_context, field);
	lua_pushvalue(L, bounded_integer);
	lua_pushcclosure(L, routeWeekdayOrigin, 1);
	lua_setfield(L, venue_context, "weekday_origin");
	lua_getfield(L, core, "native_earth_mob_venue_reach");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native venue-reach API is unavailable");
	lua_pushvalue(L, venue_context);
	lua_call(L, 1, 1);
	const int venue_reach = lua_gettop(L);

	// Bind the native calls that need the configured citizen brain or route leg.
	lua_getfield(L, core, "native_earth_citizen_defer_workplace_search");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native workplace-search API is unavailable");
	lua_pushvalue(L, brain);
	lua_pushcclosure(L, boundFirstCall, 2);
	const int defer_workplace_search = lua_gettop(L);

	lua_getfield(L, core, "native_earth_citizen_should_eat_meal");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native meal decision API is unavailable");
	lua_pushvalue(L, brain);
	lua_pushcclosure(L, boundFirstCall, 2);
	const int should_eat_meal = lua_gettop(L);

	lua_pushcfunction(L, l_native_earth_citizen_assign_home_leg);
	lua_createtable(L, 1, 0);
	lua_pushvalue(L, next_workplace_leg);
	lua_rawseti(L, -2, 1);
	lua_pushinteger(L, 6);
	lua_pushinteger(L, 1);
	lua_pushcclosure(L, l_native_earth_citizen_bound_call, 4);
	const int assign_home_leg = lua_gettop(L);

	lua_newtable(L);
	const int planning = lua_gettop(L);
	for (const char *field : {"change_weekend_seat", "find_indoor_rest_target",
				 "find_workplace", "make_resident_friends", "maybe_feed_ambient_meal",
				 "native_mob_route_costs", "nearby_street_anchors", "next_workplace_leg",
				 "remember_failed_workplace_leg", "resident_friend", "route_actors",
				 "route_component_for", "route_is_compatible", "route_target",
				 "venue_is_open", "weekend_seat_count", "weekend_visit_open"})
		copyField(L, deps, planning, field);
	lua_getfield(L, core, "set_native_mob_sleep_pose");
	lua_setfield(L, planning, "set_sleep_pose");
	lua_getfield(L, core, "set_native_mob_task_target");
	lua_setfield(L, planning, "set_task_target");
	lua_getfield(L, core, "native_village_brain_decide");
	lua_setfield(L, planning, "village_brain_decide");
	lua_getglobal(L, "freeminer_earth_mobs");
	if (lua_istable(L, -1))
		lua_getfield(L, -1, "check_site");
	else
		lua_pushnil(L);
	lua_remove(L, -2);
	lua_setfield(L, planning, "check_site");
	lua_pushvalue(L, venue_routes);
	lua_getfield(L, -1, "assign");
	lua_remove(L, -2);
	lua_setfield(L, planning, "assign_venue_leg");
	lua_pushvalue(L, venue_routes);
	lua_getfield(L, -1, "remember_failed");
	lua_remove(L, -2);
	lua_setfield(L, planning, "remember_failed_venue_leg");
	lua_pushvalue(L, brain);
	lua_setfield(L, planning, "citizen_brain");
	lua_pushvalue(L, defer_workplace_search);
	lua_setfield(L, planning, "defer_workplace_search");
	lua_pushvalue(L, should_eat_meal);
	lua_setfield(L, planning, "should_eat_meal");
	lua_pushvalue(L, assign_home_leg);
	lua_setfield(L, planning, "assign_home_leg");
	lua_pushvalue(L, venue_reach);
	lua_setfield(L, planning, "venue_reach");

	lua_newtable(L);
	const int tick_deps = lua_gettop(L);
	for (const char *field : {"bounded_count_setting", "bounded_integer_setting",
				 "local_calendar", "market_visit_open", "meal_hunger_limit",
				 "route_actors", "route_component_for", "schedule_state", "storage",
				 "weekend_visit_open", "work_start_time"})
		copyField(L, deps, tick_deps, field);
	lua_pushvalue(L, brain);
	lua_setfield(L, tick_deps, "citizen_brain");
	lua_pushvalue(L, brain_mode);
	lua_setfield(L, tick_deps, "citizen_brain_mode");
	lua_pushvalue(L, has_job_model);
	lua_setfield(L, tick_deps, "citizen_has_job_model");
	lua_getglobal(L, "freeminer_earth_mobs");
	if (lua_istable(L, -1))
		lua_getfield(L, -1, "release_route_actor");
	else
		lua_pushnil(L);
	lua_remove(L, -2);
	lua_setfield(L, tick_deps, "release_route_actor");
	lua_pushvalue(L, planning);
	lua_setfield(L, tick_deps, "route_planning_deps");

	lua_pushvalue(L, actors);
	lua_pushvalue(L, maximum);
	lua_pushvalue(L, tick_deps);
	lua_pushcclosure(L, l_native_earth_citizen_route_tick_callback, 3);
	return 1;
}
