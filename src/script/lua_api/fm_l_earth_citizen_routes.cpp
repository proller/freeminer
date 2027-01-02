// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_citizen_routes_common.h"

int ModApiFmMob::l_native_earth_citizen_route_maintenance(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	if (!ref)
		return luaL_argerror(L, 1, "expected mob object");
	luaL_checktype(L, 2, LUA_TTABLE);
	const char *schedule = luaL_checkstring(L, 3);
	const double now = static_cast<double>(porting::getTimeUs()) / 1000000.0;
	const double elapsed = luaL_checknumber(L, 4);
	if (!std::isfinite(now) || !std::isfinite(elapsed) || elapsed < 0.0)
		return luaL_argerror(L, 4, "invalid route maintenance interval");

	const int route = 2;
	const int base = lua_gettop(L);
	auto clearTask = [&]() {
		lua_pushcfunction(L, l_set_native_mob_task_target);
		lua_pushvalue(L, 1);
		lua_pushnil(L);
		lua_call(L, 2, 1);
		lua_pop(L, 1);
	};
	auto clearField = [&](const char *field) {
		lua_pushnil(L);
		lua_setfield(L, route, field);
	};

	lua_getfield(L, route, "schedule");
	const bool changed = lua_type(L, -1) != LUA_TSTRING ||
						 std::string(lua_tostring(L, -1)) != schedule;
	lua_pop(L, 1);
	if (changed) {
		lua_pushstring(L, schedule);
		lua_setfield(L, route, "schedule");
		for (const char *field : {"retry", "work_retry", "weekend_retry"}) {
			lua_pushnumber(L, 0.0);
			lua_setfield(L, route, field);
		}
		lua_getfield(L, route, "weekend_venue_key");
		const bool has_weekend_venue = !lua_isnil(L, -1) && lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (has_weekend_venue) {
			clearTask();
			for (const char *field : {"weekend_venue_key", "weekend_venue_pos",
						 "weekend_venue_opening_hours"})
				clearField(field);
		}
	}

	lua_getfield(L, route, "resting");
	const bool resting = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (resting && std::string(schedule) != "home") {
		clearTask();
		for (const char *field : {"destination", "resting", "rest_position"})
			clearField(field);
	}

	for (const char *field : {"retry", "work_retry", "weekend_retry"}) {
		lua_getfield(L, route, field);
		const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_pushnumber(L, std::max(0.0, value - elapsed));
		lua_setfield(L, route, field);
	}

	for (const char *field :
			{"failed_workplace_legs", "failed_home_legs", "failed_venue_legs"}) {
		lua_getfield(L, route, field);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int entries = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, entries) != 0) {
			const bool expired = lua_isnumber(L, -1) && lua_tonumber(L, -1) <= now;
			lua_pop(L, 1);
			if (expired) {
				lua_pushvalue(L, -1);
				lua_pushnil(L);
				lua_settable(L, entries);
			}
		}
		lua_pop(L, 1);
	}

	lua_settop(L, base);
	lua_pushboolean(L, changed);
	lua_pushnumber(L, now);
	return 2;
}

int ModApiFmMob::l_native_earth_citizen_release_route_actor(lua_State *L)
{
	luaL_checktype(L, 3, LUA_TTABLE);
	const int base = lua_gettop(L);
	const int route = 2;
	auto callCore = [&](const char *name, int argument) {
		const int call_base = lua_gettop(L);
		lua_getglobal(L, "core");
		if (!lua_istable(L, -1)) {
			lua_settop(L, call_base);
			return;
		}
		lua_getfield(L, -1, name);
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, call_base);
			return;
		}
		lua_pushvalue(L, argument);
		lua_pcall(L, 1, 0, 0);
		lua_settop(L, call_base);
	};

	if (lua_istable(L, route)) {
		lua_getfield(L, route, "indoor_rest_route_query");
		if (lua_istable(L, -1)) {
			const int query = lua_gettop(L);
			lua_getfield(L, query, "native_context");
			const bool has_context = !lua_isnil(L, -1);
			const int context = lua_gettop(L);
			if (has_context)
				callCore("native_mob_route_cache_clear", context);
			lua_settop(L, query);
			lua_getfield(L, query, "request");
			const bool has_request = lua_isnumber(L, -1);
			const int request = lua_gettop(L);
			if (has_request)
				callCore("native_mob_cancel_ground_path_costs", request);
		}
		lua_settop(L, base);
		lua_pushnil(L);
		lua_setfield(L, route, "indoor_rest_route_query");
	}

	bool removed = false;
	if (!lua_isnil(L, 1) && lua_istable(L, route)) {
		lua_pushvalue(L, 1);
		lua_gettable(L, 3);
		removed = lua_rawequal(L, -1, route);
		lua_pop(L, 1);
		if (removed) {
			lua_pushvalue(L, 1);
			lua_pushnil(L);
			lua_settable(L, 3);
		}
	}
	lua_pushboolean(L, removed);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_assign_home_leg(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	luaL_checktype(L, 6, LUA_TSTRING);
	luaL_checktype(L, 7, LUA_TFUNCTION);
	const int base = lua_gettop(L);
	const int route = 2;

	lua_pushvalue(L, 7);
	lua_pushvalue(L, 3);
	lua_getfield(L, route, "home");
	lua_pushvalue(L, -1);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 5);
	lua_getfield(L, route, "home_route_id");
	if (lua_type(L, -1) == LUA_TSTRING) {
		lua_createtable(L, 1, 0);
		lua_pushvalue(L, -2);
		lua_rawseti(L, -2, 1);
		lua_remove(L, -2);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	lua_getfield(L, route, "failed_home_legs");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	if (lua_pcall(L, 7, 1, 0) != 0 || lua_isnil(L, -1) ||
			(lua_isboolean(L, -1) && !lua_toboolean(L, -1))) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const int leg = lua_gettop(L);

	lua_pushcfunction(L, l_set_native_mob_task_target);
	lua_pushvalue(L, 1);
	lua_pushnil(L);
	lua_call(L, 2, 1);
	lua_pop(L, 1);
	lua_pushcfunction(L, l_set_native_mob_task_target);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, leg);
	lua_pushnumber(L, 1.5);
	lua_call(L, 3, 1);
	const bool assigned = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (assigned) {
		lua_pushvalue(L, leg);
		lua_setfield(L, route, "destination");
		lua_getfield(L, route, "home");
		lua_setfield(L, route, "home_goal_pos");
		lua_pushvalue(L, 6);
		lua_setfield(L, route, "home_goal_kind");
	}
	lua_settop(L, base);
	lua_pushboolean(L, assigned);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_home_goal_step(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TTABLE);
	const int route = 2;
	const char *schedule = luaL_checkstring(L, 3);
	const bool needs_early_meal = lua_toboolean(L, 4) != 0;
	const bool needs_dinner = lua_toboolean(L, 5) != 0;
	const bool needs_lunch = lua_toboolean(L, 6) != 0;
	const bool lunch_open = lua_toboolean(L, 8) != 0;
	const double day = luaL_checknumber(L, 9);
	const char *status = luaL_checkstring(L, 10);
	const double now = luaL_checknumber(L, 11);
	luaL_checktype(L, 12, LUA_TFUNCTION);
	if (!std::isfinite(day) || !std::isfinite(now))
		return luaL_argerror(L, 9, "invalid citizen home goal time");

	auto clearTask = [&]() {
		lua_pushcfunction(L, l_set_native_mob_task_target);
		lua_pushvalue(L, 1);
		lua_pushnil(L);
		lua_call(L, 2, 1);
		lua_pop(L, 1);
	};
	auto clearHomeGoal = [&]() {
		for (const char *field : {"destination", "home_goal_pos", "home_goal_kind"}) {
			lua_pushnil(L);
			lua_setfield(L, route, field);
		}
	};
	auto homeGoalKind = [&]() {
		lua_getfield(L, route, "home_goal_kind");
		std::string value;
		if (lua_type(L, -1) == LUA_TSTRING)
			value = lua_tostring(L, -1);
		lua_pop(L, 1);
		return value;
	};

	lua_getfield(L, route, "home_goal_pos");
	bool has_home_goal = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	const std::string kind = homeGoalKind();
	lua_getfield(L, route, "meal_venue_key");
	const bool home_meal = lua_type(L, -1) == LUA_TSTRING &&
						   std::string(lua_tostring(L, -1)).rfind("home:", 0) == 0;
	lua_pop(L, 1);
	const bool home_goal_active = (kind == "rest" && std::string(schedule) == "home") ||
								  (kind == "emergency" && needs_early_meal) ||
								  (kind == "dinner" && needs_dinner) ||
								  (kind == "lunch_home" && needs_lunch && home_meal);
	if (has_home_goal && !home_goal_active) {
		clearTask();
		clearHomeGoal();
		has_home_goal = false;
	}
	if (has_home_goal &&
			(std::string(status) == "blocked" || std::string(status) == "interrupted")) {
		lua_pushcfunction(L, l_native_earth_mob_remember_route_failure);
		lua_pushvalue(L, route);
		lua_pushliteral(L, "failed_home_legs");
		lua_getfield(L, route, "destination");
		lua_pushnumber(L, now + 30.0);
		lua_call(L, 4, 0);
		const bool emergency = homeGoalKind() == "emergency";
		clearTask();
		clearHomeGoal();
		lua_pushnumber(L, 4.0);
		lua_setfield(L, route, "retry");
		if (emergency) {
			lua_pushnumber(L, 4.0);
			lua_setfield(L, route, "emergency_meal_retry");
		}
	} else if (has_home_goal && std::string(status) == "arrived") {
		clearHomeGoal();
	}

	if (!needs_dinner) {
		lua_pushnil(L);
		lua_setfield(L, route, "dinner_paused");
	}
	lua_getfield(L, route, "emergency_meal_day");
	const bool has_emergency_day = !lua_isnil(L, -1);
	const bool same_day = lua_rawequal(L, -1, 9) != 0;
	lua_pop(L, 1);
	lua_getfield(L, route, "emergency_meal_slot");
	const bool same_slot = lua_rawequal(L, -1, 7) != 0;
	lua_pop(L, 1);
	if (has_emergency_day && (!needs_early_meal || !same_day || !same_slot)) {
		clearTask();
		if (homeGoalKind() == "emergency")
			clearHomeGoal();
		for (const char *field : {"emergency_meal_day", "emergency_meal_slot"}) {
			lua_pushnil(L);
			lua_setfield(L, route, field);
		}
	}

	if (!lunch_open) {
		lua_getfield(L, route, "meal_venue_key");
		const bool has_meal_venue = lua_toboolean(L, -1) != 0;
		if (has_meal_venue) {
			const int venue = lua_gettop(L);
			std::string venue_key;
			if (lua_type(L, venue) == LUA_TSTRING) {
				size_t length;
				const char *value = lua_tolstring(L, venue, &length);
				venue_key.assign(value, length);
			}
			clearTask();
			if (venue_key.rfind("home:", 0) != 0) {
				const std::string seat_key = "lunch:" + venue_key;
				lua_pushvalue(L, 12);
				lua_pushlstring(L, seat_key.data(), seat_key.size());
				lua_getfield(L, route, "home_key");
				lua_getfield(L, route, "meal_venue_day");
				if (lua_isnil(L, -1)) {
					lua_pop(L, 1);
					lua_pushvalue(L, 9);
				}
				lua_pushboolean(L, false);
				lua_call(L, 4, 0);
			}
			for (const char *field : {"meal_venue_key", "meal_venue_pos"}) {
				lua_pushnil(L);
				lua_setfield(L, route, field);
			}
		}
		lua_pop(L, 1);
	}
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_home_meal_step(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	const int route = 2;
	if (!std::isfinite(luaL_checknumber(L, 7)))
		return luaL_argerror(L, 7, "invalid citizen meal day");
	const char *status = luaL_checkstring(L, 8);
	const bool needs_early_meal = lua_toboolean(L, 10) != 0;
	const bool needs_dinner = lua_toboolean(L, 11) != 0;

	lua_getfield(L, route, "home");
	if (!lua_istable(L, -1))
		return luaL_error(L, "citizen route has no home position");
	const int home = lua_gettop(L);
	auto coordinate = [L](int position, const char *axis) {
		lua_getfield(L, position, axis);
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	const double dx = coordinate(3, "x") - coordinate(home, "x");
	const double dy = coordinate(3, "y") - coordinate(home, "y");
	const double dz = coordinate(3, "z") - coordinate(home, "z");
	const double distance_squared = dx * dx + dy * dy + dz * dz;

	auto clearTask = [&]() {
		lua_pushcfunction(L, l_set_native_mob_task_target);
		lua_pushvalue(L, 1);
		lua_pushnil(L);
		lua_call(L, 2, 1);
		lua_pop(L, 1);
	};
	auto assignHomeLeg = [&](const char *purpose) {
		lua_pushcfunction(L, l_native_earth_citizen_assign_home_leg);
		for (int index : {1, 2, 3, 4, 5})
			lua_pushvalue(L, index);
		lua_pushstring(L, purpose);
		lua_pushvalue(L, 6);
		lua_call(L, 7, 1);
		const bool assigned = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return assigned;
	};
	auto homeGoalActive = [&]() {
		lua_getfield(L, route, "home_goal_pos");
		const bool active = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return active;
	};
	auto decrementRetry = [&](const char *field) {
		lua_getfield(L, route, field);
		const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_pushnumber(L, std::max(0.0, value - 2.0));
		lua_setfield(L, route, field);
	};
	const double retry_distance_squared = 1.5 * 1.5;

	if (needs_early_meal) {
		lua_getfield(L, route, "emergency_meal_day");
		const bool same_day = lua_rawequal(L, -1, 7) != 0;
		lua_pop(L, 1);
		lua_getfield(L, route, "emergency_meal_slot");
		const bool same_slot = lua_rawequal(L, -1, 9) != 0;
		lua_pop(L, 1);
		if (!same_day || !same_slot) {
			lua_pushvalue(L, 7);
			lua_setfield(L, route, "emergency_meal_day");
			lua_pushvalue(L, 9);
			lua_setfield(L, route, "emergency_meal_slot");
			lua_pushnumber(L, 0.0);
			lua_setfield(L, route, "emergency_meal_retry");
		}
		decrementRetry("emergency_meal_retry");
		lua_getfield(L, route, "emergency_meal_retry");
		const double emergency_retry = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (distance_squared > retry_distance_squared &&
				(std::string(status) == "blocked" ||
						std::string(status) == "interrupted")) {
			clearTask();
			lua_pushnil(L);
			lua_setfield(L, route, "destination");
			lua_pushnumber(L, 4.0);
			lua_setfield(L, route, "emergency_meal_retry");
		} else if (distance_squared > retry_distance_squared && emergency_retry == 0.0 &&
				   !homeGoalActive()) {
			if (!assignHomeLeg("emergency")) {
				lua_pushnumber(L, 10.0);
				lua_setfield(L, route, "emergency_meal_retry");
			}
		}
	} else if (needs_dinner) {
		if (distance_squared <= retry_distance_squared) {
			lua_getfield(L, route, "dinner_paused");
			const bool dinner_paused = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!dinner_paused) {
				clearTask();
				lua_pushcfunction(L, l_set_native_mob_task_target);
				lua_pushvalue(L, 1);
				lua_pushvalue(L, 3);
				lua_pushnumber(L, 0.25);
				lua_call(L, 3, 1);
				const bool paused = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (paused) {
					lua_pushvalue(L, 3);
					lua_setfield(L, route, "destination");
					lua_pushboolean(L, true);
					lua_setfield(L, route, "dinner_paused");
				}
			}
		} else if (std::string(status) == "blocked" ||
				   std::string(status) == "interrupted") {
			clearTask();
			lua_pushnil(L);
			lua_setfield(L, route, "destination");
			lua_pushnumber(L, 4.0);
			lua_setfield(L, route, "retry");
		} else if (!homeGoalActive()) {
			lua_getfield(L, route, "retry");
			const double retry = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			if (retry == 0.0 && !assignHomeLeg("dinner")) {
				lua_pushnumber(L, 10.0);
				lua_setfield(L, route, "retry");
			}
		}
	}
	lua_pop(L, 1);
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_weekend_leg_step(lua_State *L)
{
	luaL_checkstack(L, 24, "weekend leg route stack");
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	const int route = 2;
	const char *status = luaL_checkstring(L, 6);
	const double now = luaL_checknumber(L, 7);
	const double day = luaL_checknumber(L, 8);
	if (!std::isfinite(now) || !std::isfinite(day))
		return luaL_argerror(L, 7, "invalid weekend route time");
	luaL_checktype(L, 13, LUA_TTABLE);
	luaL_checktype(L, 14, LUA_TFUNCTION);
	if (!lua_toboolean(L, 9)) {
		lua_pushboolean(L, false);
		return 1;
	}
	for (int index : {10, 11, 12})
		luaL_checktype(L, index, LUA_TFUNCTION);
	lua_getfield(L, route, "weekend_venue_key");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int venue_key = lua_gettop(L);
	lua_getfield(L, route, "weekend_venue_pos");
	if (!lua_istable(L, -1))
		return luaL_error(L, "weekend venue route has no target position");
	const int venue_pos = lua_gettop(L);
	auto coordinate = [L](int position, const char *axis) {
		lua_getfield(L, position, axis);
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	const double dx = coordinate(3, "x") - coordinate(venue_pos, "x");
	const double dy = coordinate(3, "y") - coordinate(venue_pos, "y");
	const double dz = coordinate(3, "z") - coordinate(venue_pos, "z");
	const double distance_squared = dx * dx + dy * dy + dz * dz;
	auto clearTask = [&]() {
		lua_pushcfunction(L, l_set_native_mob_task_target);
		lua_pushvalue(L, 1);
		lua_pushnil(L);
		lua_call(L, 2, 1);
		lua_pop(L, 1);
	};
	auto clearVenue = [&]() {
		for (const char *field : {"weekend_venue_key", "weekend_venue_pos",
					 "weekend_venue_opening_hours", "destination"}) {
			lua_pushnil(L);
			lua_setfield(L, route, field);
		}
	};
	auto releaseSeat = [&]() {
		lua_pushvalue(L, 12);
		lua_pushvalue(L, venue_key);
		lua_getfield(L, route, "home_key");
		lua_getfield(L, route, "weekend_venue_day");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushnumber(L, day);
		}
		lua_pushboolean(L, false);
		lua_call(L, 4, 0);
	};

	if (std::string(status) == "blocked") {
		lua_pushvalue(L, 11);
		lua_pushvalue(L, route);
		lua_getfield(L, route, "destination");
		lua_pushnumber(L, now + 30.0);
		lua_call(L, 3, 0);
		clearTask();
		lua_pushnil(L);
		lua_setfield(L, route, "destination");
		lua_pushnumber(L, 4.0);
		lua_setfield(L, route, "weekend_retry");
	} else if (std::string(status) == "interrupted") {
		clearTask();
		releaseSeat();
		clearVenue();
		lua_pushnumber(L, 10.0);
		lua_setfield(L, route, "weekend_retry");
	} else {
		lua_getfield(L, route, "weekend_retry");
		const bool retry_due = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0.0;
		lua_pop(L, 1);
		lua_getfield(L, route, "destination");
		const bool has_destination = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (distance_squared > 1.5 * 1.5 && retry_due &&
				(std::string(status) == "arrived" || !has_destination)) {
			lua_pushvalue(L, 10);
			for (int index : {1, 2})
				lua_pushvalue(L, index);
			lua_pushvalue(L, venue_pos);
			for (int index : {3, 4, 5})
				lua_pushvalue(L, index);
			lua_call(L, 6, 1);
			const bool assigned = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!assigned) {
				clearTask();
				releaseSeat();
				clearVenue();
				lua_pushnumber(L, 10.0);
				lua_setfield(L, route, "weekend_retry");
			}
		}
	}
	const bool at_venue = distance_squared <= 1.5 * 1.5;
	if (at_venue) {
		lua_getfield(L, route, "weekend_venue_key");
		const int current_venue = lua_gettop(L);
		lua_getfield(L, route, "home_key");
		const int current_home = lua_gettop(L);
		if (!lua_isnil(L, current_venue)) {
			lua_pushnil(L);
			while (lua_next(L, 13) != 0) {
				const int other_object = lua_gettop(L) - 1;
				const int other_route = lua_gettop(L);
				bool matches =
						!lua_rawequal(L, other_object, 1) && lua_istable(L, other_route);
				if (matches) {
					lua_getfield(L, other_route, "weekend_venue_key");
					matches = lua_rawequal(L, current_venue, -1);
					lua_pop(L, 1);
				}
				if (matches) {
					lua_getfield(L, other_route, "home_key");
					matches = !lua_rawequal(L, current_home, -1);
					lua_pop(L, 1);
				}
				if (matches) {
					lua_getfield(L, other_object, "get_pos");
					lua_pushvalue(L, other_object);
					lua_call(L, 1, 1);
					const int other_pos = lua_gettop(L);
					if (lua_istable(L, other_pos)) {
						auto positionCoordinate = [L](int position, const char *axis) {
							lua_getfield(L, position, axis);
							const double value = lua_tonumber(L, -1);
							lua_pop(L, 1);
							return value;
						};
						const double dx =
								coordinate(3, "x") - positionCoordinate(other_pos, "x");
						const double dy =
								coordinate(3, "y") - positionCoordinate(other_pos, "y");
						const double dz =
								coordinate(3, "z") - positionCoordinate(other_pos, "z");
						if (dx * dx + dy * dy + dz * dz <= 4.0 * 4.0) {
							lua_pushvalue(L, 14);
							lua_pushvalue(L, current_home);
							lua_getfield(L, other_route, "home_key");
							lua_call(L, 2, 0);
							lua_pop(L, 1);
							lua_pop(L, 2);
							lua_pushboolean(L, true);
							return 1;
						}
					}
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 2);
	}
	lua_pushboolean(L, at_venue);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_lunch_leg_step(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	const int route = 2;
	const char *status = luaL_checkstring(L, 6);
	const double now = luaL_checknumber(L, 7);
	const bool needs_lunch = lua_toboolean(L, 9) != 0;
	if (!std::isfinite(now))
		return luaL_argerror(L, 7, "invalid lunch route time");
	for (int index : {10, 11, 12, 13})
		luaL_checktype(L, index, LUA_TFUNCTION);
	if (!needs_lunch)
		return 0;

	lua_getfield(L, route, "meal_venue_key");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	const int venue_key = lua_gettop(L);
	if (lua_type(L, venue_key) != LUA_TSTRING)
		return luaL_error(L, "citizen meal venue key is not a string");
	std::size_t venue_key_length = 0;
	const char *venue_key_data = lua_tolstring(L, venue_key, &venue_key_length);
	const std::string meal_venue_key(venue_key_data, venue_key_length);
	lua_getfield(L, route, "meal_venue_pos");
	if (!lua_istable(L, -1))
		return luaL_error(L, "citizen meal venue has no target position");
	const int venue_pos = lua_gettop(L);
	auto coordinate = [L](int position, const char *axis) {
		lua_getfield(L, position, axis);
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	const double dx = coordinate(3, "x") - coordinate(venue_pos, "x");
	const double dy = coordinate(3, "y") - coordinate(venue_pos, "y");
	const double dz = coordinate(3, "z") - coordinate(venue_pos, "z");
	const double distance_squared = dx * dx + dy * dy + dz * dz;
	const bool home_meal = meal_venue_key.rfind("home:", 0) == 0;

	auto clearTask = [&]() {
		lua_pushcfunction(L, l_set_native_mob_task_target);
		lua_pushvalue(L, 1);
		lua_pushnil(L);
		lua_call(L, 2, 1);
		lua_pop(L, 1);
	};
	auto releaseSeat = [&]() {
		const std::string seat_key = "lunch:" + meal_venue_key;
		lua_pushvalue(L, 12);
		lua_pushlstring(L, seat_key.data(), seat_key.size());
		lua_getfield(L, route, "home_key");
		lua_getfield(L, route, "meal_venue_day");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushvalue(L, 8);
		}
		lua_pushboolean(L, false);
		lua_call(L, 4, 0);
	};
	auto clearMealVenue = [&]() {
		for (const char *field : {"meal_venue_key", "meal_venue_pos", "destination"}) {
			lua_pushnil(L);
			lua_setfield(L, route, field);
		}
	};

	if (home_meal) {
		lua_getfield(L, route, "retry");
		const bool retry_due = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0.0;
		lua_pop(L, 1);
		lua_getfield(L, route, "home_goal_pos");
		const bool has_home_goal = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (distance_squared > 1.5 * 1.5 && retry_due && !has_home_goal) {
			lua_pushcfunction(L, l_native_earth_citizen_assign_home_leg);
			for (int index : {1, 2, 3, 4, 5})
				lua_pushvalue(L, index);
			lua_pushliteral(L, "lunch_home");
			lua_pushvalue(L, 13);
			lua_call(L, 7, 1);
			const bool assigned = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!assigned) {
				lua_pushnumber(L, 4.0);
				lua_setfield(L, route, "retry");
			}
		}
		return 0;
	}

	if (std::string(status) == "blocked") {
		lua_pushvalue(L, 11);
		lua_pushvalue(L, route);
		lua_getfield(L, route, "destination");
		lua_pushnumber(L, now + 30.0);
		lua_call(L, 3, 0);
		clearTask();
		lua_pushnil(L);
		lua_setfield(L, route, "destination");
		lua_pushnumber(L, 4.0);
		lua_setfield(L, route, "retry");
	} else if (std::string(status) == "interrupted") {
		clearTask();
		releaseSeat();
		clearMealVenue();
		lua_pushnumber(L, 4.0);
		lua_setfield(L, route, "retry");
	} else {
		lua_getfield(L, route, "retry");
		const bool retry_due = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0.0;
		lua_pop(L, 1);
		lua_getfield(L, route, "destination");
		const bool has_destination = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (distance_squared > 1.5 * 1.5 && retry_due &&
				(std::string(status) == "arrived" || !has_destination)) {
			lua_pushvalue(L, 10);
			for (int index : {1, 2})
				lua_pushvalue(L, index);
			lua_pushvalue(L, venue_pos);
			for (int index : {3, 4, 5})
				lua_pushvalue(L, index);
			lua_call(L, 6, 1);
			const bool assigned = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!assigned) {
				clearTask();
				releaseSeat();
				clearMealVenue();
				lua_pushnumber(L, 4.0);
				lua_setfield(L, route, "retry");
			}
		}
	}
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_work_leg_step(lua_State *L)
{
	luaL_checkstack(L, 24, "work leg route stack");
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	const int route = 2;
	const char *status = luaL_checkstring(L, 6);
	const double now = luaL_checknumber(L, 7);
	const bool work_open = lua_toboolean(L, 8) != 0;
	const double day = luaL_checknumber(L, 9);
	const double timeofday = luaL_checknumber(L, 10);
	if (!std::isfinite(now) || !std::isfinite(day) || !std::isfinite(timeofday))
		return luaL_argerror(L, 7, "invalid workplace route time");
	for (int index : {11, 12, 13, 14, 15})
		luaL_checktype(L, index, LUA_TFUNCTION);
	if (!work_open)
		return 0;

	lua_getfield(L, route, "workplace_pos");
	const bool has_workplace = lua_istable(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, route, "work_retry");
	const double retry = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (!has_workplace && retry != 0.0)
		return 0;

	auto setTarget = [&](int target) {
		lua_pushvalue(L, 15);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, target);
		lua_pushnumber(L, 1.5);
		lua_call(L, 3, 1);
		const bool assigned = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return assigned;
	};
	auto clearWorkplace = [&]() {
		for (const char *field : {"workplace_key", "workplace_pos", "workplace_goal_pos",
					 "workplace_goal_routes", "workplace_opening_hours", "destination"}) {
			lua_pushnil(L);
			lua_setfield(L, route, field);
		}
	};
	auto scheduleRetry = [&](const char *field, double delay) {
		lua_pushnumber(L, delay);
		lua_setfield(L, route, field);
	};
	auto samePosition = [&](int a, int b) {
		if (!lua_istable(L, a) || !lua_istable(L, b))
			return false;
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, a, axis);
			const double av = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, b, axis);
			const double bv = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (av != bv)
				return false;
		}
		return true;
	};
	auto nextLeg = [&](int goal) {
		lua_pushvalue(L, 11);
		for (int index : {3, goal})
			lua_pushvalue(L, index);
		lua_getfield(L, route, "home");
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 5);
		lua_getfield(L, route, "workplace_goal_routes");
		lua_getfield(L, route, "failed_workplace_legs");
		lua_call(L, 7, 1);
		return lua_gettop(L);
	};
	auto assignNextLeg = [&](int goal, bool clear_on_failure) {
		const int next = nextLeg(goal);
		const bool assigned = lua_istable(L, next) && setTarget(next);
		if (assigned) {
			lua_pushvalue(L, next);
			lua_pushvalue(L, next);
			lua_setfield(L, route, "destination");
			lua_setfield(L, route, "workplace_pos");
		} else if (clear_on_failure) {
			clearWorkplace();
			scheduleRetry("work_retry", 10.0);
		} else {
			lua_pushnil(L);
			lua_setfield(L, route, "destination");
			scheduleRetry("work_retry", 10.0);
		}
		lua_pop(L, 1);
		return assigned;
	};

	lua_getfield(L, route, "workplace_pos");
	const int workplace_pos = lua_gettop(L);
	lua_getfield(L, route, "workplace_goal_pos");
	const int goal = lua_istable(L, -1) ? lua_gettop(L) : workplace_pos;
	lua_getfield(L, route, "destination");
	const int destination = lua_gettop(L);
	const bool workplace_task = samePosition(destination, workplace_pos);
	if (has_workplace) {
		if (workplace_task && std::string(status) == "blocked") {
			lua_pushvalue(L, 12);
			lua_pushvalue(L, route);
			lua_pushvalue(L, workplace_pos);
			lua_pushnumber(L, now + 30.0);
			lua_call(L, 3, 0);
			lua_pushvalue(L, 15);
			lua_pushvalue(L, 1);
			lua_pushnil(L);
			lua_pushnumber(L, 1.5);
			lua_call(L, 3, 1);
			lua_pop(L, 1);
			assignNextLeg(goal, false);
		} else if (workplace_task && std::string(status) == "interrupted") {
			lua_pushvalue(L, 15);
			lua_pushvalue(L, 1);
			lua_pushnil(L);
			lua_pushnumber(L, 1.5);
			lua_call(L, 3, 1);
			lua_pop(L, 1);
			clearWorkplace();
			scheduleRetry("work_retry", 10.0);
		} else {
			lua_getfield(L, 3, "x");
			const double px = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, 3, "y");
			const double py = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, 3, "z");
			const double pz = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, workplace_pos, "x");
			const double wx = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, workplace_pos, "y");
			const double wy = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, workplace_pos, "z");
			const double wz = lua_tonumber(L, -1);
			lua_pop(L, 1);
			const double dx = px - wx, dy = py - wy, dz = pz - wz;
			if (dx * dx + dy * dy + dz * dz <= 1.5 * 1.5 ||
					(std::string(status) == "arrived" && workplace_task)) {
				if (!samePosition(workplace_pos, goal)) {
					assignNextLeg(goal, true);
				} else {
					lua_pushvalue(L, 15);
					lua_pushvalue(L, 1);
					lua_pushnil(L);
					lua_pushnumber(L, 1.5);
					lua_call(L, 3, 1);
					lua_pop(L, 1);
					clearWorkplace();
					scheduleRetry("work_retry", 10.0);
				}
			} else if (!workplace_task && retry == 0.0) {
				assignNextLeg(goal, true);
			}
		}
	} else {
		lua_pushvalue(L, 13);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, route);
		lua_pushvalue(L, 6);
		lua_pushliteral(L, "none");
		lua_call(L, 4, 1);
		const bool deferred = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (deferred) {
			scheduleRetry("work_retry", 6.0);
		} else {
			lua_pushvalue(L, 14);
			lua_pushvalue(L, 3);
			lua_getfield(L, route, "home");
			lua_getfield(L, route, "workplace_kind");
			lua_pushvalue(L, 9);
			lua_pushvalue(L, 10);
			lua_pushvalue(L, 4);
			lua_pushvalue(L, 5);
			lua_pushvalue(L, route);
			lua_call(L, 8, 2);
			const int workplace = lua_gettop(L) - 1;
			const int leg = workplace + 1;
			if (lua_istable(L, workplace) && lua_istable(L, leg) && setTarget(leg)) {
				lua_getfield(L, workplace, "key");
				if (lua_type(L, -1) == LUA_TSTRING)
					lua_setfield(L, route, "workplace_key");
				else {
					lua_pop(L, 1);
					lua_pushnil(L);
					lua_setfield(L, route, "workplace_key");
				}
				lua_pushvalue(L, leg);
				lua_setfield(L, route, "workplace_pos");
				lua_getfield(L, workplace, "anchor");
				lua_getfield(L, -1, "pos");
				lua_remove(L, -2);
				lua_setfield(L, route, "workplace_goal_pos");
				lua_getfield(L, workplace, "anchor");
				lua_getfield(L, -1, "opening_hours");
				lua_remove(L, -2);
				lua_setfield(L, route, "workplace_opening_hours");
				lua_pushvalue(L, leg);
				lua_setfield(L, route, "destination");
			} else {
				scheduleRetry("work_retry", 10.0);
			}
		}
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_schedule_context(lua_State *L)
{
	luaL_checkstack(L, 32, "citizen schedule context stack");
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	luaL_checktype(L, 7, LUA_TFUNCTION);
	luaL_checktype(L, 8, LUA_TFUNCTION);
	luaL_checktype(L, 13, LUA_TTABLE);
	luaL_checktype(L, 10, LUA_TSTRING);
	for (int index : {12, 14})
		luaL_checktype(L, index, LUA_TFUNCTION);
	const int route = 2;
	const int output = lua_gettop(L) + 1;
	lua_newtable(L);

	lua_pushvalue(L, 5);
	lua_getfield(L, route, "longitude");
	lua_call(L, 1, 2);
	const int day = lua_gettop(L) - 1;
	const int timeofday = lua_gettop(L);
	lua_pushvalue(L, day);
	lua_setfield(L, output, "day");
	lua_pushvalue(L, timeofday);
	lua_setfield(L, output, "timeofday");

	auto boundedSetting = [&](const char *name, int fallback, int minimum, int maximum) {
		lua_pushvalue(L, 6);
		lua_pushstring(L, name);
		lua_pushinteger(L, fallback);
		lua_pushinteger(L, minimum);
		lua_pushinteger(L, maximum);
		lua_call(L, 4, 1);
		const lua_Integer value = luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		return value;
	};
	const lua_Integer weekday_origin =
			boundedSetting("fm_earth_mob_weekday_origin", 0, 0, 6);
	const lua_Integer market_day = boundedSetting("fm_earth_mob_market_day", 6, 0, 6);
	const lua_Integer weekend_mask =
			boundedSetting("fm_earth_mob_weekend_mask", 65, 0, 127);
	lua_pushinteger(L, weekday_origin);
	lua_setfield(L, output, "weekday_origin");
	lua_pushinteger(L, market_day);
	lua_setfield(L, output, "market_day");
	lua_pushinteger(L, weekend_mask);
	lua_setfield(L, output, "weekend_mask");

	lua_pushcfunction(L, l_native_village_brain_calendar);
	lua_pushvalue(L, day);
	lua_pushinteger(L, weekday_origin);
	lua_pushinteger(L, market_day);
	lua_pushinteger(L, weekend_mask);
	lua_getfield(L, route, "workplace_kind");
	lua_pushboolean(L, std::string(lua_tostring(L, 3)) == "weekend");
	lua_call(L, 6, 4);
	const int calendar = lua_gettop(L) - 3;
	int calendar_index = 0;
	for (const char *field :
			{"weekday", "weekend_day", "market_workday", "market_shopping_day"}) {
		lua_pushvalue(L, calendar + calendar_index++);
		lua_setfield(L, output, field);
	}
	lua_pop(L, 4);

	lua_pushcfunction(L, l_native_village_brain_meal_windows);
	lua_pushvalue(L, timeofday);
	lua_call(L, 1, 6);
	const int windows = lua_gettop(L) - 5;
	const char *window_fields[] = {
			"breakfast_open", "lunch_open", "dinner_open", "early_slot"};
	int window_index = 0;
	for (int index = 0; index < 4; ++index) {
		lua_pushvalue(L, windows + window_index++);
		lua_setfield(L, output, window_fields[index]);
	}
	lua_pop(L, 6);

	auto settingBool = [&](const char *name, bool fallback) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "settings");
		lua_remove(L, -2);
		const int settings = lua_gettop(L);
		lua_getfield(L, settings, "get_bool");
		lua_pushvalue(L, settings);
		lua_pushstring(L, name);
		lua_pushboolean(L, fallback);
		lua_call(L, 3, 1);
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		return result;
	};
	const bool weekend_visits_enabled = settingBool("fm_earth_mob_weekend_visits", true);
	lua_pushboolean(L, weekend_visits_enabled);
	lua_setfield(L, output, "weekend_visits_enabled");

	auto callVisitGate = [&](int callback) {
		lua_pushvalue(L, callback);
		lua_pushvalue(L, route);
		lua_pushvalue(L, day);
		lua_pushvalue(L, timeofday);
		lua_call(L, 3, 1);
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	lua_getfield(L, output, "market_shopping_day");
	const bool market_shopping_day = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, output, "market_workday");
	const bool market_workday = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	const bool market_shopping_visit =
			market_shopping_day && weekend_visits_enabled && callVisitGate(7);
	const bool weekend_visit = std::string(lua_tostring(L, 3)) == "weekend" &&
							   !market_workday && !market_shopping_day &&
							   weekend_visits_enabled && callVisitGate(8);
	lua_pushboolean(L, market_shopping_visit);
	lua_setfield(L, output, "market_shopping_visit");
	lua_pushboolean(L, weekend_visit);
	lua_setfield(L, output, "weekend_visit");

	lua_getfield(L, output, "weekend_day");
	const bool weekend_day = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_earth_citizen_social_visit);
	lua_pushvalue(L, 9);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, route);
	lua_pushboolean(L, market_shopping_visit || weekend_visit);
	lua_pushvalue(L, 10);
	lua_pushvalue(L, 11);
	lua_pushvalue(L, day);
	lua_call(L, 7, 1);
	const bool social_visit = lua_toboolean(L, -1) != 0;
	lua_pushvalue(L, -1);
	lua_setfield(L, output, "social_visit");
	lua_pop(L, 1);
	lua_getfield(L, route, "weekend_venue_key");
	const bool has_weekend_venue = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, route, "market_visit_day");
	const bool market_visit_day =
			lua_isnumber(L, -1) && lua_tonumber(L, -1) == lua_tonumber(L, day);
	lua_pop(L, 1);
	lua_getfield(L, route, "weekend_visit_day");
	const bool weekend_visit_day =
			lua_isnumber(L, -1) && lua_tonumber(L, -1) == lua_tonumber(L, day);
	lua_pop(L, 1);
	const bool visiting_weekend = social_visit && !has_weekend_venue &&
								  ((market_shopping_visit && market_visit_day) ||
										  (weekend_visit && weekend_visit_day));
	lua_pushboolean(L, visiting_weekend);
	lua_setfield(L, output, "visiting_weekend");

	lua_pushvalue(L, 12);
	lua_pushvalue(L, route);
	lua_pushvalue(L, day);
	lua_call(L, 2, 1);
	const int work_start = lua_gettop(L);
	lua_pushcfunction(L, l_native_village_brain_work_open);
	lua_pushvalue(L, day);
	lua_pushvalue(L, timeofday);
	lua_pushinteger(L, weekday_origin);
	lua_pushinteger(L, market_day);
	lua_pushinteger(L, weekend_mask);
	lua_getfield(L, route, "workplace_kind");
	lua_getfield(L, route, "work_shift");
	lua_pushboolean(L, lua_type(L, -1) == LUA_TSTRING &&
							   std::string(lua_tostring(L, -1)) == "evening");
	lua_remove(L, -2);
	for (const char *schedule_name : {"home", "day", "weekend"})
		lua_pushboolean(L, std::string(lua_tostring(L, 3)) == schedule_name);
	lua_pushboolean(L, lua_toboolean(L, 4));
	lua_pushvalue(L, work_start);
	lua_pushboolean(L, settingBool("fm_earth_mob_schedule", true));
	lua_pushboolean(L, settingBool("fm_earth_mob_workplaces", true));
	lua_call(L, 14, 1);
	lua_pushvalue(L, -1);
	lua_setfield(L, output, "work_open");
	lua_pop(L, 2);

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_native_mob_scalar");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "hunger");
	lua_call(L, 2, 1);
	const int hunger = lua_gettop(L);

	auto hasAmbientMeal = [&](const std::string &slot) {
		lua_getfield(L, route, "home_key");
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return false;
		}
		const std::string meal_key = "meal:" + std::string(lua_tostring(L, -1));
		lua_pop(L, 1);
		lua_getfield(L, 13, "get_string");
		lua_pushvalue(L, 13);
		lua_pushlstring(L, meal_key.data(), meal_key.size());
		if (lua_pcall(L, 2, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return false;
		}
		const std::string ledger = lua_tostring(L, -1);
		lua_pop(L, 1);
		const size_t colon = ledger.find(':');
		if (colon == std::string::npos || colon == 0)
			return false;
		const std::string previous_day = ledger.substr(0, colon);
		char *end = nullptr;
		const double parsed_day = std::strtod(previous_day.c_str(), &end);
		return end == previous_day.c_str() + previous_day.size() &&
			   parsed_day == lua_tonumber(L, day) &&
			   ledger.substr(colon + 1).find(slot + ",") != std::string::npos;
	};
	lua_getfield(L, output, "early_slot");
	const std::string early_slot = luaL_checkstring(L, -1);
	lua_pop(L, 1);
	const bool ambient_lunch = hasAmbientMeal("lunch");
	const bool ambient_dinner = hasAmbientMeal("dinner");
	const bool ambient_early = hasAmbientMeal(early_slot);
	auto mealHungerLimit = [&](const char *name, int fallback) {
		lua_pushvalue(L, 14);
		lua_pushstring(L, name);
		lua_pushinteger(L, fallback);
		lua_call(L, 2, 1);
		const double value = luaL_checknumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	lua_pushcfunction(L, l_native_village_brain_meal_needs);
	lua_pushvalue(L, timeofday);
	lua_pushvalue(L, hunger);
	lua_pushboolean(L, settingBool("fm_earth_mob_meals", true));
	lua_pushboolean(L, weekend_day);
	lua_getfield(L, route, "work_shift");
	lua_pushboolean(L, lua_type(L, -1) == LUA_TSTRING &&
							   std::string(lua_tostring(L, -1)) == "evening");
	lua_remove(L, -2);
	for (bool value : {ambient_lunch, ambient_dinner, ambient_early, social_visit})
		lua_pushboolean(L, value);
	lua_getfield(L, route, "workplace_pos");
	lua_pushboolean(L, !lua_isnil(L, -1));
	lua_remove(L, -2);
	lua_getfield(L, route, "weekend_venue_key");
	lua_pushboolean(L, !lua_isnil(L, -1));
	lua_remove(L, -2);
	lua_getfield(L, route, "meal_venue_key");
	lua_pushboolean(L, !lua_isnil(L, -1));
	lua_remove(L, -2);
	lua_pushnumber(L, mealHungerLimit("fm_earth_mob_meal_hunger_limit", 70));
	lua_pushnumber(L, mealHungerLimit("fm_earth_mob_emergency_meal_hunger_limit", 10));
	lua_call(L, 14, 3);
	const int meal_needs = lua_gettop(L) - 2;
	int meal_index = 0;
	for (const char *field : {"needs_lunch", "needs_dinner", "needs_early_meal"}) {
		lua_pushvalue(L, meal_needs + meal_index++);
		lua_setfield(L, output, field);
	}
	lua_pop(L, 3);
	lua_settop(L, output);
	return 1;
}
