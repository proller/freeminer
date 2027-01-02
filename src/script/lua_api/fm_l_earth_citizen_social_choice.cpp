// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <string>

namespace
{
int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

bool pushCoreFunction(lua_State *L, const char *name)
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
	return true;
}

bool pushCachedChoice(lua_State *L, int route, int brain, int object, double day,
		bool has_cache, bool &choice)
{
	if (has_cache && !lua_isnoneornil(L, brain) &&
			pushCoreFunction(L, "native_village_brain_social_choice")) {
		lua_pushvalue(L, brain);
		lua_pushvalue(L, object);
		lua_pushnumber(L, day);
		if (lua_pcall(L, 3, 1, 0) == 0 && lua_isboolean(L, -1)) {
			choice = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return true;
		}
		lua_pop(L, 1);
	} else {
		lua_getfield(L, route, "neural_social_day");
		const bool same_day = lua_isnumber(L, -1) && lua_tonumber(L, -1) == day;
		lua_pop(L, 1);
		lua_getfield(L, route, "neural_social_selected");
		const bool selected = lua_isboolean(L, -1);
		if (same_day && selected) {
			choice = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return true;
		}
		lua_pop(L, 1);
	}
	return false;
}

void storeChoice(lua_State *L, int route, int brain, int object, double day,
		bool has_cache, bool choice)
{
	if (has_cache && pushCoreFunction(L, "native_village_brain_set_social_choice")) {
		lua_pushvalue(L, brain);
		lua_pushvalue(L, object);
		lua_pushnumber(L, day);
		lua_pushboolean(L, choice);
		lua_pcall(L, 4, 1, 0);
		lua_pop(L, 1);
		return;
	}
	lua_pushnumber(L, day);
	lua_setfield(L, route, "neural_social_day");
	lua_pushboolean(L, choice);
	lua_setfield(L, route, "neural_social_selected");
}

void logSocial(lua_State *L, const char *event, int route, int selected, int proposed)
{
	lua_getfield(L, route, "home_key");
	const char *home = lua_tostring(L, -1);
	const char *selected_text = lua_tostring(L, selected);
	const char *proposed_text = lua_tostring(L, proposed);
	const std::string message = std::string("[freeminer_earth_mobs] event=") + event +
								" home=" + (home ? home : "nil") +
								" selected=" + (selected_text ? selected_text : "nil") +
								" proposed=" + (proposed_text ? proposed_text : "nil");
	lua_pop(L, 1);
	const int base = lua_gettop(L);
	if (pushCoreFunction(L, "log")) {
		lua_pushliteral(L, "action");
		lua_pushlstring(L, message.data(), message.size());
		lua_pcall(L, 2, 0, 0);
	}
	lua_settop(L, base);
}

void pushJobChoices(lua_State *L)
{
	lua_createtable(L, 2, 0);
	for (int i = 1; i <= 2; ++i) {
		lua_createtable(L, 0, 1);
		lua_pushstring(L, i == 1 ? "visit" : "earth_workplace");
		lua_setfield(L, -2, "kind");
		lua_rawseti(L, -2, i);
	}
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_social_visit(lua_State *L)
{
	luaL_checktype(L, 3, LUA_TTABLE);
	const int base = lua_gettop(L);
	const int route = absoluteIndex(L, 3);
	const bool visit = lua_toboolean(L, 4) != 0;
	const double day = luaL_checknumber(L, 7);
	const bool has_brain = !lua_isnoneornil(L, 1);
	const bool has_cache = pushCoreFunction(L, "native_village_brain_social_choice");
	lua_pop(L, has_cache ? 1 : 0);
	const bool can_cache =
			has_cache && pushCoreFunction(L, "native_village_brain_set_social_choice");
	lua_pop(L, can_cache ? 1 : 0);
	bool choice = true;
	bool has_choice = pushCachedChoice(L, route, 1, 2, day, can_cache, choice);
	if (has_choice && !choice) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, route, "weekend_venue_key");
	const bool has_weekend_venue = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	const char *mode = lua_tostring(L, 5);
	const bool has_job_model = !(lua_isboolean(L, 6) && !lua_toboolean(L, 6));
	if (!visit || has_weekend_venue || !has_brain || !mode ||
			std::string(mode) == "rules" || has_choice) {
		lua_pushboolean(L, visit);
		return 1;
	}
	if (has_job_model && pushCoreFunction(L, "native_village_brain_job_category")) {
		lua_pushvalue(L, 1);
		pushJobChoices(L);
		lua_pushvalue(L, 2);
		if (lua_pcall(L, 3, 5, 0) == 0) {
			const int category = absoluteIndex(L, -5);
			const int proposal = absoluteIndex(L, -4);
			const int has_fvn2 = absoluteIndex(L, -3);
			const int committed = absoluteIndex(L, -2);
			const int selected = absoluteIndex(L, -1);
			if (lua_toboolean(L, has_fvn2)) {
				const bool allow = !lua_toboolean(L, committed) ||
								   !lua_isboolean(L, selected) ||
								   lua_toboolean(L, selected);
				storeChoice(L, route, 1, 2, day, can_cache, allow);
				logSocial(L, "brain_job_category", route, category, proposal);
				lua_pushboolean(L, visit && allow);
				return 1;
			}
			lua_settop(L, base);
		} else {
			lua_settop(L, base);
		}
	}
	if (pushCoreFunction(L, "native_village_brain_decide")) {
		lua_pushvalue(L, 1);
		lua_pushnumber(L, 1);
		lua_pushvalue(L, 2);
		lua_pushliteral(L, "none");
		lua_pushboolean(L, true);
		lua_pushboolean(L, true);
		if (lua_pcall(L, 6, 6, 0) == 0) {
			const int activity = absoluteIndex(L, -6);
			const int proposal = absoluteIndex(L, -5);
			const int committed = absoluteIndex(L, -4);
			const int selected = absoluteIndex(L, -2);
			const int deferred = absoluteIndex(L, -1);
			if (lua_toboolean(L, committed) || lua_toboolean(L, deferred)) {
				const bool allow =
						!lua_isboolean(L, selected) || lua_toboolean(L, selected);
				storeChoice(L, route, 1, 2, day, can_cache, allow);
				if (!lua_isnil(L, proposal))
					logSocial(L, "brain_activity", route, activity, proposal);
				lua_pushboolean(L, visit && allow);
				return 1;
			}
			lua_settop(L, base);
		} else {
			lua_settop(L, base);
		}
	}
	lua_pushboolean(L, visit);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_defer_workplace_search(lua_State *L)
{
	luaL_checktype(L, 3, LUA_TTABLE);
	if (lua_isnoneornil(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 3, "destination");
	const bool has_destination = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (has_destination ||
			(lua_type(L, 4) == LUA_TSTRING &&
					std::string(lua_tostring(L, 4)) == "moving") ||
			!pushCoreFunction(L, "native_village_brain_decide")) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	const int route = absoluteIndex(L, 3);
	lua_pushvalue(L, 1);
	lua_pushnumber(L, 1);
	lua_pushvalue(L, 2);
	lua_pushliteral(L, "none");
	lua_pushboolean(L, false);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 6, 6, 0) != 0) {
		lua_settop(L, base - 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int activity = absoluteIndex(L, -6);
	const int proposal = absoluteIndex(L, -5);
	const bool defer = lua_toboolean(L, -1) != 0;
	if (!lua_isnil(L, proposal))
		logSocial(L, "brain_activity", route, activity, proposal);
	lua_settop(L, base - 1);
	lua_pushboolean(L, defer);
	return 1;
}
