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

bool sameRouteMeal(lua_State *L, int route, lua_Number day, lua_Number slot)
{
	lua_getfield(L, route, "neural_meal_day");
	const bool same_day = lua_isnumber(L, -1) && lua_tonumber(L, -1) == day;
	lua_pop(L, 1);
	lua_getfield(L, route, "neural_meal_slot");
	const bool same_slot = lua_isnumber(L, -1) && lua_tonumber(L, -1) == slot;
	lua_pop(L, 1);
	lua_getfield(L, route, "neural_meal_selected");
	const bool selected = lua_isboolean(L, -1);
	lua_pop(L, 1);
	return same_day && same_slot && selected;
}

void pushRouteMeal(lua_State *L, int route, lua_Number day, lua_Number slot, bool eat)
{
	lua_pushnumber(L, day);
	lua_setfield(L, route, "neural_meal_day");
	lua_pushnumber(L, slot);
	lua_setfield(L, route, "neural_meal_slot");
	lua_pushboolean(L, eat);
	lua_setfield(L, route, "neural_meal_selected");
}

void logProposal(lua_State *L, int route, int activity_index, int proposal_index)
{
	if (lua_isnil(L, proposal_index))
		return;
	lua_getfield(L, route, "home_key");
	const char *home = lua_tostring(L, -1);
	const char *activity = lua_tostring(L, activity_index);
	const char *proposal = lua_tostring(L, proposal_index);
	const std::string message =
			std::string("[freeminer_earth_mobs] event=brain_activity home=") +
			(home ? home : "nil") + " selected=" + (activity ? activity : "nil") +
			" proposed=" + (proposal ? proposal : "nil");
	lua_pop(L, 1);
	const int base = lua_gettop(L);
	if (pushCoreFunction(L, "log")) {
		lua_pushliteral(L, "action");
		lua_pushlstring(L, message.data(), message.size());
		lua_pcall(L, 2, 0, 0);
	}
	lua_settop(L, base);
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_should_eat_meal(lua_State *L)
{
	const int base = lua_gettop(L);
	const int route = absoluteIndex(L, 3);
	const lua_Number day = luaL_checknumber(L, 4);
	const lua_Number slot = luaL_checknumber(L, 5);
	const bool has_brain = !lua_isnoneornil(L, 1);
	const bool has_cache = pushCoreFunction(L, "native_village_brain_meal_choice");
	lua_pop(L, has_cache ? 1 : 0);
	const bool can_cache =
			has_cache && pushCoreFunction(L, "native_village_brain_set_meal_choice");
	lua_pop(L, can_cache ? 1 : 0);
	if (can_cache && has_brain &&
			pushCoreFunction(L, "native_village_brain_meal_choice")) {
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushnumber(L, day);
		lua_pushnumber(L, slot);
		if (lua_pcall(L, 4, 1, 0) == 0 && lua_isboolean(L, -1)) {
			const bool eat = lua_toboolean(L, -1);
			lua_settop(L, base);
			lua_pushboolean(L, eat);
			return 1;
		}
		lua_settop(L, base);
	} else if (sameRouteMeal(L, route, day, slot)) {
		lua_getfield(L, route, "neural_meal_selected");
		return 1;
	}
	if (!has_brain || !pushCoreFunction(L, "native_village_brain_decide")) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushnumber(L, 1);
	lua_pushvalue(L, 2);
	lua_pushliteral(L, "none");
	lua_pushboolean(L, false);
	lua_pushboolean(L, true);
	lua_pushboolean(L, true);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 8, 3, 0) != 0) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		return 1;
	}
	const int activity = absoluteIndex(L, -3);
	const int proposal = absoluteIndex(L, -2);
	const int committed = absoluteIndex(L, -1);
	logProposal(L, route, activity, proposal);
	if (!lua_toboolean(L, committed)) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		return 1;
	}
	const char *selected_activity = lua_tostring(L, activity);
	const bool eat = selected_activity && std::string(selected_activity) == "eat";
	if (can_cache && pushCoreFunction(L, "native_village_brain_set_meal_choice")) {
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushnumber(L, day);
		lua_pushnumber(L, slot);
		lua_pushboolean(L, eat);
		const bool stored = lua_pcall(L, 5, 1, 0) == 0;
		lua_settop(L, base);
		if (stored) {
			lua_pushboolean(L, eat);
			return 1;
		}
	} else {
		lua_settop(L, base);
	}
	pushRouteMeal(L, route, day, slot, eat);
	lua_pushboolean(L, eat);
	return 1;
}
