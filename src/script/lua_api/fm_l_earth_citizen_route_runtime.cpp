// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_citizen_routes_common.h"

int ModApiFmMob::l_native_earth_citizen_idle_route_step(lua_State *L)
{
	luaL_checkstack(L, 32, "citizen idle route stack");
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	const int route = 2;
	const char *schedule = luaL_checkstring(L, 6);
	const double roam_radius = luaL_checknumber(L, 7);
	const bool rain_shelter = lua_toboolean(L, 8) != 0;
	const char *status = luaL_checkstring(L, 9);
	const bool schedule_changed = lua_toboolean(L, 10) != 0;
	if (!std::isfinite(roam_radius) || roam_radius < 0.0)
		return luaL_argerror(L, 7, "invalid citizen roam radius");
	for (int index : {11, 12, 13, 14, 15})
		luaL_checktype(L, index, LUA_TFUNCTION);

	auto setTarget = [&](int target, double reach) {
		lua_pushvalue(L, 15);
		lua_pushvalue(L, 1);
		if (target == 0) {
			lua_pushnil(L);
			lua_call(L, 2, 1);
		} else {
			lua_pushvalue(L, target);
			lua_pushnumber(L, reach);
			lua_call(L, 3, 1);
		}
		const bool assigned = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return assigned;
	};
	auto coordinate = [L](int position, const char *axis) {
		lua_getfield(L, position, axis);
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	auto distanceSquared = [&](int a, int b) {
		const double dx = coordinate(a, "x") - coordinate(b, "x");
		const double dy = coordinate(a, "y") - coordinate(b, "y");
		const double dz = coordinate(a, "z") - coordinate(b, "z");
		return dx * dx + dy * dy + dz * dz;
	};

	if (std::string(schedule) == "home") {
		lua_getfield(L, route, "home");
		const int home = lua_gettop(L);
		const double home_distance_squared = distanceSquared(3, home);
		lua_pop(L, 1);
		int rest_target;
		if (home_distance_squared <= 18.0 * 18.0) {
			lua_pushvalue(L, 13);
			lua_pushvalue(L, route);
			lua_pushvalue(L, 3);
			lua_pushboolean(L, rain_shelter);
			lua_call(L, 3, 1);
			if (lua_istable(L, -1))
				rest_target = lua_gettop(L);
			else {
				lua_pop(L, 1);
				lua_getfield(L, route, "home");
				rest_target = lua_gettop(L);
			}
		} else {
			lua_getfield(L, route, "home");
			rest_target = lua_gettop(L);
		}
		const int target = rest_target;
		if (distanceSquared(3, target) <= 1.5 * 1.5) {
			lua_getfield(L, route, "resting");
			const bool resting = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, route, "rest_position");
			const int rest_position = lua_gettop(L);
			const bool resting_here = resting && lua_istable(L, rest_position) &&
									  std::string(status) == "arrived" &&
									  distanceSquared(3, rest_position) <= 0.25 * 0.25;
			lua_pop(L, 1);
			if (!resting_here) {
				if (std::string(status) == "moving" || std::string(status) == "arrived")
					setTarget(0, 0.0);
				if (setTarget(3, 0.25)) {
					lua_pushvalue(L, 3);
					lua_setfield(L, route, "destination");
					for (const char *field : {"home_goal_pos", "home_goal_kind"}) {
						lua_pushnil(L);
						lua_setfield(L, route, field);
					}
					lua_createtable(L, 0, 3);
					for (const char *axis : {"x", "y", "z"}) {
						lua_getfield(L, 3, axis);
						lua_setfield(L, -2, axis);
					}
					lua_setfield(L, route, "rest_position");
					lua_pushboolean(L, true);
					lua_setfield(L, route, "resting");
				} else {
					for (const char *field :
							{"resting", "rest_position", "destination"}) {
						lua_pushnil(L);
						lua_setfield(L, route, field);
					}
				}
			}
		} else {
			lua_getfield(L, route, "home_goal_pos");
			const bool has_home_goal = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, route, "retry");
			const bool retry_due = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0.0;
			lua_pop(L, 1);
			if (!has_home_goal && retry_due) {
				lua_getfield(L, route, "resting");
				const bool resting = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (resting) {
					setTarget(0, 0.0);
					for (const char *field : {"resting", "rest_position"}) {
						lua_pushnil(L);
						lua_setfield(L, route, field);
					}
				}
				lua_pushvalue(L, 14);
				for (int index : {1, 2, 3, 4, 5})
					lua_pushvalue(L, index);
				lua_pushliteral(L, "rest");
				lua_call(L, 6, 1);
				const bool assigned = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!assigned) {
					lua_pushnumber(L, 10.0);
					lua_setfield(L, route, "retry");
				}
			}
		}
		lua_pushboolean(L, true);
		return 1;
	}

	lua_getfield(L, route, "destination");
	const bool has_destination = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, route, "retry");
	const bool retry_due = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0.0;
	lua_pop(L, 1);
	if ((schedule_changed || !has_destination || std::string(status) == "arrived" ||
				std::string(status) == "blocked" ||
				std::string(status) == "interrupted") &&
			retry_due) {
		if (has_destination)
			setTarget(0, 0.0);
		lua_pushnil(L);
		lua_setfield(L, route, "destination");
		lua_pushvalue(L, 11);
		lua_getfield(L, route, "home");
		lua_call(L, 1, 1);
		const int candidates = lua_gettop(L);
		lua_pushvalue(L, 12);
		for (int index : {3, candidates})
			lua_pushvalue(L, index);
		lua_getfield(L, route, "key");
		lua_getfield(L, route, "home");
		lua_pushnumber(L, roam_radius);
		lua_getfield(L, route, "route_id");
		lua_pushvalue(L, 4);
		lua_call(L, 7, 4);
		const int target = lua_gettop(L) - 3;
		const int target_key = target + 1;
		const int route_status = target + 2;
		const int target_route_id = target + 3;
		if (!lua_isnil(L, target) && setTarget(target, 1.5)) {
			lua_pushvalue(L, target);
			lua_setfield(L, route, "anchor");
			lua_pushvalue(L, target_key);
			lua_setfield(L, route, "key");
			lua_pushvalue(L, target);
			lua_setfield(L, route, "destination");
			lua_pushnumber(L, 4.0);
			lua_setfield(L, route, "retry");
			lua_pushvalue(L, target_route_id);
			lua_setfield(L, route, "route_id");
		} else {
			const char *reason = lua_type(L, route_status) == LUA_TSTRING
										 ? lua_tostring(L, route_status)
										 : "";
			lua_pushnumber(L, std::string(reason) == "ranking pending" ||
											  std::string(reason) == "route pending"
									  ? 1.0
									  : 10.0);
			lua_setfield(L, route, "retry");
		}
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_venue_assignment_step(lua_State *L)
{
	luaL_checkstack(L, 24, "citizen venue assignment stack");
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	luaL_checktype(L, 12, LUA_TTABLE);
	luaL_checktype(L, 13, LUA_TTABLE);
	for (int index : {14, 15, 16, 17, 18, 19, 20, 21, 22})
		luaL_checktype(L, index, LUA_TFUNCTION);
	const int route = 2;
	const double day = luaL_checknumber(L, 6);
	const double timeofday = luaL_checknumber(L, 7);
	const double radius = luaL_checknumber(L, 8);
	const bool market_visit = lua_toboolean(L, 9) != 0;
	const bool visiting_weekend = lua_toboolean(L, 10) != 0;
	const bool needs_lunch = lua_toboolean(L, 11) != 0;
	const double market_capacity = luaL_checknumber(L, 23);
	const double cafe_capacity = luaL_checknumber(L, 24);
	if (!std::isfinite(day) || !std::isfinite(timeofday) || !std::isfinite(radius) ||
			radius < 0.0 || !std::isfinite(market_capacity) || market_capacity < 1.0 ||
			!std::isfinite(cafe_capacity) || cafe_capacity < 1.0)
		return luaL_argerror(L, 7, "invalid citizen venue assignment input");

	auto selectVenue = [&](bool market, const char *seat_prefix, double capacity,
							   bool prefer_friend) {
		lua_pushcfunction(L, l_native_earth_citizen_weekend_venue_selection);
		for (int index : {2, 3, 4, 6, 7, 8})
			lua_pushvalue(L, index);
		lua_pushboolean(L, market);
		lua_pushstring(L, seat_prefix);
		lua_pushnumber(L, capacity);
		for (int index : {12, 13, 14, 15, 16, 17, 18, 19})
			lua_pushvalue(L, index);
		lua_pushboolean(L, prefer_friend);
		lua_call(L, 18, 2);
		const int selected = lua_gettop(L) - 1;
		const bool pending = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return std::pair{selected, pending};
	};
	auto changeSeat = [&](int key, bool reserve) {
		lua_pushvalue(L, 20);
		lua_pushvalue(L, key);
		lua_getfield(L, route, "home_key");
		lua_pushnumber(L, day);
		lua_pushboolean(L, reserve);
		lua_call(L, 4, 1);
		const bool changed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return changed;
	};
	auto changeLunchSeat = [&](int key, bool reserve) {
		std::size_t key_length = 0;
		const char *key_data = lua_tolstring(L, key, &key_length);
		if (!key_data)
			return false;
		const std::string seat_key = "lunch:" + std::string(key_data, key_length);
		lua_pushvalue(L, 20);
		lua_pushlstring(L, seat_key.data(), seat_key.size());
		lua_getfield(L, route, "home_key");
		lua_pushnumber(L, day);
		lua_pushboolean(L, reserve);
		lua_call(L, 4, 1);
		const bool changed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return changed;
	};
	auto assignTarget = [&](int target) {
		lua_pushvalue(L, 22);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, target);
		lua_pushnumber(L, 1.5);
		lua_call(L, 3, 1);
		const bool assigned = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return assigned;
	};

	lua_getfield(L, route, "weekend_retry");
	const bool weekend_retry_due = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0.0;
	lua_pop(L, 1);
	lua_getfield(L, route, "weekend_venue_key");
	const bool has_weekend_venue = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (visiting_weekend && weekend_retry_due && !has_weekend_venue) {
		auto [selected, route_pending] = selectVenue(
				market_visit, "", market_visit ? market_capacity : cafe_capacity, true);
		bool committed = false;
		if (lua_istable(L, selected)) {
			lua_getfield(L, selected, "key");
			const int key = lua_gettop(L);
			lua_getfield(L, selected, "anchor");
			const int anchor = lua_gettop(L);
			lua_getfield(L, anchor, "pos");
			const int position = lua_gettop(L);
			committed = changeSeat(key, true) && assignTarget(position);
			if (committed) {
				lua_pushvalue(L, key);
				lua_setfield(L, route, "weekend_venue_key");
				lua_pushnumber(L, day);
				lua_setfield(L, route, "weekend_venue_day");
				lua_pushvalue(L, position);
				lua_setfield(L, route, "weekend_venue_pos");
				lua_getfield(L, anchor, "opening_hours");
				lua_setfield(L, route, "weekend_venue_opening_hours");
				lua_pushvalue(L, position);
				lua_setfield(L, route, "destination");
			} else if (lua_type(L, key) == LUA_TSTRING) {
				changeSeat(key, false);
			}
		}
		if (!committed) {
			lua_pushnumber(L, route_pending ? 1.0 : 10.0);
			lua_setfield(L, route, "weekend_retry");
		}
		lua_settop(L, 24);
		return 0;
	}

	lua_getfield(L, route, "retry");
	const bool lunch_retry_due = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0.0;
	lua_pop(L, 1);
	if (needs_lunch && lunch_retry_due) {
		auto [selected, route_pending] =
				selectVenue(false, "lunch:", cafe_capacity, false);
		if (route_pending) {
			lua_pushnumber(L, 1.0);
			lua_setfield(L, route, "retry");
		} else {
			bool committed = false;
			if (lua_istable(L, selected)) {
				lua_getfield(L, selected, "key");
				const int key = lua_gettop(L);
				lua_getfield(L, selected, "anchor");
				const int anchor = lua_gettop(L);
				lua_getfield(L, anchor, "pos");
				const int position = lua_gettop(L);
				committed = changeLunchSeat(key, true) && assignTarget(position);
				if (committed) {
					lua_pushvalue(L, key);
					lua_setfield(L, route, "meal_venue_key");
					lua_pushnumber(L, day);
					lua_setfield(L, route, "meal_venue_day");
					lua_pushvalue(L, position);
					lua_setfield(L, route, "meal_venue_pos");
					lua_pushvalue(L, position);
					lua_setfield(L, route, "destination");
				} else if (lua_type(L, key) == LUA_TSTRING) {
					changeLunchSeat(key, false);
				}
			}
			if (!committed) {
				lua_pushvalue(L, 21);
				for (int index : {1, 2, 3, 4, 5})
					lua_pushvalue(L, index);
				lua_pushliteral(L, "lunch_home");
				lua_call(L, 6, 1);
				const bool assigned = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (assigned) {
					lua_getfield(L, route, "home_key");
					const std::string home_key = luaL_checkstring(L, -1);
					lua_pop(L, 1);
					const std::string meal_key = "home:" + home_key;
					lua_pushlstring(L, meal_key.data(), meal_key.size());
					lua_setfield(L, route, "meal_venue_key");
					lua_pushnumber(L, day);
					lua_setfield(L, route, "meal_venue_day");
					lua_getfield(L, route, "home");
					lua_setfield(L, route, "meal_venue_pos");
				} else {
					lua_pushnumber(L, 4.0);
					lua_setfield(L, route, "retry");
				}
			}
		}
	}
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_venue_state_step(lua_State *L)
{
	luaL_checkstack(L, 16, "citizen venue state stack");
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 7, LUA_TFUNCTION);
	luaL_checktype(L, 8, LUA_TFUNCTION);
	luaL_checktype(L, 9, LUA_TFUNCTION);
	const int route = 2;
	const double day = luaL_checknumber(L, 3);
	const double timeofday = luaL_checknumber(L, 4);
	const bool work_open = lua_toboolean(L, 5) != 0;
	const bool social_visit = lua_toboolean(L, 6) != 0;
	if (!std::isfinite(day) || !std::isfinite(timeofday))
		return luaL_argerror(L, 3, "invalid citizen venue state time");

	auto clearTask = [&]() {
		lua_pushvalue(L, 9);
		lua_pushvalue(L, 1);
		lua_pushnil(L);
		lua_call(L, 2, 1);
		lua_pop(L, 1);
	};
	auto venueOpen = [&](int hours) {
		if (lua_isnil(L, hours))
			return true;
		lua_pushvalue(L, 7);
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, hours);
		lua_setfield(L, -2, "opening_hours");
		lua_pushnumber(L, day);
		lua_pushnumber(L, timeofday);
		lua_call(L, 3, 1);
		const bool open = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return open;
	};
	auto releaseSeat = [&]() {
		lua_getfield(L, route, "weekend_venue_key");
		const int key = lua_gettop(L);
		lua_pushvalue(L, 8);
		lua_pushvalue(L, key);
		lua_getfield(L, route, "home_key");
		lua_getfield(L, route, "weekend_venue_day");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushnumber(L, day);
		}
		lua_pushboolean(L, false);
		lua_call(L, 4, 0);
		lua_pop(L, 1);
	};
	auto clearWeekendVenue = [&]() {
		for (const char *field : {"weekend_venue_key", "weekend_venue_pos",
					 "weekend_venue_opening_hours", "destination"}) {
			lua_pushnil(L);
			lua_setfield(L, route, field);
		}
	};

	lua_getfield(L, route, "workplace_pos");
	const bool has_workplace = lua_istable(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, route, "workplace_opening_hours");
	const int workplace_hours = lua_gettop(L);
	const bool workplace_open = venueOpen(workplace_hours);
	lua_pop(L, 1);
	if (has_workplace && (!work_open || !workplace_open)) {
		clearTask();
		for (const char *field : {"workplace_key", "workplace_pos", "workplace_goal_pos",
					 "workplace_goal_routes", "workplace_opening_hours", "destination"}) {
			lua_pushnil(L);
			lua_setfield(L, route, field);
		}
		if (work_open) {
			lua_pushnumber(L, 10.0);
			lua_setfield(L, route, "work_retry");
		}
	}

	lua_getfield(L, route, "weekend_venue_key");
	const bool has_weekend_venue = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_weekend_venue && !social_visit) {
		clearTask();
		releaseSeat();
		clearWeekendVenue();
	}
	lua_getfield(L, route, "weekend_venue_opening_hours");
	const int weekend_hours = lua_gettop(L);
	const bool weekend_open = venueOpen(weekend_hours);
	lua_pop(L, 1);
	if (has_weekend_venue && social_visit && !weekend_open) {
		clearTask();
		releaseSeat();
		clearWeekendVenue();
		lua_pushnumber(L, 10.0);
		lua_setfield(L, route, "weekend_retry");
	}
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_weekend_venue_selection(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 8, LUA_TSTRING);
	luaL_checktype(L, 10, LUA_TTABLE);
	luaL_checktype(L, 11, LUA_TTABLE);
	for (int index : {12, 13, 14, 15, 16, 17})
		luaL_checktype(L, index, LUA_TFUNCTION);
	const int route = 1;
	const double day = luaL_checknumber(L, 4);
	const double timeofday = luaL_checknumber(L, 5);
	const double radius = luaL_checknumber(L, 6);
	const bool market = lua_toboolean(L, 7) != 0;
	const double capacity = luaL_checknumber(L, 9);
	const bool use_preferred_venue = lua_toboolean(L, 18) != 0;
	if (!std::isfinite(day) || !std::isfinite(timeofday) || !std::isfinite(radius) ||
			radius < 0.0 || !std::isfinite(capacity) || capacity < 1.0)
		return luaL_argerror(L, 4, "invalid venue selection bounds");
	const int argument_base = lua_gettop(L);

	auto coordinate = [L](int position, const char *axis) {
		lua_getfield(L, position, axis);
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	auto getEntries = [&](int kind) {
		lua_getfield(L, 10, "entries");
		lua_pushvalue(L, route);
		lua_pushinteger(L, kind);
		lua_pushnumber(L, radius);
		lua_pushinteger(L, 32);
		lua_pushinteger(L, 16);
		lua_call(L, 5, 1);
		if (!lua_istable(L, -1))
			luaL_error(L, "venue reach did not return entries");
		return lua_gettop(L);
	};
	auto getParks = [&]() {
		lua_getfield(L, 10, "parks");
		lua_pushvalue(L, route);
		lua_pushnumber(L, day);
		lua_pushnumber(L, timeofday);
		lua_pushnumber(L, radius);
		lua_pushinteger(L, 32);
		lua_pushinteger(L, 16);
		lua_call(L, 6, 1);
		if (!lua_istable(L, -1))
			luaL_error(L, "venue reach did not return parks");
		return lua_gettop(L);
	};

	std::string preferred;
	if (!market && use_preferred_venue) {
		lua_pushvalue(L, 12);
		lua_pushvalue(L, route);
		lua_call(L, 1, 1);
		if (lua_type(L, -1) == LUA_TSTRING) {
			const std::string friend_key = lua_tostring(L, -1);
			lua_pop(L, 1);
			lua_pushnil(L);
			while (lua_next(L, 11) != 0) {
				bool matches = false;
				if (lua_istable(L, -1)) {
					const int friend_route = lua_gettop(L);
					lua_getfield(L, friend_route, "home_key");
					matches = lua_type(L, -1) == LUA_TSTRING &&
							  std::string(lua_tostring(L, -1)) == friend_key;
					lua_pop(L, 1);
					if (matches) {
						lua_getfield(L, friend_route, "weekend_venue_day");
						matches = lua_isnumber(L, -1) && lua_tonumber(L, -1) == day;
						lua_pop(L, 1);
					}
					if (matches) {
						lua_getfield(L, friend_route, "weekend_venue_key");
						if (lua_type(L, -1) == LUA_TSTRING)
							preferred = lua_tostring(L, -1);
						else
							matches = false;
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
				if (matches) {
					lua_pop(L, 1);
					break;
				}
			}
		} else {
			lua_pop(L, 1);
		}
	}

	auto selectFromEntries =
			[&](int entries, const std::string &seat_prefix, bool market_entries,
					const std::string &preferred_key) -> std::pair<int, bool> {
		const int entries_top = lua_gettop(L);
		if (!market_entries && !preferred_key.empty()) {
			lua_getglobal(L, "table");
			lua_getfield(L, -1, "sort");
			lua_remove(L, -2);
			lua_pushvalue(L, entries);
			lua_pushlstring(L, preferred_key.data(), preferred_key.size());
			lua_pushcclosure(L, preferredVenueLess, 1);
			lua_call(L, 2, 0);
		}
		lua_newtable(L);
		const int candidates = lua_gettop(L);
		lua_newtable(L);
		const int targets = lua_gettop(L);
		int count = 0;
		const int entry_count = lua_objlen(L, entries);
		const int row_base = entries_top + 2;
		for (int i = 1; i <= entry_count; ++i) {
			lua_rawgeti(L, entries, i);
			const int entry = lua_gettop(L);
			lua_getfield(L, entry, "anchor");
			const int anchor = lua_gettop(L);
			if (!lua_istable(L, anchor)) {
				lua_settop(L, row_base);
				continue;
			}
			lua_getfield(L, entry, "key");
			std::string venue_key;
			if (lua_type(L, -1) == LUA_TSTRING)
				venue_key = lua_tostring(L, -1);
			else {
				lua_settop(L, row_base);
				continue;
			}
			lua_pop(L, 1);
			if (market_entries)
				venue_key = "market:" + venue_key;
			const std::string seat_key = seat_prefix + venue_key;
			lua_getfield(L, anchor, "pos");
			const int position = lua_gettop(L);
			if (!lua_istable(L, position)) {
				lua_settop(L, row_base);
				continue;
			}
			bool valid = true;
			if (market_entries) {
				lua_getfield(L, anchor, "workplace_kind");
				valid = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 7.0;
				lua_pop(L, 1);
			}
			if (valid) {
				lua_pushvalue(L, 13);
				lua_pushlstring(L, seat_key.data(), seat_key.size());
				lua_pushnumber(L, day);
				lua_call(L, 2, 1);
				valid = lua_isnumber(L, -1) && lua_tonumber(L, -1) < capacity;
				lua_pop(L, 1);
			}
			if (valid) {
				lua_getfield(L, anchor, "route_id");
				const int route_id = lua_gettop(L);
				const double venue_y = coordinate(position, "y");
				lua_getfield(L, route, "home");
				const int home = lua_gettop(L);
				const double home_x = coordinate(home, "x");
				const double home_y = coordinate(home, "y");
				const double home_z = coordinate(home, "z");
				const double dx = coordinate(position, "x") - home_x;
				const double dy = venue_y - home_y;
				const double dz = coordinate(position, "z") - home_z;
				const bool in_radius = dx * dx + dy * dy + dz * dz <= radius * radius;
				lua_pushvalue(L, 14);
				lua_pushvalue(L, 3);
				lua_pushvalue(L, route_id);
				lua_pushnumber(L, venue_y);
				lua_pushnumber(L, home_y);
				lua_call(L, 4, 1);
				valid = lua_toboolean(L, -1) != 0 && in_radius;
				lua_pop(L, 1);
				lua_pop(L, 2);
			}
			if (valid) {
				lua_pushvalue(L, 15);
				lua_pushvalue(L, anchor);
				lua_pushnumber(L, day);
				lua_pushnumber(L, timeofday);
				lua_call(L, 3, 1);
				valid = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
			if (valid) {
				lua_pushvalue(L, 16);
				lua_pushvalue(L, anchor);
				lua_pushliteral(L, "");
				lua_call(L, 2, 1);
				valid = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
			if (valid) {
				++count;
				if (market_entries) {
					lua_createtable(L, 0, 2);
					lua_pushlstring(L, venue_key.data(), venue_key.size());
					lua_setfield(L, -2, "key");
					lua_pushvalue(L, anchor);
					lua_setfield(L, -2, "anchor");
				} else {
					lua_pushvalue(L, entry);
				}
				lua_rawseti(L, candidates, count);
				lua_pushvalue(L, position);
				lua_rawseti(L, targets, count);
			}
			lua_settop(L, row_base);
		}
		lua_pushvalue(L, 17);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, targets);
		lua_pushboolean(L, true);
		lua_call(L, 3, 1);
		const bool pending = lua_isnil(L, -1);
		int selected = LUA_NOREF;
		if (lua_isnumber(L, -1)) {
			const double index = lua_tonumber(L, -1);
			if (std::isfinite(index) && std::floor(index) == index && index >= 1.0 &&
					index <= count) {
				lua_rawgeti(L, candidates, static_cast<int>(index));
				selected = luaL_ref(L, LUA_REGISTRYINDEX);
			}
		}
		lua_settop(L, argument_base);
		return {selected, pending};
	};

	std::pair<int, bool> selection = selectFromEntries(getEntries(market ? 7 : 6),
			market ? "" : lua_tostring(L, 8), market, preferred);
	if (!market && selection.first == LUA_NOREF && !selection.second) {
		selection = selectFromEntries(getParks(), lua_tostring(L, 8), false, preferred);
	}
	if (selection.first == LUA_NOREF)
		lua_pushnil(L);
	else {
		lua_rawgeti(L, LUA_REGISTRYINDEX, selection.first);
		luaL_unref(L, LUA_REGISTRYINDEX, selection.first);
	}
	lua_pushboolean(L, selection.second);
	return 2;
}

int ModApiFmMob::l_native_earth_citizen_route_storage_read(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "storage");
	const int storage = lua_gettop(L);
	lua_getfield(L, storage, "get_string");
	lua_pushvalue(L, storage);
	lua_pushvalue(L, 1);
	lua_call(L, 2, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_route_collect(lua_State *L)
{
	luaL_checkstack(L, 32, "citizen route collection stack");
	lua_getfield(L, lua_upvalueindex(1), "route_graph_persistent_radius");
	lua_call(L, 0, 1);
	const int radius = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "nearby_persistent_batches");
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_pushvalue(L, radius);
	lua_getfield(L, lua_upvalueindex(1), "route_graph_persistent_batch_limit");
	lua_call(L, 0, 1);
	lua_pushvalue(L, radius);
	lua_pushvalue(L, radius);
	lua_call(L, 5, 0);
	lua_getfield(L, lua_upvalueindex(1), "nearby_street_anchors");
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_getfield(L, lua_upvalueindex(1), "ROUTE_GRAPH_RADIUS");
	lua_getfield(L, lua_upvalueindex(1), "ROUTE_GRAPH_LOCAL_ANCHOR_LIMIT");
	lua_getfield(L, lua_upvalueindex(1), "ROUTE_GRAPH_BATCH_LIMIT");
	lua_call(L, 4, 1);
	const int anchors = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "route_graph");
	lua_getfield(L, -1, "collect_cached");
	lua_remove(L, -2);
	lua_pushvalue(L, anchors);
	lua_getfield(L, lua_upvalueindex(1), "batches");
	lua_getfield(L, lua_upvalueindex(1), "source_counts");
	lua_getfield(L, lua_upvalueindex(1), "route_graph_anchor_limit");
	lua_call(L, 0, 1);
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_mapgen_setting");
	lua_remove(L, -2);
	lua_pushliteral(L, "chunksize");
	lua_call(L, 1, 1);
	const double chunksize = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 5;
	lua_pop(L, 1);
	lua_pushnumber(L, 16 * chunksize);
	lua_pushnumber(L, std::ceil(luaL_checknumber(L, radius) / 8));
	lua_call(L, 7, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_route_component(lua_State *L)
{
	luaL_checkstack(L, 32, "citizen route component stack");
	if (lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushcfunction(L, l_native_earth_mob_route_component);
	lua_getfield(L, lua_upvalueindex(1), "route_graph_cache");
	lua_pushvalue(L, 2);
	lua_pushliteral(L, "@");
	lua_getfield(L, lua_upvalueindex(1), "position_key");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	lua_concat(L, 3);
	lua_pushnumber(L, static_cast<double>(porting::getTimeUs()) / 1000000.0);
	lua_getfield(L, lua_upvalueindex(1), "cache_identity");
	lua_pushvalue(L, 2);
	lua_getfield(L, lua_upvalueindex(1), "route_graph_route_limit");
	lua_call(L, 0, 1);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushcclosure(L, l_native_earth_citizen_route_storage_read, 1);
	lua_getfield(L, lua_upvalueindex(1), "write_storage");
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_citizen_route_collect, 2);
	lua_call(L, 9, 2);
	return 2;
}

int ModApiFmMob::l_native_earth_citizen_routes(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checkstack(L, 48, "citizen route setup stack");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_citizen_route_component, 1);
	const int component = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_citizen_venues);
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	const int venues = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_market_initialize);
	lua_getfield(L, 1, "storage");
	lua_getfield(L, venues, "market_seller_at");
	lua_getfield(L, venues, "nearby_market");
	lua_call(L, 3, 1);
	const int market = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_citizen_work_routes);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, component);
	lua_getfield(L, venues, "venue_is_open");
	lua_call(L, 3, 1);
	const int work = lua_gettop(L);
	lua_newtable(L);
	const int result = lua_gettop(L);
	auto copy = [&](int source, const char *name) {
		lua_getfield(L, source, name);
		lua_setfield(L, result, name);
	};
	lua_pushcfunction(L, l_native_earth_mob_route_compatible);
	lua_setfield(L, result, "route_is_compatible");
	lua_pushvalue(L, component);
	lua_setfield(L, result, "route_component_for");
	for (const char *name : {"venue_is_open", "market_seller_at", "nearby_market",
				 "nearby_open_parks", "nearby_workplaces"})
		copy(venues, name);
	lua_pushvalue(L, market);
	lua_setfield(L, result, "market_trading");
	for (const char *name : {"work_shift_preference", "work_shift_for",
				 "citizen_workplace_kind", "route_target", "commute_radius",
				 "next_workplace_leg", "find_workplace", "remember_failed_workplace_leg"})
		copy(work, name);
	lua_pushcfunction(L, l_native_earth_mob_route_contains);
	lua_setfield(L, result, "anchor_in_route_component");
	lua_pushcfunction(L, l_native_earth_mob_route_ids);
	lua_setfield(L, result, "anchor_route_ids");
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_route_planning_steps(lua_State *L)
{
	luaL_checkstack(L, 32, "Earth citizen route planning stack");
	for (int index : {2, 3, 4, 5, 9, 13, 17})
		luaL_checktype(L, index, LUA_TTABLE);
	luaL_checktype(L, 6, LUA_TSTRING);
	luaL_checktype(L, 7, LUA_TSTRING);
	luaL_checktype(L, 15, LUA_TNUMBER);
	const int deps = 13;
	auto push_dep = [&](const char *name) { lua_getfield(L, deps, name); };
	auto push_context = [&](const char *name) { lua_getfield(L, 9, name); };

	push_dep("maybe_feed_ambient_meal");
	for (int index : {1, 2, 3})
		lua_pushvalue(L, index);
	push_dep("should_eat_meal");
	lua_call(L, 4, 0);

	lua_pushcfunction(L, l_native_earth_citizen_home_goal_step);
	for (int index : {1, 2, 6})
		lua_pushvalue(L, index);
	for (const char *field : {"needs_early_meal", "needs_dinner", "needs_lunch",
				 "early_slot", "lunch_open", "day"})
		push_context(field);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	push_dep("change_weekend_seat");
	lua_call(L, 12, 0);

	lua_pushcfunction(L, l_native_earth_citizen_venue_state_step);
	for (int index : {1, 2})
		lua_pushvalue(L, index);
	for (const char *field : {"day", "timeofday", "work_open", "social_visit"})
		push_context(field);
	push_dep("venue_is_open");
	push_dep("change_weekend_seat");
	push_dep("set_task_target");
	lua_call(L, 9, 0);

	lua_pushcfunction(L, l_native_earth_citizen_home_meal_step);
	for (int index : {1, 2, 3, 4, 5})
		lua_pushvalue(L, index);
	push_dep("next_workplace_leg");
	push_context("day");
	lua_pushvalue(L, 7);
	for (const char *field : {"early_slot", "needs_early_meal", "needs_dinner"})
		push_context(field);
	lua_call(L, 11, 0);

	lua_pushcfunction(L, l_native_earth_citizen_weekend_leg_step);
	for (int index : {1, 2, 3, 4, 5})
		lua_pushvalue(L, index);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	for (const char *field : {"day", "social_visit"})
		push_context(field);
	for (const char *field : {"assign_venue_leg", "remember_failed_venue_leg",
				 "change_weekend_seat", "route_actors", "make_resident_friends"})
		push_dep(field);
	lua_call(L, 14, 0);

	lua_pushcfunction(L, l_native_earth_citizen_lunch_leg_step);
	for (int index : {1, 2, 3, 4, 5})
		lua_pushvalue(L, index);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	for (const char *field : {"day", "needs_lunch"})
		push_context(field);
	for (const char *field : {"assign_venue_leg", "remember_failed_venue_leg",
				 "change_weekend_seat", "next_workplace_leg"})
		push_dep(field);
	lua_call(L, 13, 0);

	lua_pushcfunction(L, l_native_earth_citizen_venue_assignment_step);
	for (int index : {1, 2, 3, 4, 5})
		lua_pushvalue(L, index);
	for (const char *field : {"day", "timeofday"})
		push_context(field);
	lua_pushvalue(L, 10);
	for (const char *field : {"market_shopping_visit", "visiting_weekend", "needs_lunch"})
		push_context(field);
	for (const char *field : {"venue_reach", "route_actors", "resident_friend",
				 "weekend_seat_count", "route_is_compatible", "venue_is_open",
				 "check_site", "native_mob_route_costs", "change_weekend_seat",
				 "assign_home_leg", "set_task_target"})
		push_dep(field);
	lua_pushvalue(L, 11);
	lua_pushvalue(L, 12);
	lua_call(L, 24, 0);

	lua_pushcfunction(L, l_native_earth_citizen_work_leg_step);
	for (int index : {1, 2, 3, 4, 5})
		lua_pushvalue(L, index);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	for (const char *field : {"work_open", "day", "timeofday"})
		push_context(field);
	for (const char *field : {"next_workplace_leg", "remember_failed_workplace_leg",
				 "defer_workplace_search", "find_workplace", "set_task_target"})
		push_dep(field);
	lua_call(L, 15, 1);
	const bool work_step_done = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!work_step_done) {
		lua_pushcfunction(L, l_native_earth_citizen_idle_route_step);
		for (int index : {1, 2, 3, 4, 5, 6})
			lua_pushvalue(L, index);
		lua_pushvalue(L, 15);
		lua_pushvalue(L, 16);
		lua_pushvalue(L, 7);
		lua_pushvalue(L, 14);
		for (const char *field : {"nearby_street_anchors", "route_target",
					 "find_indoor_rest_target", "assign_home_leg", "set_task_target"})
			push_dep(field);
		lua_call(L, 15, 0);
	}

	lua_pushcfunction(L, l_native_earth_citizen_sleep_visibility);
	for (int index : {1, 2, 6, 16, 7, 3, 17, 18, 19})
		lua_pushvalue(L, index);
	for (const char *field : {"citizen_brain", "set_sleep_pose", "village_brain_decide"})
		push_dep(field);
	lua_call(L, 12, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_route_tick(lua_State *L)
{
	luaL_checkstack(L, 48, "Earth citizen route tick stack");
	luaL_checktype(L, 1, LUA_TTABLE); // Tracked route actors.
	const lua_Integer maximum = luaL_checkinteger(L, 2);
	const bool hide_sleeping = lua_toboolean(L, 3) != 0;
	luaL_checktype(L, 4, LUA_TTABLE); // Route tick dependencies.
	const int actors = 1;
	const int deps = 4;
	const int base = lua_gettop(L);
	auto push_dep = [&](const char *name) {
		lua_getfield(L, deps, name);
		return lua_gettop(L);
	};
	auto push_call = [&](int function, std::initializer_list<int> args, int results) {
		lua_pushvalue(L, function);
		for (int arg : args)
			lua_pushvalue(L, arg);
		lua_call(L, static_cast<int>(args.size()), results);
	};
	auto push_native_call = [&](lua_CFunction function, std::initializer_list<int> args,
									int results) {
		lua_pushcfunction(L, function);
		for (int arg : args)
			lua_pushvalue(L, arg);
		lua_call(L, static_cast<int>(args.size()), results);
	};
	const int route_component_fn = push_dep("route_component_for");
	const int schedule_state_fn = push_dep("schedule_state");
	const int bounded_integer_fn = push_dep("bounded_integer_setting");
	const int bounded_count_fn = push_dep("bounded_count_setting");
	const int local_calendar_fn = push_dep("local_calendar");
	const int market_visit_open_fn = push_dep("market_visit_open");
	const int weekend_visit_open_fn = push_dep("weekend_visit_open");
	const int citizen_brain = push_dep("citizen_brain");
	const int citizen_brain_mode = push_dep("citizen_brain_mode");
	const int citizen_has_job_model = push_dep("citizen_has_job_model");
	const int work_start_time_fn = push_dep("work_start_time");
	const int storage = push_dep("storage");
	const int meal_hunger_limit_fn = push_dep("meal_hunger_limit");
	const int planning_deps = push_dep("route_planning_deps");
	const int release_actor_fn = push_dep("release_route_actor");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_native_mob_task_status");
	lua_remove(L, -2);
	const int task_status_fn = lua_gettop(L);
	lua_newtable(L);
	const int sleep_players = lua_gettop(L);
	if (hide_sleeping) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "get_connected_players");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_call(L, 0, 1);
			if (lua_istable(L, -1)) {
				const int players = lua_gettop(L);
				int output = 0;
				for (int i = 1, count = lua_objlen(L, players); i <= count; ++i) {
					lua_rawgeti(L, players, i);
					const int player = lua_gettop(L);
					lua_getfield(L, player, "get_pos");
					if (lua_isfunction(L, -1)) {
						lua_pushvalue(L, player);
						lua_call(L, 1, 1);
						if (lua_istable(L, -1))
							lua_rawseti(L, sleep_players, ++output);
						else
							lua_pop(L, 1);
					} else {
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		} else {
			lua_pop(L, 1);
		}
	}
	const int base_with_sleep_players = lua_gettop(L);
	lua_pushboolean(L, hide_sleeping);
	const int hide_sleeping_value = lua_gettop(L);
	lua_pushnil(L);
	lua_Integer tracked = 0;
	while (lua_next(L, actors) != 0) {
		const int route = lua_gettop(L);
		const int object = route - 1;
		++tracked;
		if (tracked > maximum)
			break;
		const int pair_top = lua_gettop(L);
		lua_getfield(L, object, "get_pos");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
		} else {
			lua_pushvalue(L, object);
			lua_call(L, 1, 1);
		}
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			push_call(release_actor_fn, {object, route}, 1);
			lua_pop(L, 1);
			lua_settop(L, pair_top - 1);
			continue;
		}
		const int position = lua_gettop(L);
		lua_pushvalue(L, route_component_fn);
		lua_getfield(L, route, "home");
		lua_getfield(L, route, "home_route_id");
		lua_call(L, 2, 2);
		const int route_graph = lua_gettop(L) - 1;
		const int route_anchors = lua_gettop(L);
		lua_pushvalue(L, schedule_state_fn);
		lua_pushvalue(L, position);
		lua_getfield(L, route, "longitude");
		lua_call(L, 2, 3);
		const int schedule = lua_gettop(L) - 2;
		const int roam_radius = lua_gettop(L) - 1;
		const int rain_shelter = lua_gettop(L);
		lua_pushvalue(L, bounded_integer_fn);
		lua_pushliteral(L, "fm_earth_mob_venue_radius");
		lua_pushinteger(L, 128);
		lua_pushinteger(L, 10);
		lua_pushinteger(L, 1024);
		lua_call(L, 4, 1);
		const lua_Number venue_setting = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_pushnumber(
				L, std::max<lua_Number>(venue_setting, lua_tonumber(L, roam_radius)));
		const int venue_reach_radius = lua_gettop(L);
		lua_pushcfunction(L, l_native_earth_citizen_route_maintenance);
		lua_pushvalue(L, object);
		lua_pushvalue(L, route);
		lua_pushvalue(L, schedule);
		lua_pushnumber(L, 2.0);
		lua_call(L, 4, 2);
		const int schedule_changed = lua_gettop(L) - 1;
		const int route_now = lua_gettop(L);
		push_call(task_status_fn, {object}, 1);
		const int task_status = lua_gettop(L);
		push_native_call(l_native_earth_citizen_schedule_context,
				{object, route, schedule, rain_shelter, local_calendar_fn,
						bounded_integer_fn, market_visit_open_fn, weekend_visit_open_fn,
						citizen_brain, citizen_brain_mode, citizen_has_job_model,
						work_start_time_fn, storage, meal_hunger_limit_fn},
				1);
		const int schedule_context = lua_gettop(L);
		lua_pushvalue(L, bounded_integer_fn);
		lua_pushliteral(L, "fm_earth_mob_market_stalls");
		lua_pushinteger(L, 4);
		lua_pushinteger(L, 1);
		lua_pushinteger(L, 16);
		lua_call(L, 4, 1);
		const int market_stalls = lua_gettop(L);
		lua_pushvalue(L, bounded_integer_fn);
		lua_pushliteral(L, "fm_earth_mob_cafe_seats");
		lua_pushinteger(L, 2);
		lua_pushinteger(L, 1);
		lua_pushinteger(L, 16);
		lua_call(L, 4, 1);
		const int cafe_seats = lua_gettop(L);
		lua_pushvalue(L, bounded_count_fn);
		lua_pushliteral(L, "fm_earth_mob_sleep_visibility_radius");
		lua_pushinteger(L, 64);
		lua_pushinteger(L, 256);
		lua_call(L, 3, 1);
		const int sleep_radius = lua_gettop(L);
		lua_pushcfunction(L, l_native_earth_citizen_route_planning_steps);
		for (int index : {object, route, position, route_graph, route_anchors, schedule,
					 task_status, route_now, schedule_context, venue_reach_radius,
					 market_stalls, cafe_seats, planning_deps, schedule_changed,
					 roam_radius, rain_shelter, sleep_players, hide_sleeping_value,
					 sleep_radius})
			lua_pushvalue(L, index);
		lua_call(L, 19, 0);
		lua_settop(L, pair_top - 1);
	}
	if (tracked > maximum)
		return 0;
	lua_settop(L, base_with_sleep_players);
	lua_settop(L, base);
	return 0;
}
