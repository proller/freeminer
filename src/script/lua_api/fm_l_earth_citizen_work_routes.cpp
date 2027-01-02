// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "log.h"

#include <string_view>
#include <utility>

namespace
{
bool evening_enabled(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "settings");
	lua_remove(L, -2);
	const int settings = lua_gettop(L);
	lua_getfield(L, settings, "get_bool");
	lua_pushvalue(L, settings);
	lua_pushliteral(L, "fm_earth_mob_evening_workplaces");
	lua_pushboolean(L, true);
	lua_call(L, 3, 1);
	const bool result = lua_toboolean(L, -1);
	lua_pop(L, 2);
	return result;
}
}

int ModApiFmMob::l_native_earth_citizen_work_shift(lua_State *L)
{
	const int arguments = lua_gettop(L);
	const bool forced = lua_toboolean(L, lua_upvalueindex(2));
	lua_pushcfunction(L, l_native_earth_mob_work_shift);
	lua_pushvalue(L, 1);
	if (evening_enabled(L)) {
		lua_getfield(L, lua_upvalueindex(1), "bounded_integer_setting");
		lua_pushliteral(L, "fm_earth_mob_evening_worker_percent");
		lua_pushinteger(L, 20);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 100);
		lua_call(L, 4, 1);
	} else
		lua_pushinteger(L, 0);
	const bool extended = forced || (arguments >= 2 && !lua_isnil(L, 2)) ||
						  (arguments >= 3 && !lua_isnil(L, 3));
	if (extended) {
		if (arguments >= 2)
			lua_pushvalue(L, 2);
		else
			lua_pushnil(L);
		if (arguments >= 3 && (lua_toboolean(L, 3) || !forced))
			lua_pushvalue(L, 3);
		else if (forced)
			lua_pushboolean(L, false);
		else
			lua_pushnil(L);
	}
	lua_call(L, extended ? 4 : 2, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_workplace_kind(lua_State *L)
{
	lua_settop(L, 4);
	luaL_checkstack(L, 24, "citizen workplace stack");
	lua_pushliteral(L, "citizen_workplace_kind:");
	lua_pushvalue(L, 1);
	lua_concat(L, 2);
	const int key = lua_gettop(L);
	if (lua_toboolean(L, 2)) {
		lua_getfield(L, lua_upvalueindex(1), "nearby_anchors");
		lua_pushvalue(L, 2);
		lua_pushinteger(L, 7);
		lua_call(L, 2, 1);
	} else
		lua_newtable(L);
	const int anchors = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "read_spawn_record");
	lua_pushvalue(L, key);
	lua_call(L, 1, 1);
	if (lua_isnumber(L, -1)) {
		const double saved = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_pushnumber(L, saved);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	const int saved = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "shift_preference");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	const char *shift = lua_tostring(L, -1);
	const bool evening = shift && std::string_view(shift) == "evening";
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_earth_mob_workplace_kind);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, anchors);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, saved);
	lua_pushboolean(L, evening);
	lua_call(L, 6, 3);
	const int selected = lua_gettop(L) - 2, available = selected + 1,
			  persist = selected + 2;
	if (lua_toboolean(L, persist)) {
		lua_getfield(L, lua_upvalueindex(1), "write_spawn_record");
		lua_pushvalue(L, key);
		lua_pushvalue(L, selected);
		lua_tolstring(L, -1, nullptr);
		lua_call(L, 2, 1);
		if (!lua_toboolean(L, -1))
			warningstream
					<< "[freeminer_earth_mobs] could not persist workplace preference for "
					<< lua_tostring(L, 1) << std::endl;
		lua_pop(L, 1);
	}
	lua_pushvalue(L, selected);
	lua_pushvalue(L, available);
	return 2;
}

int ModApiFmMob::l_native_earth_citizen_route_target(lua_State *L)
{
	luaL_checkstack(L, 24, "citizen route target stack");
	lua_settop(L, 7);
	if (!lua_toboolean(L, 7)) {
		lua_getfield(L, lua_upvalueindex(1), "route_component_for");
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 6);
		lua_call(L, 2, 1);
		lua_replace(L, 7);
	}
	lua_pushcfunction(L, l_native_earth_mob_route_target);
	for (int i = 1; i <= 5; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, 7);
	lua_getfield(L, lua_upvalueindex(1), "check_site");
	lua_getfield(L, lua_upvalueindex(1), "native_mob_route_costs");
	lua_call(L, 8, LUA_MULTRET);
	return lua_gettop(L) - 7;
}

int ModApiFmMob::l_native_earth_citizen_commute_radius(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "bounded_integer_setting");
	lua_pushliteral(L, "fm_earth_mob_commute_radius");
	lua_pushinteger(L, 128);
	lua_pushinteger(L, 18);
	lua_getfield(L, lua_upvalueindex(1), "route_graph_persistent_radius");
	lua_call(L, 0, 1);
	lua_call(L, 4, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_workplace_leg(lua_State *L)
{
	luaL_checkstack(L, 24, "citizen workplace leg stack");
	lua_settop(L, 7);
	lua_getfield(L, lua_upvalueindex(1), "nearby_street_anchors");
	lua_pushvalue(L, 1);
	lua_pushinteger(L, 18);
	lua_pushinteger(L, 128);
	lua_pushinteger(L, 8);
	lua_call(L, 4, 1);
	const int streets = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "route_graph_route_limit");
	lua_call(L, 0, 1);
	const int limit = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_mob_workplace_leg);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, streets);
	lua_getfield(L, lua_upvalueindex(1), "check_site");
	lua_getfield(L, lua_upvalueindex(1), "native_mob_route_costs");
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 6);
	lua_pushvalue(L, limit);
	lua_call(L, 10, LUA_MULTRET);
	return lua_gettop(L) - limit;
}

int ModApiFmMob::l_native_earth_citizen_remember_failure(lua_State *L)
{
	lua_settop(L, 3);
	lua_pushcfunction(L, l_native_earth_mob_remember_route_failure);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_call(L, 4, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_workplace_open_callback(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_pushvalue(L, lua_upvalueindex(3));
	lua_call(L, 3, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_workplace_leg_callback(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, lua_upvalueindex(3));
	lua_pushvalue(L, lua_upvalueindex(4));
	lua_pushvalue(L, lua_upvalueindex(5));
	lua_pushvalue(L, 2);
	lua_getfield(L, lua_upvalueindex(6), "failed_workplace_legs");
	lua_call(L, 7, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_find_workplace(lua_State *L)
{
	luaL_checkstack(L, 40, "citizen workplace search stack");
	lua_settop(L, 8);
	lua_getfield(L, lua_upvalueindex(1), "nearby_anchors");
	lua_pushvalue(L, 2);
	lua_pushinteger(L, 7);
	lua_getfield(L, lua_upvalueindex(1), "commute_radius");
	lua_call(L, 0, 1);
	lua_pushinteger(L, 512);
	lua_getfield(L, lua_upvalueindex(1), "route_graph_persistent_batch_limit");
	lua_call(L, 0, 1);
	lua_getfield(L, lua_upvalueindex(1), "route_graph_persistent_radius");
	lua_call(L, 0, 1);
	lua_call(L, 6, 1);
	const int candidates = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_mob_find_workplace);
	lua_pushvalue(L, candidates);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 6);
	lua_getfield(L, lua_upvalueindex(1), "venue_open");
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 5);
	lua_pushcclosure(L, l_native_earth_citizen_workplace_open_callback, 3);
	lua_getfield(L, lua_upvalueindex(1), "check_site");
	lua_getfield(L, lua_upvalueindex(1), "next_leg");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 6);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	lua_pushcclosure(L, l_native_earth_citizen_workplace_leg_callback, 6);
	lua_call(L, 6, 3);
	const int entry = lua_gettop(L) - 2, leg = entry + 1, routes = entry + 2;
	if (lua_toboolean(L, leg)) {
		lua_pushvalue(L, routes);
		lua_setfield(L, 8, "workplace_goal_routes");
	}
	lua_pushvalue(L, entry);
	lua_pushvalue(L, leg);
	return 2;
}

int ModApiFmMob::l_native_earth_citizen_work_routes(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	luaL_checkstack(L, 32, "citizen work route setup");
	lua_newtable(L);
	const int context = lua_gettop(L);
	for (const char *name : {"bounded_integer_setting", "nearby_anchors",
				 "read_spawn_record", "write_spawn_record", "native_mob_route_costs",
				 "route_graph_persistent_radius", "route_graph_persistent_batch_limit",
				 "nearby_street_anchors", "route_graph_route_limit"}) {
		lua_getfield(L, 1, name);
		lua_setfield(L, context, name);
	}
	lua_pushvalue(L, 2);
	lua_setfield(L, context, "route_component_for");
	lua_pushvalue(L, 3);
	lua_setfield(L, context, "venue_open");
	lua_getglobal(L, "freeminer_earth_mobs");
	lua_getfield(L, -1, "check_site");
	lua_remove(L, -2);
	lua_setfield(L, context, "check_site");
	lua_newtable(L);
	const int result = lua_gettop(L);
	auto bind = [&](const char *name, lua_CFunction function, bool mode,
						const char *context_name = nullptr) {
		lua_pushvalue(L, context);
		lua_pushboolean(L, mode);
		lua_pushcclosure(L, function, 2);
		if (context_name) {
			lua_pushvalue(L, -1);
			lua_setfield(L, context, context_name);
		}
		lua_setfield(L, result, name);
	};
	bind("work_shift_preference", l_native_earth_citizen_work_shift, false,
			"shift_preference");
	bind("work_shift_for", l_native_earth_citizen_work_shift, true);
	bind("citizen_workplace_kind", l_native_earth_citizen_workplace_kind, false);
	bind("route_target", l_native_earth_citizen_route_target, false);
	bind("commute_radius", l_native_earth_citizen_commute_radius, false,
			"commute_radius");
	bind("next_workplace_leg", l_native_earth_citizen_workplace_leg, false, "next_leg");
	bind("find_workplace", l_native_earth_citizen_find_workplace, false);
	lua_pushvalue(L, context);
	lua_pushliteral(L, "failed_workplace_legs");
	lua_pushcclosure(L, l_native_earth_citizen_remember_failure, 2);
	lua_setfield(L, result, "remember_failed_workplace_leg");
	return 1;
}
