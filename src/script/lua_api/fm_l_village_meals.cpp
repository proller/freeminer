// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_needs_common.h"

int ModApiFmVillagePlanning::l_native_village_find_survival_meal(lua_State *L)
{
	luaL_checkstack(L, 24, "native survival meal selection stack");
	if (!lua_istable(L, 1) || !lua_isstring(L, 2) || !lua_isuserdata(L, 3))
		return luaL_error(L, "invalid native survival meal selection arguments");
	const int village = 1;
	const int resident_id = 2;
	const int object = 3;
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, resident_id);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool transferring = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, resident, "survival_meal");
	const bool pending = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (transferring || pending) {
		lua_pushnil(L);
		return 1;
	}
	bool job_owned = false;
	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = absolute_index(L, -1);
		const std::size_t count = lua_objlen(L, jobs);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, jobs, static_cast<int>(index));
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "resident");
				const bool match = lua_isstring(L, -1) && lua_isstring(L, resident_id) &&
								   std::string_view(lua_tostring(L, -1)) ==
										   lua_tostring(L, resident_id);
				lua_pop(L, 1);
				lua_pop(L, 1);
				if (match) {
					job_owned = true;
					break;
				}
			} else {
				lua_pop(L, 1);
			}
		}
	}
	lua_pop(L, 1);
	auto candidate = [&](const char *source, int index, int value) -> bool {
		value = absolute_index(L, value);
		lua_getglobal(L, "ItemStack");
		if (!lua_isfunction(L, -1))
			luaL_error(L, "ItemStack constructor is unavailable");
		lua_pushvalue(L, value);
		lua_call(L, 1, 1);
		const int stack = absolute_index(L, -1);
		lua_getfield(L, stack, "is_empty");
		lua_pushvalue(L, stack);
		lua_call(L, 1, 1);
		const bool empty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (empty) {
			lua_pop(L, 1);
			return false;
		}
		lua_getfield(L, stack, "get_count");
		lua_pushvalue(L, stack);
		lua_call(L, 1, 1);
		const bool has_count = lua_tointeger(L, -1) > 0;
		lua_pop(L, 1);
		if (!has_count) {
			lua_pop(L, 1);
			return false;
		}
		lua_getglobal(L, "ItemStack");
		lua_pushvalue(L, stack);
		lua_call(L, 1, 1);
		const int meal = absolute_index(L, -1);
		lua_getfield(L, meal, "set_count");
		lua_pushvalue(L, meal);
		lua_pushinteger(L, 1);
		lua_call(L, 2, 0);
		if (!call_core(L, "can_feed_native_mob", {object, meal}, 1)) {
			lua_error(L);
			return false;
		}
		const bool viable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		if (!viable) {
			lua_pop(L, 1);
			return false;
		}
		lua_newtable(L);
		lua_pushstring(L, source);
		lua_setfield(L, -2, "source");
		lua_pushinteger(L, index);
		lua_setfield(L, -2, "index");
		lua_getfield(L, stack, "to_string");
		lua_pushvalue(L, stack);
		lua_call(L, 1, 1);
		lua_setfield(L, -2, "before");
		lua_remove(L, stack);
		return true;
	};
	if (!job_owned) {
		lua_getfield(L, resident, "carried");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "");
		}
		const int carried = absolute_index(L, -1);
		if (candidate("carried", 0, carried))
			return 1;
		lua_pop(L, 1);
	}
	lua_getfield(L, resident, "inventory");
	const int inventory = absolute_index(L, -1);
	lua_getglobal(L, "freeminer_villagers");
	lua_getfield(L, -1, "resident_inventory_size");
	const int slots = lua_isnumber(L, -1) ? static_cast<int>(lua_tointeger(L, -1)) : 8;
	lua_pop(L, 2);
	for (int index = 1; index <= std::max(0, slots); ++index) {
		lua_pushnil(L);
		if (lua_istable(L, inventory)) {
			lua_pop(L, 1);
			lua_rawgeti(L, inventory, index);
		}
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "");
		}
		const int value = absolute_index(L, -1);
		if (candidate("inventory", index, value))
			return 1;
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_finish_survival_meal(lua_State *L)
{
	luaL_checkstack(L, 20, "native survival meal finish stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isnumber(L, 4))
		return luaL_error(L, "invalid native survival meal finish arguments");
	const int village = 1;
	const int resident = 2;
	const int journal = 3;
	lua_getfield(L, journal, "meal_counted");
	const bool meal_counted = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!meal_counted) {
		lua_getfield(L, village, "food");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushinteger(L, 0);
			lua_setfield(L, -2, "meals");
			lua_pushinteger(L, 0);
			lua_setfield(L, -2, "healthy_checks");
			lua_pushvalue(L, -1);
			lua_setfield(L, village, "food");
		}
		const int food = absolute_index(L, -1);
		lua_getfield(L, food, "meals");
		const lua_Number meals = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_pushnumber(L, meals + 1.0);
		lua_setfield(L, food, "meals");
		lua_pushboolean(L, true);
		lua_setfield(L, journal, "meal_counted");
		lua_getfield(L, journal, "meal_time");
		const lua_Number meal_time =
				lua_isnumber(L, -1) ? lua_tonumber(L, -1) : lua_tonumber(L, 4);
		lua_pop(L, 1);
		lua_pushnumber(L, meal_time + 1200.0);
		lua_setfield(L, resident, "next_meal");
	}
	lua_pushnil(L);
	lua_setfield(L, resident, "survival_meal");
	lua_getfield(L, village, "id");
	const int village_id = absolute_index(L, -1);
	lua_newtable(L);
	const int fields = absolute_index(L, -1);
	lua_getfield(L, village, "food");
	lua_setfield(L, fields, "food");
	lua_getfield(L, village, "residents");
	lua_setfield(L, fields, "residents");
	if (!call_core(L, "native_village_store_set_village_fields", {village_id, fields}, 1))
		return lua_error(L);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_pushnil(L);
		lua_pushliteral(L, "could not save resident meal count");
		return 2;
	}
	lua_pushliteral(L, "committed");
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_recover_survival_meal(lua_State *L)
{
	luaL_checkstack(L, 48, "native survival meal recovery stack");
	if (!lua_istable(L, 1) || !lua_isstring(L, 2) || !lua_isstring(L, 3) ||
			!lua_isnumber(L, 4))
		return luaL_error(L, "invalid native survival meal recovery arguments");
	const int api = 1;
	const int village_id = 2;
	const int resident_id = 3;
	const int now = 4;
	auto fail = [&](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	lua_newtable(L);
	const int village_fields = absolute_index(L, -1);
	for (const char *field : {"food", "id", "residents"}) {
		lua_pushstring(L, field);
		lua_rawseti(
				L, village_fields, static_cast<int>(lua_objlen(L, village_fields) + 1));
	}
	const bool has_native_view =
			call_core(L, "native_village_store_fields", {village_id, village_fields}, 1);
	if (has_native_view && lua_istable(L, -1)) {
		lua_remove(L, village_fields);
	} else {
		if (has_native_view)
			lua_pop(L, 1);
		if (!call_api(L, api, "_load", {village_id}, 1) || !lua_istable(L, -1))
			return fail("native survival village lookup is unavailable");
		lua_remove(L, village_fields);
	}
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1))
		return fail("resident data is unavailable");
	lua_pushvalue(L, resident_id);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1))
		return fail("resident data is unavailable");
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "survival_meal");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "none");
		return 1;
	}
	if (!lua_istable(L, -1))
		return fail("invalid resident meal journal");
	const int journal = absolute_index(L, -1);
	lua_getfield(L, journal, "id");
	const bool id_valid = lua_isnumber(L, -1);
	lua_pop(L, 1);
	for (const char *field : {"before", "after", "guid"}) {
		lua_getfield(L, journal, field);
		const bool valid = lua_type(L, -1) == LUA_TSTRING;
		lua_pop(L, 1);
		if (!valid)
			return fail("invalid resident meal journal");
	}
	lua_getfield(L, journal, "source");
	const bool carried = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "carried";
	const bool inventory_source = lua_type(L, -1) == LUA_TSTRING &&
								  std::string_view(lua_tostring(L, -1)) == "inventory";
	lua_pop(L, 1);
	lua_getfield(L, journal, "index");
	const bool index_valid = lua_isnumber(L, -1);
	lua_pop(L, 1);
	if (!id_valid || (!carried && !inventory_source) || !index_valid)
		return fail("invalid resident meal journal");
	if (!call_api(L, api, "get_active_resident", {village_id, resident_id}, 1) ||
			!lua_isuserdata(L, -1))
		return fail("resident meal owner is unavailable");
	const int object = absolute_index(L, -1);
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "get_native_mob_summary");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, core, "get_native_mob_info");
	}
	if (!lua_isfunction(L, -1))
		return fail("resident meal owner is unavailable");
	lua_pushvalue(L, object);
	lua_createtable(L, 3, 0);
	for (int index = 1; index <= 3; ++index) {
		lua_pushstring(L, index == 1 ? "guid" : index == 2 ? "hunger" : "name");
		lua_rawseti(L, -2, index);
	}
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const int info = absolute_index(L, -1);
	if (!lua_istable(L, info))
		return fail("resident meal owner is unavailable");
	lua_getfield(L, info, "guid");
	lua_getfield(L, journal, "guid");
	const bool guid_matches =
			lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -2)) == lua_tostring(L, -1);
	lua_pop(L, 2);
	lua_getfield(L, info, "hunger");
	const bool has_hunger = lua_isnumber(L, -1);
	const double hunger = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!guid_matches || !has_hunger)
		return fail("resident meal owner is unavailable");
	lua_getfield(L, journal, "before");
	const int before = absolute_index(L, -1);
	lua_getfield(L, journal, "after");
	const int after = absolute_index(L, -1);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return fail("ItemStack constructor is unavailable");
	lua_pushvalue(L, before);
	lua_call(L, 1, 1);
	const int before_stack = absolute_index(L, -1);
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, after);
	lua_call(L, 1, 1);
	const int after_stack = absolute_index(L, -1);
	lua_getfield(L, before_stack, "get_count");
	lua_pushvalue(L, before_stack);
	lua_call(L, 1, 1);
	const lua_Integer before_count = lua_tointeger(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, after_stack, "get_count");
	lua_pushvalue(L, after_stack);
	lua_call(L, 1, 1);
	const lua_Integer after_count = lua_tointeger(L, -1);
	lua_pop(L, 1);
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, before);
	lua_call(L, 1, 1);
	const int expected_after = absolute_index(L, -1);
	lua_getfield(L, expected_after, "take_item");
	lua_pushvalue(L, expected_after);
	lua_pushinteger(L, 1);
	lua_call(L, 2, 1);
	lua_pop(L, 1);
	lua_getfield(L, expected_after, "to_string");
	lua_pushvalue(L, expected_after);
	lua_call(L, 1, 1);
	lua_getfield(L, journal, "after");
	const bool transition_valid =
			before_count == after_count + 1 && lua_type(L, -2) == LUA_TSTRING &&
			lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -2)) == lua_tostring(L, -1);
	lua_pop(L, 2);
	if (!transition_valid)
		return fail("resident meal stack transition is invalid");
	int current = LUA_NOREF;
	if (carried) {
		lua_getfield(L, resident, "carried");
	} else {
		lua_getfield(L, resident, "inventory");
		if (lua_istable(L, -1)) {
			lua_getfield(L, journal, "index");
			lua_gettable(L, -2);
			lua_remove(L, -2);
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	}
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	current = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_rawgeti(L, LUA_REGISTRYINDEX, current);
	lua_getfield(L, journal, "before");
	const bool current_before =
			lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -2)) == lua_tostring(L, -1);
	lua_pop(L, 2);
	lua_rawgeti(L, LUA_REGISTRYINDEX, current);
	lua_getfield(L, journal, "after");
	const bool current_after =
			lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -2)) == lua_tostring(L, -1);
	lua_pop(L, 2);
	lua_getfield(L, journal, "phase");
	const bool prepared = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "prepared";
	lua_pop(L, 1);
	auto hunger_matches = [&](const char *field) {
		lua_getfield(L, journal, field);
		const bool matches =
				lua_isnumber(L, -1) && std::abs(hunger - lua_tonumber(L, -1)) <= 0.25;
		lua_pop(L, 1);
		return matches;
	};
	if (current_before && prepared && hunger_matches("hunger_before")) {
		luaL_unref(L, LUA_REGISTRYINDEX, current);
		lua_newtable(L);
		lua_pushliteral(L, "survival_meal");
		lua_rawseti(L, -2, 1);
		if (!call_core(L, "native_village_store_clear_resident_fields",
					{village_id, resident_id, absolute_index(L, -1)}, 1))
			return lua_error(L);
		const bool cleared = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!cleared)
			return fail("could not abort resident meal");
		lua_pushliteral(L, "aborted");
		return 1;
	}
	if (!current_before && !current_after) {
		luaL_unref(L, LUA_REGISTRYINDEX, current);
		return fail("resident meal stack changed");
	}
	if (current_before) {
		if (!hunger_matches("hunger_after")) {
			luaL_unref(L, LUA_REGISTRYINDEX, current);
			return fail("resident meal has an ambiguous split state");
		}
		lua_getfield(L, journal, "after");
		if (carried) {
			lua_pushvalue(L, -1);
			lua_setfield(L, resident, "carried");
		} else {
			lua_getfield(L, resident, "inventory");
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				lua_newtable(L);
				lua_pushvalue(L, -1);
				lua_setfield(L, resident, "inventory");
			}
			const int inventory = absolute_index(L, -1);
			lua_getfield(L, journal, "index");
			lua_pushvalue(L, -3);
			lua_settable(L, inventory);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		lua_pushliteral(L, "inventory_committed");
		lua_setfield(L, journal, "phase");
		lua_newtable(L);
		const int saved_fields = absolute_index(L, -1);
		lua_pushvalue(L, journal);
		lua_setfield(L, saved_fields, "survival_meal");
		if (carried) {
			lua_getfield(L, resident, "carried");
			lua_setfield(L, saved_fields, "carried");
		} else {
			lua_getfield(L, resident, "inventory");
			lua_setfield(L, saved_fields, "inventory");
		}
		if (!call_core(L, "native_village_store_set_resident_fields",
					{village_id, resident_id, saved_fields}, 1))
			return lua_error(L);
		const bool recovered = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!recovered) {
			luaL_unref(L, LUA_REGISTRYINDEX, current);
			return fail("could not recover resident meal stack");
		}
	}
	luaL_unref(L, LUA_REGISTRYINDEX, current);
	lua_getfield(L, journal, "receipt");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushvalue(L, village_id);
		const char *village_text = lua_tostring(L, -1);
		lua_pushvalue(L, resident_id);
		const char *resident_text = lua_tostring(L, -1);
		lua_getfield(L, journal, "id");
		const long long id = static_cast<long long>(lua_tonumber(L, -1));
		lua_pop(L, 1);
		std::string receipt =
				"fm_village_meal:" + std::string(village_text ? village_text : "") + ":" +
				std::string(resident_text ? resident_text : "") + ":" +
				std::to_string(id);
		lua_pop(L, 2);
		lua_pushlstring(L, receipt.data(), receipt.size());
		if (receipt.size() > 128) {
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "sha256");
			lua_remove(L, -2);
			if (!lua_isfunction(L, -1)) {
				lua_pop(L, 2);
				return fail("resident meal receipt is unavailable or too long");
			}
			lua_pushvalue(L, -2);
			if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
				lua_pop(L, 2);
				return fail("resident meal receipt is unavailable or too long");
			}
			lua_remove(L, -2);
			lua_pushliteral(L, "fmvm1:");
			lua_insert(L, -2);
			lua_concat(L, 2);
		}
	}
	const int receipt = absolute_index(L, -1);
	if (lua_objlen(L, receipt) > 128)
		return fail("resident meal receipt is unavailable or too long");
	lua_getglobal(L, "ItemStack");
	lua_getfield(L, journal, "before");
	lua_call(L, 1, 1);
	const int meal = absolute_index(L, -1);
	lua_getfield(L, meal, "set_count");
	lua_pushvalue(L, meal);
	lua_pushinteger(L, 1);
	lua_call(L, 2, 0);
	if (!call_core(L, "feed_native_mob_once", {object, meal, receipt}, 1))
		return fail("native one-shot meal API is unavailable");
	const bool fed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!fed)
		return fail("could not commit resident meal");
	lua_pushliteral(L, "mob_committed");
	lua_setfield(L, journal, "phase");
	lua_newtable(L);
	lua_pushvalue(L, journal);
	lua_setfield(L, -2, "survival_meal");
	if (!call_core(L, "native_village_store_set_resident_fields",
				{village_id, resident_id, absolute_index(L, -1)}, 1))
		return lua_error(L);
	const bool saved_phase = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved_phase)
		return fail("could not save resident meal phase");
	if (!call_core(L, "native_village_finish_survival_meal",
				{village, resident, journal, now}, 2))
		return lua_error(L);
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_consume_survival_meal(lua_State *L)
{
	luaL_checkstack(L, 48, "native survival meal consume stack");
	if (!lua_istable(L, 1) || !lua_isstring(L, 2) || !lua_isstring(L, 3) ||
			!lua_isnumber(L, 4))
		return luaL_error(L, "invalid native survival meal consume arguments");
	const int api = 1;
	const int village_id = 2;
	const int resident_id = 3;
	const int now = 4;
	auto finish = [&](bool value) {
		lua_pushboolean(L, value);
		return 1;
	};
	auto push_fields = [&](std::initializer_list<const char *> names) {
		lua_createtable(L, static_cast<int>(names.size()), 0);
		const int fields = absolute_index(L, -1);
		int index = 1;
		for (const char *name : names) {
			lua_pushstring(L, name);
			lua_rawseti(L, fields, index++);
		}
		return fields;
	};
	const int requested_fields =
			push_fields({"food", "id", "jobs", "next_transfer", "residents"});
	const bool has_native_view = call_core(
			L, "native_village_store_fields", {village_id, requested_fields}, 1);
	if (has_native_view && lua_istable(L, -1)) {
		lua_remove(L, requested_fields);
	} else {
		if (has_native_view)
			lua_pop(L, 1);
		if (!call_api(L, api, "_load", {village_id}, 1) || !lua_istable(L, -1))
			return finish(false);
		lua_remove(L, requested_fields);
	}
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1))
		return finish(false);
	lua_pushvalue(L, resident_id);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1))
		return finish(false);
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool transferring = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (transferring)
		return finish(false);
	lua_getfield(L, resident, "survival_meal");
	const bool has_journal = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_journal) {
		if (!call_core(L, "native_village_recover_survival_meal",
					{api, village_id, resident_id, now}, 2))
			return lua_error(L);
		const bool committed = lua_type(L, -2) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -2)) == "committed";
		return finish(committed);
	}
	if (!call_api(L, api, "get_active_resident", {village_id, resident_id}, 1) ||
			!lua_isuserdata(L, -1))
		return finish(false);
	const int object = absolute_index(L, -1);
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "get_native_mob_summary");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, core, "get_native_mob_info");
	}
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, object);
	lua_createtable(L, 3, 0);
	for (int index = 1; index <= 3; ++index) {
		lua_pushstring(L, index == 1 ? "name" : index == 2 ? "guid" : "hunger");
		lua_rawseti(L, -2, index);
	}
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const int info = absolute_index(L, -1);
	if (!lua_istable(L, info))
		return finish(false);
	lua_getfield(L, info, "name");
	const bool villager =
			lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -1)) == "freeminer_villagers:villager";
	lua_pop(L, 1);
	lua_getfield(L, info, "guid");
	const bool has_guid = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	lua_getfield(L, info, "hunger");
	const bool has_hunger = lua_isnumber(L, -1);
	const double hunger = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!villager || !has_guid || !has_hunger)
		return finish(false);
	const int selected_args[] = {village, resident_id, object};
	if (!call_core(L, "native_village_find_survival_meal",
				{selected_args[0], selected_args[1], selected_args[2]}, 1) ||
			!lua_istable(L, -1))
		return finish(false);
	const int selected = absolute_index(L, -1);
	lua_getfield(L, selected, "source");
	const bool carried = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "carried";
	const bool from_inventory = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "inventory";
	lua_pop(L, 1);
	if (!carried && !from_inventory)
		return finish(false);
	lua_getfield(L, selected, "index");
	const bool has_index = lua_isnumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, selected, "before");
	if (!has_index || lua_type(L, -1) != LUA_TSTRING)
		return finish(false);
	const int before = absolute_index(L, -1);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, before);
	lua_call(L, 1, 1);
	const int before_stack = absolute_index(L, -1);
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, before_stack);
	lua_call(L, 1, 1);
	const int meal = absolute_index(L, -1);
	lua_getfield(L, meal, "set_count");
	lua_pushvalue(L, meal);
	lua_pushinteger(L, 1);
	lua_call(L, 2, 0);
	lua_getfield(L, core, "registered_native_mobs");
	if (!lua_istable(L, -1))
		return finish(false);
	lua_getfield(L, info, "name");
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1))
		return finish(false);
	const int definition = absolute_index(L, -1);
	lua_getfield(L, definition, "food_hunger");
	const bool has_gain = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0.0;
	const double gain = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, definition, "hunger_max");
	const bool has_maximum = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0.0;
	const double maximum = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!has_gain || !has_maximum ||
			!call_core(L, "can_feed_native_mob", {object, meal}, 1))
		return finish(false);
	const bool can_feed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!can_feed)
		return finish(false);
	lua_getfield(L, village, "next_transfer");
	const lua_Number id = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1.0;
	lua_pop(L, 1);
	if (id > 2147483647.0 || id < 1.0 || std::floor(id) != id)
		return finish(false);
	const lua_Number next_id = id + 1.0;
	if (!std::isfinite(next_id) || next_id > 2147483647.0)
		return finish(false);
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, before_stack);
	lua_call(L, 1, 1);
	const int after_stack = absolute_index(L, -1);
	lua_getfield(L, after_stack, "take_item");
	lua_pushvalue(L, after_stack);
	lua_pushinteger(L, 1);
	lua_call(L, 2, 1);
	lua_pop(L, 1);
	auto stack_string = [&](int stack) {
		stack = absolute_index(L, stack);
		lua_getfield(L, stack, "to_string");
		lua_pushvalue(L, stack);
		lua_call(L, 1, 1);
		return absolute_index(L, -1);
	};
	const int before_string = stack_string(before_stack);
	const int after_string = stack_string(after_stack);
	lua_newtable(L);
	const int journal = absolute_index(L, -1);
	lua_pushnumber(L, id);
	lua_setfield(L, journal, "id");
	lua_getfield(L, selected, "source");
	lua_setfield(L, journal, "source");
	lua_getfield(L, selected, "index");
	lua_setfield(L, journal, "index");
	lua_pushliteral(L, "prepared");
	lua_setfield(L, journal, "phase");
	lua_pushvalue(L, before_string);
	lua_setfield(L, journal, "before");
	lua_pushvalue(L, after_string);
	lua_setfield(L, journal, "after");
	lua_getfield(L, info, "guid");
	lua_setfield(L, journal, "guid");
	lua_getfield(L, info, "hunger");
	lua_setfield(L, journal, "hunger_before");
	lua_pushnumber(L, std::min(maximum, hunger + gain));
	lua_setfield(L, journal, "hunger_after");
	lua_pushvalue(L, now);
	lua_setfield(L, journal, "meal_time");
	lua_pushvalue(L, village_id);
	const char *village_text = lua_tostring(L, -1);
	lua_pushvalue(L, resident_id);
	const char *resident_text = lua_tostring(L, -1);
	std::string receipt =
			"fm_village_meal:" + std::string(village_text ? village_text : "") + ":" +
			std::string(resident_text ? resident_text : "") + ":" +
			std::to_string(static_cast<long long>(id));
	lua_pop(L, 2);
	if (receipt.size() > 128) {
		lua_getfield(L, core, "sha256");
		if (!lua_isfunction(L, -1))
			return finish(false);
		lua_pushlstring(L, receipt.data(), receipt.size());
		if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
			return finish(false);
		size_t digest_length = 0;
		const char *digest = lua_tolstring(L, -1, &digest_length);
		receipt = "fmvm1:" + std::string(digest, digest_length);
		lua_pop(L, 1);
	}
	lua_pushlstring(L, receipt.data(), receipt.size());
	lua_setfield(L, journal, "receipt");
	lua_pushnumber(L, next_id);
	lua_setfield(L, village, "next_transfer");
	lua_pushvalue(L, journal);
	lua_setfield(L, resident, "survival_meal");
	lua_newtable(L);
	const int village_update = absolute_index(L, -1);
	lua_pushnumber(L, next_id);
	lua_setfield(L, village_update, "next_transfer");
	lua_getfield(L, village, "residents");
	lua_setfield(L, village_update, "residents");
	if (!call_core(L, "native_village_store_set_village_fields",
				{village_id, village_update}, 1))
		return lua_error(L);
	const bool journal_saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!journal_saved)
		return finish(false);
	if (!call_core(L, "native_village_store_resident", {village_id, resident_id}, 1) ||
			!lua_istable(L, -1))
		return finish(false);
	const int stored_resident = absolute_index(L, -1);
	lua_getfield(L, stored_resident, "survival_meal");
	if (!lua_istable(L, -1))
		return finish(false);
	const int stored_journal = absolute_index(L, -1);
	lua_getfield(L, stored_journal, "id");
	const bool same_journal = lua_isnumber(L, -1) && lua_tonumber(L, -1) == id;
	lua_pop(L, 1);
	if (!same_journal)
		return finish(false);
	lua_getfield(L, stored_journal, "source");
	const bool stored_carried = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "carried";
	lua_pop(L, 1);
	if (stored_carried) {
		lua_getfield(L, stored_resident, "carried");
	} else {
		lua_getfield(L, stored_resident, "inventory");
		if (lua_istable(L, -1)) {
			lua_getfield(L, stored_journal, "index");
			lua_gettable(L, -2);
			lua_remove(L, -2);
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	}
	lua_getfield(L, stored_journal, "before");
	const bool stack_unchanged =
			lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -2)) == lua_tostring(L, -1);
	lua_pop(L, 2);
	if (!stack_unchanged)
		return finish(false);
	if (!call_api(L, api, "get_active_resident", {village_id, resident_id}, 1) ||
			!lua_rawequal(L, object, -1))
		return finish(false);
	lua_pop(L, 1);
	lua_getfield(L, object, "get_guid");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, object);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	lua_getfield(L, info, "guid");
	const bool guid_unchanged =
			lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -2)) == lua_tostring(L, -1);
	lua_pop(L, 2);
	if (!guid_unchanged || !call_core(L, "can_feed_native_mob", {object, meal}, 1))
		return finish(false);
	const bool still_feedable = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!still_feedable)
		return finish(false);
	lua_getfield(L, stored_journal, "after");
	if (stored_carried) {
		lua_pushvalue(L, -1);
		lua_setfield(L, stored_resident, "carried");
	} else {
		lua_getfield(L, stored_resident, "inventory");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, stored_resident, "inventory");
		}
		const int inventory = absolute_index(L, -1);
		lua_getfield(L, stored_journal, "index");
		lua_pushvalue(L, -3);
		lua_settable(L, inventory);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_pushliteral(L, "inventory_committed");
	lua_setfield(L, stored_journal, "phase");
	lua_newtable(L);
	const int committed_fields = absolute_index(L, -1);
	lua_pushvalue(L, stored_journal);
	lua_setfield(L, committed_fields, "survival_meal");
	if (stored_carried) {
		lua_getfield(L, stored_resident, "carried");
		lua_setfield(L, committed_fields, "carried");
	} else {
		lua_getfield(L, stored_resident, "inventory");
		lua_setfield(L, committed_fields, "inventory");
	}
	if (!call_core(L, "native_village_store_set_resident_fields",
				{village_id, resident_id, committed_fields}, 1))
		return lua_error(L);
	const bool stack_saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stack_saved)
		return finish(false);
	lua_getfield(L, stored_journal, "receipt");
	const int receipt_index = absolute_index(L, -1);
	if (lua_type(L, receipt_index) != LUA_TSTRING ||
			!call_core(L, "feed_native_mob_once", {object, meal, receipt_index}, 1))
		return lua_error(L);
	const bool fed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!fed)
		return finish(false);
	lua_pushliteral(L, "mob_committed");
	lua_setfield(L, stored_journal, "phase");
	lua_newtable(L);
	lua_pushvalue(L, stored_journal);
	lua_setfield(L, -2, "survival_meal");
	if (!call_core(L, "native_village_store_set_resident_fields",
				{village_id, resident_id, absolute_index(L, -1)}, 1))
		return lua_error(L);
	const bool phase_saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!phase_saved)
		return finish(false);
	const int latest_fields = push_fields({"food", "id", "residents"});
	if (!call_core(L, "native_village_store_fields", {village_id, latest_fields}, 1) ||
			!lua_istable(L, -1))
		return finish(false);
	lua_remove(L, latest_fields);
	const int latest_village = absolute_index(L, -1);
	lua_getfield(L, latest_village, "residents");
	if (!lua_istable(L, -1))
		return finish(false);
	lua_pushvalue(L, resident_id);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	if (!lua_istable(L, -1))
		return finish(false);
	const int latest_resident = absolute_index(L, -1);
	lua_getfield(L, latest_resident, "survival_meal");
	if (!lua_istable(L, -1))
		return finish(false);
	const int latest_journal = absolute_index(L, -1);
	const int finish_args[] = {latest_village, latest_resident, latest_journal, now};
	if (!call_core(L, "native_village_finish_survival_meal",
				{finish_args[0], finish_args[1], finish_args[2], finish_args[3]}, 2))
		return lua_error(L);
	const bool finished = lua_type(L, -2) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -2)) == "committed";
	return finish(finished);
}

int ModApiFmVillagePlanning::l_native_village_reconcile_household_meal(lua_State *L)
{
	luaL_checkstack(L, 48, "native household meal reconciliation stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TSTRING)
		return luaL_error(L, "invalid household meal reconciliation arguments");
	const int base = lua_gettop(L);
	const int api = 1;
	const int village_id = 2;
	const int resident_id = 3;
	const int actor = 4;
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto status = [&](const char *message) {
		lua_settop(L, base);
		lua_pushstring(L, message);
		return 1;
	};
	auto object_method = [&](int object, const char *name,
								 std::initializer_list<int> arguments, int results) {
		object = absolute_index(L, object);
		lua_getfield(L, object, name);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			lua_pushfstring(L, "household meal object method %s is unavailable", name);
			return false;
		}
		lua_pushvalue(L, object);
		for (int argument : arguments)
			lua_pushvalue(L, absolute_index(L, argument));
		return lua_pcall(L, static_cast<int>(arguments.size()) + 1, results, 0) == 0;
	};
	if (!call_api(L, api, "_load", {village_id}, 1) || !lua_istable(L, -1))
		return fail("unknown village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1))
		return fail("unknown resident");
	const int residents = absolute_index(L, -1);
	lua_pushvalue(L, resident_id);
	lua_gettable(L, residents);
	if (!lua_istable(L, -1))
		return fail("unknown resident");
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	if (!lua_istable(L, -1))
		return fail("no meal transfer");
	const int transfer = absolute_index(L, -1);
	lua_getfield(L, transfer, "kind");
	const bool is_meal = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "meal";
	lua_pop(L, 1);
	if (!is_meal)
		return fail("no meal transfer");
	lua_getfield(L, transfer, "index");
	const bool valid_index = lua_type(L, -1) == LUA_TNUMBER &&
							 std::isfinite(lua_tonumber(L, -1)) &&
							 lua_tonumber(L, -1) >= 1.0 &&
							 std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
	const lua_Integer index = valid_index ? lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	lua_getfield(L, transfer, "before");
	const bool valid_before = lua_type(L, -1) == LUA_TSTRING;
	const int before = absolute_index(L, -1);
	lua_getfield(L, transfer, "after");
	const bool valid_after = lua_type(L, -1) == LUA_TSTRING;
	const int after = absolute_index(L, -1);
	lua_getfield(L, transfer, "guid");
	const bool valid_guid = lua_type(L, -1) == LUA_TSTRING;
	const int journal_guid = absolute_index(L, -1);
	lua_getfield(L, transfer, "hunger_before");
	const bool valid_hunger_before = lua_type(L, -1) == LUA_TNUMBER;
	const double hunger_before = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, transfer, "hunger_after");
	const bool valid_hunger_after = lua_type(L, -1) == LUA_TNUMBER;
	const double hunger_after = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!valid_index || !valid_before || !valid_after || !valid_guid ||
			!valid_hunger_before || !std::isfinite(hunger_before) ||
			!valid_hunger_after || !std::isfinite(hunger_after))
		return fail("invalid meal transfer");
	lua_getfield(L, village, "stockpile");
	const int stockpile = absolute_index(L, -1);
	if (!call_api(L, api, "get_stockpile", {village_id, actor}, 2) || !lua_istable(L, -2))
		return fail("stockpile unavailable");
	const int stacks = absolute_index(L, -2);
	lua_rawgeti(L, stacks, index);
	const bool source_is_string = lua_type(L, -1) == LUA_TSTRING;
	const int source = absolute_index(L, -1);
	const bool source_before =
			source_is_string && lua_type(L, before) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, source)) == lua_tostring(L, before);
	const bool source_after =
			source_is_string && lua_type(L, after) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, source)) == lua_tostring(L, after);
	if (!call_api(L, api, "get_active_resident", {village_id, resident_id}, 1) ||
			!lua_isuserdata(L, -1))
		return fail("meal resident unavailable or changed");
	const int object = absolute_index(L, -1);
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "get_native_mob_summary");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, core, "get_native_mob_info");
	}
	if (!lua_isfunction(L, -1))
		return fail("meal resident summary unavailable");
	lua_pushvalue(L, object);
	lua_createtable(L, 2, 0);
	lua_pushliteral(L, "guid");
	lua_rawseti(L, -2, 1);
	lua_pushliteral(L, "hunger");
	lua_rawseti(L, -2, 2);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	const int info = absolute_index(L, -1);
	if (!lua_istable(L, info))
		return fail("meal resident unavailable or changed");
	lua_getfield(L, info, "guid");
	const bool guid_matches =
			lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -1)) == lua_tostring(L, journal_guid);
	lua_pop(L, 1);
	lua_getfield(L, info, "hunger");
	const bool valid_hunger =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
	const double hunger = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!guid_matches || !valid_hunger)
		return fail("meal resident unavailable or changed");
	if (source_before && hunger == hunger_before) {
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "transfer");
		lua_rawseti(L, -2, 1);
		const int fields = absolute_index(L, -1);
		if (!call_core(L, "native_village_store_clear_resident_fields",
					{village_id, resident_id, fields}, 1) ||
				!lua_toboolean(L, -1))
			return fail("could not save meal abort");
		return status("aborted");
	}
	lua_getfield(L, transfer, "phase");
	const bool phase_prepared = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "prepared";
	const bool phase_stockpile =
			lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -1)) == "stockpile_committed";
	const bool phase_mob = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "mob_committed";
	lua_pop(L, 1);
	bool recovered_mob = false;
	if (source_after && hunger == hunger_before && (phase_prepared || phase_stockpile)) {
		lua_getglobal(L, "ItemStack");
		if (!lua_isfunction(L, -1))
			return fail("item stack API unavailable");
		const int itemstack = absolute_index(L, -1);
		auto make_stack = [&](int item) {
			lua_pushvalue(L, itemstack);
			lua_pushvalue(L, item);
			if (lua_pcall(L, 1, 1, 0) != 0)
				return -1;
			return absolute_index(L, -1);
		};
		const int before_stack = make_stack(before);
		if (before_stack < 0)
			return lua_error(L);
		const int after_stack = make_stack(after);
		if (after_stack < 0)
			return lua_error(L);
		const int meal = make_stack(before);
		if (meal < 0)
			return lua_error(L);
		const int expected_after = make_stack(before);
		if (expected_after < 0)
			return lua_error(L);
		if (!object_method(before_stack, "is_empty", {}, 1))
			return lua_error(L);
		const bool empty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!object_method(before_stack, "get_count", {}, 1))
			return lua_error(L);
		const lua_Integer before_count = lua_tointeger(L, -1);
		lua_pop(L, 1);
		if (!object_method(after_stack, "get_count", {}, 1))
			return lua_error(L);
		const lua_Integer after_count = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_pushinteger(L, 1);
		const int one = absolute_index(L, -1);
		if (!object_method(expected_after, "take_item", {one}, 0))
			return lua_error(L);
		if (!object_method(expected_after, "to_string", {}, 1))
			return lua_error(L);
		const bool expected_matches =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == lua_tostring(L, after);
		lua_pop(L, 1);
		lua_pushinteger(L, 1);
		const int meal_count = absolute_index(L, -1);
		if (!object_method(meal, "set_count", {meal_count}, 0))
			return lua_error(L);
		if (!call_core(L, "get_meta", {stockpile}, 1))
			return lua_error(L);
		const int meta = absolute_index(L, -1);
		if (!object_method(meta, "get_inventory", {}, 1))
			return lua_error(L);
		const int inventory = absolute_index(L, -1);
		lua_pushliteral(L, "main");
		const int list_name = absolute_index(L, -1);
		lua_pushinteger(L, index);
		const int stack_index = absolute_index(L, -1);
		if (!object_method(inventory, "get_stack", {list_name, stack_index}, 1))
			return lua_error(L);
		const int inventory_stack = absolute_index(L, -1);
		if (!object_method(inventory_stack, "to_string", {}, 1))
			return lua_error(L);
		const bool inventory_matches =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == lua_tostring(L, after);
		lua_pop(L, 1);
		if (!object_method(object, "get_guid", {}, 1))
			return lua_error(L);
		const bool object_guid_matches =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == lua_tostring(L, journal_guid);
		lua_pop(L, 1);
		if (!call_api(L, api, "get_active_resident", {village_id, resident_id}, 1) ||
				!lua_rawequal(L, object, -1))
			return fail("partial meal state no longer matches its intent");
		lua_pop(L, 1);
		if (empty || before_count != after_count + 1 || !expected_matches ||
				!inventory_matches || !object_guid_matches ||
				!call_core(L, "can_feed_native_mob", {object, meal}, 1))
			return fail("partial meal state no longer matches its intent");
		const bool feedable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!feedable)
			return fail("partial meal state no longer matches its intent");
		if (!call_core(L, "feed_native_mob", {object, meal}, 1))
			return lua_error(L);
		const bool fed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!fed)
			return fail("could not finish the prepared meal");
		lua_pushliteral(L, "mob_committed");
		lua_setfield(L, transfer, "phase");
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, transfer);
		lua_setfield(L, -2, "transfer");
		const int fields = absolute_index(L, -1);
		if (!call_core(L, "native_village_store_set_resident_fields",
					{village_id, resident_id, fields}, 1) ||
				!lua_toboolean(L, -1))
			return fail("could not save recovered meal phase");
		lua_pop(L, 1);
		recovered_mob = true;
	}
	if (source_after &&
			(phase_mob || recovered_mob || std::abs(hunger - hunger_after) < 0.0001)) {
		lua_getfield(L, transfer, "meal_time");
		double meal_time = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		const bool has_meal_time = lua_isnumber(L, -1);
		lua_pop(L, 1);
		if (!has_meal_time) {
			lua_getfield(L, core, "get_gametime");
			if (lua_isfunction(L, -1)) {
				if (lua_pcall(L, 0, 1, 0) != 0)
					return lua_error(L);
				meal_time = lua_tonumber(L, -1);
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
				lua_getglobal(L, "os");
				lua_getfield(L, -1, "time");
				lua_remove(L, -2);
				if (lua_isfunction(L, -1) && lua_pcall(L, 0, 1, 0) == 0) {
					meal_time = lua_tonumber(L, -1);
					lua_pop(L, 1);
				} else {
					lua_pop(L, 1);
				}
			}
		}
		lua_pushnumber(L, meal_time + 1200.0);
		lua_setfield(L, resident, "next_meal");
		lua_pushnil(L);
		lua_setfield(L, resident, "transfer");
		lua_getfield(L, village, "food");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_createtable(L, 0, 2);
			lua_pushinteger(L, 0);
			lua_setfield(L, -2, "meals");
			lua_pushinteger(L, 0);
			lua_setfield(L, -2, "healthy_checks");
		}
		const int food = absolute_index(L, -1);
		lua_getfield(L, transfer, "meal_counted");
		const bool meal_counted = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!meal_counted) {
			lua_getfield(L, food, "meals");
			const lua_Integer meals = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
			lua_pop(L, 1);
			lua_pushinteger(L, meals + 1);
			lua_setfield(L, food, "meals");
		}
		lua_createtable(L, 0, 2);
		lua_pushvalue(L, residents);
		lua_setfield(L, -2, "residents");
		lua_pushvalue(L, food);
		lua_setfield(L, -2, "food");
		const int updates = absolute_index(L, -1);
		if (!call_core(L, "native_village_store_set_village_fields",
					{village_id, updates}, 1) ||
				!lua_toboolean(L, -1))
			return fail("could not save meal completion");
		return status("committed");
	}
	return fail("meal transfer conflict");
}
