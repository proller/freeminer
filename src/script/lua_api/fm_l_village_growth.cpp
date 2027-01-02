// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_plan_default_food(lua_State *L)
{
	luaL_checkstack(L, 36, "native village food planner stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TTABLE);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	lua_getfield(L, 1, "_load");
	if (!lua_isfunction(L, -1))
		return fail("village state loader is unavailable");
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
		return fail("could not load village state");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "alarm");
	const bool alarm = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (alarm) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, village, "setup_actor");
	const char *actor_text = lua_tostring(L, -1);
	const std::string actor = actor_text ? actor_text : "";
	lua_pop(L, 1);
	lua_getfield(L, 1, "get_food_reserve");
	if (!lua_isfunction(L, -1))
		return fail("food reserve query is unavailable");
	lua_pushvalue(L, 2);
	lua_pushlstring(L, actor.data(), actor.size());
	lua_pushvalue(L, 3);
	lua_pushinteger(L, 3);
	if (lua_pcall(L, 4, 1, 0) != 0)
		return fail("food reserve query failed");
	const int food = absolute_index(L, -1);
	bool seek_forage = !lua_istable(L, food);
	if (lua_istable(L, food)) {
		lua_getfield(L, food, "reliable");
		const bool reliable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, food, "meals");
		const double meals = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		seek_forage = !reliable || meals <= 0.0;
	}
	if (seek_forage) {
		lua_getfield(L, 1, "plan_auto_forage");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, 2);
			if (lua_pcall(L, 1, 1, 0) != 0)
				return fail("automatic forage planning failed");
			if (!lua_isnil(L, -1) && lua_toboolean(L, -1))
				return 1;
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}
	// Avoid touching the stockpile when a cooking or processing job already
	// owns the food work for this village.
	lua_pushcfunction(L, l_native_village_auto_food_processing_steps);
	lua_pushvalue(L, village);
	lua_pushvalue(L, food);
	lua_newtable(L);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 4, 2, 0) != 0)
		return fail("native food processing preflight failed");
	if (lua_isnil(L, -2)) {
		const char *error = lua_tostring(L, -1);
		const std::string message = error ? error : "food work pending";
		return fail(message.c_str());
	}
	lua_pop(L, 2);
	lua_getfield(L, 1, "get_stockpile");
	if (!lua_isfunction(L, -1))
		return fail("stockpile query is unavailable");
	lua_pushvalue(L, 2);
	lua_pushlstring(L, actor.data(), actor.size());
	if (lua_pcall(L, 2, 2, 0) != 0)
		return fail("stockpile query failed");
	if (!lua_istable(L, -2)) {
		const char *error = lua_tostring(L, -1);
		const std::string message = error ? error : "stockpile is unavailable";
		return fail(message.c_str());
	}
	const int stacks = absolute_index(L, -2);
	lua_getfield(L, 1, "get_stockpile_slot_locks");
	if (!lua_isfunction(L, -1))
		return fail("stockpile slot lock query is unavailable");
	lua_pushvalue(L, 2);
	lua_pushlstring(L, actor.data(), actor.size());
	if (lua_pcall(L, 2, 2, 0) != 0 || !lua_istable(L, -2))
		return fail("stockpile slot lock query failed");
	const int locks = absolute_index(L, -2);
	lua_newtable(L);
	const int counts = absolute_index(L, -1);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return fail("ItemStack is unavailable");
	const int item_stack = absolute_index(L, -1);
	const lua_Integer slot_count = static_cast<lua_Integer>(lua_objlen(L, stacks));
	for (lua_Integer slot = 1; slot <= slot_count; ++slot) {
		lua_rawgeti(L, locks, slot);
		const bool locked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (locked)
			continue;
		lua_pushvalue(L, item_stack);
		lua_rawgeti(L, stacks, slot);
		if (lua_pcall(L, 1, 1, 0) != 0 || (!lua_isuserdata(L, -1) && !lua_istable(L, -1)))
			return fail("could not read a stockpile item stack");
		const int stack = absolute_index(L, -1);
		lua_getfield(L, stack, "get_name");
		if (!lua_isfunction(L, -1))
			return fail("item stack name query is unavailable");
		lua_pushvalue(L, stack);
		if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
			return fail("item stack name query failed");
		const char *name = lua_tostring(L, -1);
		const std::string item_name = name ? name : "";
		lua_pop(L, 1);
		lua_getfield(L, stack, "get_count");
		if (!lua_isfunction(L, -1))
			return fail("item stack count query is unavailable");
		lua_pushvalue(L, stack);
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_isnumber(L, -1))
			return fail("item stack count query failed");
		const double item_count = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!item_name.empty() && std::isfinite(item_count) && item_count > 0.0) {
			lua_getfield(L, counts, item_name.c_str());
			const double existing = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			lua_pushnumber(L, existing + item_count);
			lua_setfield(L, counts, item_name.c_str());
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, 1, "get_food_reserve");
	if (!lua_isfunction(L, -1))
		return fail("food reserve query is unavailable");
	lua_pushvalue(L, 2);
	lua_pushlstring(L, actor.data(), actor.size());
	lua_pushvalue(L, 3);
	lua_pushinteger(L, 3);
	if (lua_pcall(L, 4, 1, 0) != 0)
		return fail("food reserve query failed");
	const int refreshed_food = absolute_index(L, -1);
	lua_pushcfunction(L, l_native_village_auto_food_processing_steps);
	lua_pushvalue(L, village);
	lua_pushvalue(L, refreshed_food);
	lua_pushvalue(L, counts);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 4, 2, 0) != 0)
		return fail("native food processing decision failed");
	if (!lua_istable(L, -2)) {
		const char *error = lua_tostring(L, -1);
		if (error)
			return fail(std::string(error).c_str());
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "no eligible food processing");
		return 2;
	}
	const int steps = absolute_index(L, -2);
	const lua_Integer step_count = static_cast<lua_Integer>(lua_objlen(L, steps));
	for (lua_Integer i = 1; i <= step_count; ++i) {
		lua_rawgeti(L, steps, i);
		const int step = absolute_index(L, -1);
		lua_getfield(L, step, "input");
		const char *input_text = lua_tostring(L, -1);
		const std::string input = input_text ? input_text : "";
		lua_pop(L, 1);
		lua_getfield(L, step, "output");
		const char *output_text = lua_tostring(L, -1);
		const std::string output = output_text ? output_text : "";
		lua_pop(L, 1);
		lua_getfield(L, step, "count");
		const lua_Integer count = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
		lua_pop(L, 1);
		if (input == "farming:flour") {
			lua_getfield(L, 1, "queue_default_cooking");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, 2);
				if (lua_pcall(L, 1, 1, 0) != 0)
					return fail("default cooking queue failed");
				if (!lua_isnil(L, -1) && lua_toboolean(L, -1))
					return 1;
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		}
		lua_getfield(L, 1, "find_processing_recipe");
		if (!lua_isfunction(L, -1))
			return fail("processing recipe lookup is unavailable");
		lua_pushlstring(L, input.data(), input.size());
		lua_pushlstring(L, output.data(), output.size());
		lua_pushinteger(L, count);
		if (lua_pcall(L, 3, 1, 0) != 0)
			return fail("processing recipe lookup failed");
		if (!lua_isnil(L, -1)) {
			const int recipe = absolute_index(L, -1);
			lua_getfield(L, 1, "queue_processing");
			if (!lua_isfunction(L, -1))
				return fail("processing job queue is unavailable");
			lua_pushvalue(L, 2);
			lua_pushlstring(L, actor.data(), actor.size());
			lua_pushvalue(L, recipe);
			if (lua_pcall(L, 3, 2, 0) != 0)
				return fail("processing job queue failed");
			return 2;
		}
		lua_pop(L, 1);
		lua_pop(L, 1);
	}
	return fail("no eligible food processing");
}

int ModApiFmVillagePlanning::l_native_village_recruit_resident(lua_State *L)
{
	luaL_checkstack(L, 36, "native village resident recruitment stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	if (lua_isnoneornil(L, 3))
		return luaL_error(L, "resident recruitment requires a bed id");
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checknumber(L, 5);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto load_village = [&]() {
		lua_getfield(L, 1, "_load");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, 2);
		return lua_pcall(L, 1, 1, 0) == 0 && lua_istable(L, -1);
	};
	if (!load_village())
		return fail("unknown village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "perimeter_expansion_blocked");
	const bool perimeter_blocked = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (perimeter_blocked)
		return fail("perimeter handoff blocks village recruitment");
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1))
		return fail("village resident records are unavailable");
	const int residents = absolute_index(L, -1);
	lua_Integer resident_count = 0;
	lua_pushnil(L);
	while (lua_next(L, residents) != 0) {
		++resident_count;
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "bed");
			const bool has_bed = lua_istable(L, -1);
			lua_pop(L, 1);
			if (!has_bed) {
				lua_pop(L, 1);
				return fail("existing resident needs a bed");
			}
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "beds");
	if (!lua_istable(L, -1))
		return fail("village bed records are unavailable");
	const int beds = absolute_index(L, -1);
	lua_pushvalue(L, 3);
	lua_gettable(L, beds);
	if (!lua_istable(L, -1))
		return fail("no vacant bed");
	const int bed = absolute_index(L, -1);
	lua_getfield(L, bed, "resident");
	const bool occupied = !lua_isnil(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, bed, "usable");
	const bool usable = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (occupied || !usable)
		return fail("no vacant bed");
	lua_getfield(L, 1, "guest_bed_is_reserved");
	if (!lua_isfunction(L, -1))
		return fail("guest bed reservation query is unavailable");
	lua_pushvalue(L, village);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return fail("guest bed reservation query failed");
	const bool reserved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (reserved)
		return fail("no vacant bed");
	lua_getfield(L, village, "setup_actor");
	const char *actor_text = lua_tostring(L, -1);
	const std::string actor = actor_text ? actor_text : "";
	lua_pop(L, 1);
	lua_getfield(L, 1, "inspect_bed");
	if (!lua_isfunction(L, -1))
		return fail("bed inspection is unavailable");
	lua_pushvalue(L, village);
	lua_pushvalue(L, bed);
	lua_pushlstring(L, actor.data(), actor.size());
	if (lua_pcall(L, 3, 1, 0) != 0)
		return fail("bed inspection failed");
	const bool inspected = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!inspected)
		return fail("no vacant bed");
	lua_getfield(L, village, "population_cap");
	const lua_Integer population_cap = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 4;
	lua_pop(L, 1);
	if (resident_count >= population_cap)
		return fail("no vacant bed");
	lua_getfield(L, 1, "get_food_reserve");
	if (!lua_isfunction(L, -1))
		return fail("food reserve query is unavailable");
	lua_pushvalue(L, 2);
	lua_pushlstring(L, actor.data(), actor.size());
	lua_pushvalue(L, 4);
	lua_pushinteger(L, 3);
	if (lua_pcall(L, 4, 1, 0) != 0 || !lua_istable(L, -1))
		return fail("insufficient healthy reserve");
	const int food = absolute_index(L, -1);
	lua_getfield(L, food, "reliable");
	const bool reliable = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, food, "meals");
	const double food_meals = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : -1.0;
	lua_pop(L, 1);
	lua_getfield(L, village, "food_checked_at");
	const double checked_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, village, "food");
	double healthy_checks = 0.0;
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "healthy_checks");
		if (lua_isnumber(L, -1))
			healthy_checks = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_getfield(L, village, "last_recruit");
	const bool has_last_recruit = !lua_isnil(L, -1);
	const double last_recruit = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	const double now = lua_tonumber(L, 5);
	if (!reliable || !std::isfinite(food_meals) ||
			food_meals < static_cast<double>(resident_count + 1) * 3.0 ||
			!std::isfinite(checked_at) || checked_at + 120.0 < now ||
			!std::isfinite(healthy_checks) || healthy_checks < 3.0 ||
			(has_last_recruit &&
					(!std::isfinite(last_recruit) || last_recruit + 600.0 > now)))
		return fail("insufficient healthy reserve");
	lua_getfield(L, village, "next_resident");
	const double sequence_value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1.0;
	lua_pop(L, 1);
	if (!std::isfinite(sequence_value) || std::floor(sequence_value) != sequence_value ||
			sequence_value < 1.0 || sequence_value > 2147483647.0 || !std::isfinite(now))
		return fail("resident limit reached");
	const lua_Integer sequence = static_cast<lua_Integer>(sequence_value);
	const std::string resident_id = "arrival_" + std::to_string(sequence);
	lua_pushlstring(L, resident_id.data(), resident_id.size());
	lua_gettable(L, residents);
	const bool resident_id_exists = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (resident_id_exists)
		return fail("resident ID already exists");
	lua_getfield(L, village, "entrance");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, village, "meeting");
	}
	if (!lua_istable(L, -1))
		return fail("no safe public entrance position");
	const int entrance = absolute_index(L, -1);
	lua_getfield(L, 1, "find_standing");
	if (!lua_isfunction(L, -1))
		return fail("no safe public entrance position");
	lua_pushvalue(L, entrance);
	lua_pushlstring(L, actor.data(), actor.size());
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
		return fail("no safe public entrance position");
	const int standing = absolute_index(L, -1);
	lua_getfield(L, standing, "x");
	const double x = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, standing, "y");
	const double y = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, standing, "z");
	const double z = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
		return fail("no safe public entrance position");
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y + 0.9);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
	const int spawn = absolute_index(L, -1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_select_resident_role");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("resident role selection is unavailable");
	lua_pushvalue(L, village);
	lua_pushinteger(L, resident_count + 1);
	lua_pushvalue(L, food);
	if (lua_pcall(L, 3, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
		return fail("resident role selection failed");
	const char *role_text = lua_tostring(L, -1);
	const std::string role = role_text ? role_text : "";
	lua_pop(L, 1);
	if (role.empty())
		return fail("resident role selection failed");
	lua_getfield(L, bed, "pos");
	if (!lua_istable(L, -1))
		return fail("no vacant bed");
	const int bed_position = absolute_index(L, -1);
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, bed_position);
	lua_setfield(L, -2, "bed");
	lua_pushlstring(L, role.data(), role.size());
	lua_setfield(L, -2, "role");
	const int resident = absolute_index(L, -1);
	lua_pushlstring(L, resident_id.data(), resident_id.size());
	lua_pushvalue(L, resident);
	lua_settable(L, residents);
	lua_pushlstring(L, resident_id.data(), resident_id.size());
	lua_setfield(L, bed, "resident");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_set_village_fields");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("village storage unavailable");
	lua_pushvalue(L, 2);
	lua_createtable(L, 0, 4);
	lua_pushinteger(L, sequence + 1);
	lua_setfield(L, -2, "next_resident");
	lua_pushnumber(L, now);
	lua_setfield(L, -2, "last_recruit");
	lua_pushvalue(L, beds);
	lua_setfield(L, -2, "beds");
	lua_pushvalue(L, residents);
	lua_setfield(L, -2, "residents");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1))
		return fail("village storage unavailable");
	lua_pop(L, 1);
	lua_getfield(L, 1, "spawn_resident");
	if (!lua_isfunction(L, -1))
		return fail("resident registered; spawn deferred");
	lua_pushvalue(L, 2);
	lua_pushlstring(L, resident_id.data(), resident_id.size());
	lua_pushvalue(L, spawn);
	if (lua_pcall(L, 3, 2, 0) != 0 || lua_isnil(L, -2)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "resident registered; spawn deferred");
		return 2;
	}
	lua_pop(L, 1);
	lua_pushlstring(L, resident_id.data(), resident_id.size());
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_growth_resident_maintenance(lua_State *L)
{
	luaL_checkstack(L, 24, "native village resident maintenance stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checknumber(L, 4);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto load_village = [&]() {
		lua_getfield(L, 1, "_load");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, 2);
		return lua_pcall(L, 1, 1, 0) == 0 && lua_istable(L, -1);
	};
	if (!load_village())
		return fail("unknown village");
	int village = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1))
		return fail("village resident records are unavailable");
	const int residents = absolute_index(L, -1);
	std::vector<std::pair<std::string, bool>> pending;
	lua_pushnil(L);
	while (lua_next(L, residents) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
			const char *id_text = lua_tostring(L, -2);
			const std::string resident_id = id_text ? id_text : "";
			const int resident = absolute_index(L, -1);
			lua_getfield(L, resident, "spawned");
			const bool spawned = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			bool rejected = false;
			if (spawned) {
				lua_getfield(L, 1, "resident_spawn_rejected");
				if (!lua_isfunction(L, -1))
					return fail("resident spawn rejection query is unavailable");
				lua_pushvalue(L, 2);
				lua_pushlstring(L, resident_id.data(), resident_id.size());
				lua_pushvalue(L, resident);
				if (lua_pcall(L, 3, 1, 0) != 0)
					return fail("resident spawn rejection query failed");
				rejected = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
			if (!spawned || rejected) {
				lua_getfield(L, 1, "get_active_resident");
				if (!lua_isfunction(L, -1))
					return fail("active resident query is unavailable");
				lua_pushvalue(L, 2);
				lua_pushlstring(L, resident_id.data(), resident_id.size());
				if (lua_pcall(L, 2, 1, 0) != 0)
					return fail("active resident query failed");
				const bool active = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!active)
					pending.emplace_back(resident_id, rejected);
			}
		}
		lua_pop(L, 1);
	}
	if (!pending.empty()) {
		std::sort(
				pending.begin(), pending.end(), [](const auto &left, const auto &right) {
					return left.first < right.first;
				});
		const std::string resident_id = pending.front().first;
		bool rejected = pending.front().second;
		lua_pushlstring(L, resident_id.data(), resident_id.size());
		lua_gettable(L, residents);
		const int resident = absolute_index(L, -1);
		lua_getfield(L, 1, "resident_spawn_rejected");
		if (!lua_isfunction(L, -1))
			return fail("resident spawn rejection query is unavailable");
		lua_pushvalue(L, 2);
		lua_pushlstring(L, resident_id.data(), resident_id.size());
		lua_pushvalue(L, resident);
		if (lua_pcall(L, 3, 1, 0) != 0)
			return fail("resident spawn rejection query failed");
		rejected = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_pop(L, 1);
		lua_getfield(L, village, "entrance");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_getfield(L, village, "meeting");
		}
		if (lua_istable(L, -1)) {
			const int entrance = absolute_index(L, -1);
			lua_getfield(L, 1, "find_standing");
			if (lua_isfunction(L, -1)) {
				lua_getfield(L, village, "setup_actor");
				const char *actor_text = lua_tostring(L, -1);
				const std::string actor = actor_text ? actor_text : "";
				lua_pop(L, 1);
				lua_pushvalue(L, entrance);
				lua_pushlstring(L, actor.data(), actor.size());
				if (lua_pcall(L, 2, 1, 0) == 0 && lua_istable(L, -1)) {
					const int standing = absolute_index(L, -1);
					lua_getfield(L, standing, "x");
					const double x = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
					lua_pop(L, 1);
					lua_getfield(L, standing, "y");
					const double y = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
					lua_pop(L, 1);
					lua_getfield(L, standing, "z");
					const double z = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
					lua_pop(L, 1);
					if (std::isfinite(x) && std::isfinite(y) && std::isfinite(z)) {
						lua_createtable(L, 0, 3);
						lua_pushnumber(L, x);
						lua_setfield(L, -2, "x");
						lua_pushnumber(L, y + 0.9);
						lua_setfield(L, -2, "y");
						lua_pushnumber(L, z);
						lua_setfield(L, -2, "z");
						const int spawn = absolute_index(L, -1);
						lua_getfield(L, 1,
								rejected ? "retry_rejected_resident" : "spawn_resident");
						if (!lua_isfunction(L, -1))
							return fail("resident spawn operation is unavailable");
						lua_pushvalue(L, 2);
						lua_pushlstring(L, resident_id.data(), resident_id.size());
						lua_pushvalue(L, spawn);
						if (lua_pcall(L, 3, 1, 0) != 0)
							return fail("resident spawn operation failed");
						lua_pop(L, 1);
					}
				} else if (lua_gettop(L) > base && lua_isnil(L, -1)) {
					lua_pop(L, 1);
				}
			} else {
				lua_pop(L, 1);
			}
		}
	}
	if (!load_village())
		return fail("could not reload village state");
	village = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (lua_istable(L, -1)) {
		const int current_residents = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, current_residents) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING) {
				const char *resident_text = lua_tostring(L, -2);
				const std::string resident_id = resident_text ? resident_text : "";
				lua_getfield(L, 1, "consume_household_food");
				if (!lua_isfunction(L, -1))
					return fail("household food consumer is unavailable");
				lua_pushvalue(L, 2);
				lua_pushlstring(L, resident_id.data(), resident_id.size());
				if (lua_pcall(L, 2, 1, 0) != 0)
					return fail("household food consumption failed");
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	if (!load_village())
		return fail("could not reload village state");
	village = absolute_index(L, -1);
	lua_getfield(L, village, "setup_actor");
	const char *actor_text = lua_tostring(L, -1);
	const std::string actor = actor_text ? actor_text : "";
	lua_pop(L, 1);
	lua_getfield(L, 1, "get_food_reserve");
	if (!lua_isfunction(L, -1))
		return fail("food reserve query is unavailable");
	lua_pushvalue(L, 2);
	lua_pushlstring(L, actor.data(), actor.size());
	lua_pushvalue(L, 3);
	lua_pushinteger(L, 3);
	if (lua_pcall(L, 4, 1, 0) != 0)
		return fail("food reserve query failed");
	const int food = absolute_index(L, -1);
	if (lua_istable(L, food)) {
		lua_getfield(L, village, "food_checked_at");
		const double checked_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		const double now = lua_tonumber(L, 4);
		if (std::isfinite(now) && std::isfinite(checked_at) && checked_at + 60.0 <= now) {
			lua_Integer resident_count = 0;
			lua_getfield(L, village, "residents");
			if (lua_istable(L, -1)) {
				const int current_residents = absolute_index(L, -1);
				lua_pushnil(L);
				while (lua_next(L, current_residents) != 0) {
					++resident_count;
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
			lua_getfield(L, food, "reliable");
			const bool reliable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, food, "meals");
			const double meals = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			lua_getfield(L, village, "food");
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				lua_newtable(L);
			}
			const int food_state = absolute_index(L, -1);
			lua_getfield(L, food_state, "healthy_checks");
			const double previous_checks =
					lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			const bool healthy = reliable && std::isfinite(meals) &&
								 meals > static_cast<double>(resident_count + 1) * 3.0;
			lua_pushnumber(L, healthy ? previous_checks + 1.0 : 0.0);
			lua_setfield(L, food_state, "healthy_checks");
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_village_store_set_village_fields");
			lua_remove(L, -2);
			if (!lua_isfunction(L, -1))
				return fail("village storage unavailable");
			lua_pushvalue(L, 2);
			lua_createtable(L, 0, 2);
			lua_pushvalue(L, food_state);
			lua_setfield(L, -2, "food");
			lua_pushnumber(L, now);
			lua_setfield(L, -2, "food_checked_at");
			if (lua_pcall(L, 2, 1, 0) != 0)
				return fail("could not save village food reserve state");
			lua_pop(L, 1);
			lua_getfield(L, 1, "observe_food_reserve");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, 2);
				lua_pushvalue(L, food);
				lua_pushnumber(L, now);
				if (lua_pcall(L, 3, 1, 0) != 0)
					return fail("food reserve observation failed");
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		}
	}
	if (!load_village())
		return fail("could not reload village state");
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_growth_recruit_candidate(lua_State *L)
{
	luaL_checkstack(L, 20, "native village growth recruitment selection stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checknumber(L, 3);
	const int base = lua_gettop(L);
	auto fail = [&](const std::string &message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	const double now = lua_tonumber(L, 3);
	if (!std::isfinite(now))
		return fail("invalid village growth time");
	lua_getfield(L, 2, "residents");
	if (!lua_istable(L, -1))
		return fail("village resident records are unavailable");
	const int residents = absolute_index(L, -1);
	lua_Integer resident_count = 0;
	lua_pushnil(L);
	while (lua_next(L, residents) != 0) {
		++resident_count;
		lua_pop(L, 1);
	}
	lua_getfield(L, 2, "population_cap");
	const lua_Integer population_cap = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 4;
	lua_pop(L, 1);
	if (resident_count >= population_cap)
		return fail("population cap reached (" + std::to_string(resident_count) + "/" +
					std::to_string(population_cap) + ")");
	lua_getfield(L, 2, "food");
	double healthy_checks = 0.0;
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "healthy_checks");
		if (lua_isnumber(L, -1))
			healthy_checks = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	if (!std::isfinite(healthy_checks) || healthy_checks < 3.0)
		return fail("food reserve needs 3 healthy checks (" +
					std::to_string(std::isfinite(healthy_checks)
										   ? static_cast<lua_Integer>(healthy_checks)
										   : 0) +
					"/3)");
	lua_getfield(L, 2, "last_recruit");
	const double last_recruit = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (last_recruit + 600.0 > now)
		return fail("recruit cooldown active");
	lua_getfield(L, 2, "beds");
	if (!lua_istable(L, -1))
		return fail("no vacant usable bed");
	const int beds = absolute_index(L, -1);
	std::vector<std::string> bed_ids;
	lua_pushnil(L);
	while (lua_next(L, beds) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING) {
			const char *id = lua_tostring(L, -2);
			if (id)
				bed_ids.emplace_back(id);
		}
		lua_pop(L, 1);
	}
	std::sort(bed_ids.begin(), bed_ids.end());
	lua_getfield(L, 2, "setup_actor");
	const char *actor_text = lua_tostring(L, -1);
	const std::string actor = actor_text ? actor_text : "";
	lua_pop(L, 1);
	for (const std::string &bed_id : bed_ids) {
		lua_pushlstring(L, bed_id.data(), bed_id.size());
		lua_gettable(L, beds);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int bed = absolute_index(L, -1);
		lua_getfield(L, bed, "resident");
		const bool occupied = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (occupied) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, 1, "guest_bed_is_reserved");
		if (!lua_isfunction(L, -1))
			return fail("guest bed reservation query is unavailable");
		lua_pushvalue(L, 2);
		lua_pushlstring(L, bed_id.data(), bed_id.size());
		if (lua_pcall(L, 2, 1, 0) != 0)
			return fail("guest bed reservation query failed");
		const bool reserved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (reserved) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, 1, "inspect_bed");
		if (!lua_isfunction(L, -1))
			return fail("bed inspection is unavailable");
		lua_pushvalue(L, 2);
		lua_pushvalue(L, bed);
		lua_pushlstring(L, actor.data(), actor.size());
		if (lua_pcall(L, 3, 1, 0) != 0)
			return fail("bed inspection failed");
		const bool inspected = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_pop(L, 1);
		if (inspected) {
			lua_settop(L, base);
			lua_pushlstring(L, bed_id.data(), bed_id.size());
			return 1;
		}
	}
	return fail("no vacant usable bed");
}

int ModApiFmVillagePlanning::l_native_village_tick_growth(lua_State *L)
{
	luaL_checkstack(L, 12, "native village growth tick stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checknumber(L, 4);
	const int base = lua_gettop(L);
	auto fail = [&](const std::string &message) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	auto call_api = [&](const char *name, int argument_count, int result_count) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, name);
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1))
			return false;
		lua_insert(L, -argument_count - 1);
		return lua_pcall(L, argument_count, result_count, 0) == 0;
	};

	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	if (!call_api("native_village_growth_resident_maintenance", 4, 2))
		return fail("village growth maintenance failed");
	if (lua_isnil(L, -2)) {
		const char *message = lua_tostring(L, -1);
		return fail(message ? message : "unknown village");
	}
	const int village = absolute_index(L, -2);
	lua_pop(L, 1);

	lua_pushvalue(L, 1);
	lua_pushvalue(L, village);
	lua_pushvalue(L, 4);
	if (!call_api("native_village_growth_recruit_candidate", 3, 2))
		return fail("village growth recruitment check failed");
	if (lua_isnil(L, -2)) {
		const char *message = lua_tostring(L, -1);
		return fail(message ? message : "no recruitment candidate");
	}
	const int bed_id = absolute_index(L, -2);
	lua_pop(L, 1);

	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, bed_id);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	if (!call_api("native_village_recruit_resident", 5, 2))
		return fail("resident recruitment failed");
	if (lua_isnil(L, -2)) {
		const char *message = lua_tostring(L, -1);
		return fail(message ? message : "recruitment failed");
	}
	const int resident_id = absolute_index(L, -2);
	lua_pop(L, 1);
	lua_pushvalue(L, resident_id);
	lua_pushliteral(L, "recruited resident");
	return 2;
}
