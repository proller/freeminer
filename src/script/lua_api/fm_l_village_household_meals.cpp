// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_needs_common.h"

int ModApiFmVillagePlanning::l_native_village_consume_household_food(lua_State *L)
{
	luaL_checkstack(L, 48, "native household meal consume stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TNUMBER)
		return luaL_error(L, "invalid household meal consume arguments");
	const int api = 1;
	const int village_id = 2;
	const int resident_id = 3;
	const double now = lua_tonumber(L, 4);
	if (!std::isfinite(now)) {
		lua_pushboolean(L, false);
		return 1;
	}
	auto result = [&](bool value) {
		lua_pushboolean(L, value);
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
		return result(false);
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "alarm");
	const bool alarm = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1) || alarm)
		return result(false);
	const int residents = absolute_index(L, -1);
	lua_pushvalue(L, resident_id);
	lua_gettable(L, residents);
	if (!lua_istable(L, -1))
		return result(false);
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool has_transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_transfer) {
		lua_getfield(L, village, "setup_actor");
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushliteral(L, "");
		}
		const int actor = absolute_index(L, -1);
		if (call_api(L, api, "resolve_transfer", {village_id, resident_id, actor}, 1))
			lua_pop(L, 1);
		return result(false);
	}
	if (!call_api(L, api, "get_active_resident", {village_id, resident_id}, 1) ||
			!lua_isuserdata(L, -1))
		return result(false);
	const int object = absolute_index(L, -1);
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "get_native_mob_summary");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, core, "get_native_mob_info");
	}
	if (!lua_isfunction(L, -1))
		return result(false);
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
		return result(false);
	lua_getfield(L, info, "name");
	const bool is_villager =
			lua_type(L, -1) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -1)) == "freeminer_villagers:villager";
	lua_pop(L, 1);
	lua_getfield(L, info, "guid");
	const bool valid_guid = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
	const int guid = absolute_index(L, -1);
	lua_getfield(L, info, "hunger");
	const bool valid_hunger =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
	const double hunger = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!is_villager || !valid_guid || !valid_hunger)
		return result(false);
	lua_getfield(L, resident, "next_meal");
	const double next_meal = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (next_meal > now)
		return result(false);
	if (hunger > 70.0) {
		lua_pushvalue(L, village_id);
		const int id_for_cooldown = absolute_index(L, -1);
		lua_pushvalue(L, resident_id);
		const int resident_for_cooldown = absolute_index(L, -1);
		lua_createtable(L, 0, 1);
		lua_pushnumber(L, now + 60.0);
		lua_setfield(L, -2, "next_meal");
		const int cooldown = absolute_index(L, -1);
		if (call_core(L, "native_village_store_set_resident_fields",
					{id_for_cooldown, resident_for_cooldown, cooldown}, 1))
			lua_pop(L, 1);
		return result(false);
	}
	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absolute_index(L, -1);
	if (!call_api(L, api, "get_stockpile", {village_id, actor}, 1) || !lua_istable(L, -1))
		return result(false);
	const int slots = absolute_index(L, -1);
	if (!call_api(L, api, "get_stockpile_slot_locks", {village_id, actor}, 1) ||
			!lua_istable(L, -1))
		return result(false);
	const int locks = absolute_index(L, -1);
	lua_getfield(L, village, "stockpile");
	const int stockpile = absolute_index(L, -1);
	if (!call_core(L, "get_meta", {stockpile}, 1))
		return lua_error(L);
	const int meta = absolute_index(L, -1);
	if (!object_method(meta, "get_inventory", {}, 1))
		return lua_error(L);
	const int inventory = absolute_index(L, -1);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return result(false);
	const int itemstack = absolute_index(L, -1);
	const lua_Integer slot_count = static_cast<lua_Integer>(lua_objlen(L, slots));
	for (lua_Integer index = 1; index <= slot_count; ++index) {
		const int iteration_base = lua_gettop(L);
		lua_rawgeti(L, locks, index);
		const bool locked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (locked)
			continue;
		lua_rawgeti(L, slots, index);
		const int value = absolute_index(L, -1);
		if (lua_type(L, value) != LUA_TSTRING) {
			lua_settop(L, iteration_base);
			continue;
		}
		lua_pushvalue(L, itemstack);
		lua_pushvalue(L, value);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const int stack = absolute_index(L, -1);
		if (!object_method(stack, "get_count", {}, 1))
			return lua_error(L);
		const lua_Integer stack_count = lua_tointeger(L, -1);
		lua_pop(L, 1);
		if (stack_count <= 0) {
			lua_settop(L, iteration_base);
			continue;
		}
		lua_pushvalue(L, itemstack);
		lua_pushvalue(L, value);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const int meal = absolute_index(L, -1);
		lua_pushinteger(L, 1);
		const int one = absolute_index(L, -1);
		if (!object_method(meal, "set_count", {one}, 0))
			return lua_error(L);
		if (!call_core(L, "can_feed_native_mob", {object, meal}, 1))
			return lua_error(L);
		const bool feedable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!feedable) {
			lua_settop(L, iteration_base);
			continue;
		}
		lua_getfield(L, core, "registered_native_mobs");
		if (!lua_istable(L, -1))
			return result(false);
		lua_getfield(L, info, "name");
		lua_gettable(L, -2);
		lua_remove(L, -2);
		if (!lua_istable(L, -1))
			return result(false);
		const int definition = absolute_index(L, -1);
		lua_getfield(L, definition, "food_hunger");
		const double gain = lua_tonumber(L, -1);
		const bool valid_gain =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(gain) && gain > 0.0;
		lua_pop(L, 1);
		lua_getfield(L, definition, "hunger_max");
		const double maximum = lua_tonumber(L, -1);
		const bool valid_maximum =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(maximum) && maximum > 0.0;
		lua_pop(L, 1);
		if (!valid_gain || !valid_maximum)
			return result(false);
		lua_getfield(L, village, "next_transfer");
		const double next_transfer = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1.0;
		lua_pop(L, 1);
		if (!std::isfinite(next_transfer) || std::floor(next_transfer) != next_transfer ||
				next_transfer < 1.0 || next_transfer > 2147483647.0)
			return result(false);
		lua_pushvalue(L, itemstack);
		lua_pushvalue(L, value);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const int after_stack = absolute_index(L, -1);
		lua_pushinteger(L, 1);
		const int take_one = absolute_index(L, -1);
		if (!object_method(after_stack, "take_item", {take_one}, 0))
			return lua_error(L);
		if (!object_method(after_stack, "to_string", {}, 1))
			return lua_error(L);
		const int after = absolute_index(L, -1);
		lua_createtable(L, 0, 9);
		const int transfer = absolute_index(L, -1);
		lua_pushnumber(L, next_transfer);
		lua_setfield(L, transfer, "id");
		lua_pushliteral(L, "meal");
		lua_setfield(L, transfer, "kind");
		lua_pushliteral(L, "prepared");
		lua_setfield(L, transfer, "phase");
		lua_pushinteger(L, index);
		lua_setfield(L, transfer, "index");
		lua_pushvalue(L, value);
		lua_setfield(L, transfer, "before");
		lua_pushvalue(L, after);
		lua_setfield(L, transfer, "after");
		lua_pushvalue(L, guid);
		lua_setfield(L, transfer, "guid");
		lua_pushnumber(L, hunger);
		lua_setfield(L, transfer, "hunger_before");
		lua_pushnumber(L, std::min(maximum, hunger + gain));
		lua_setfield(L, transfer, "hunger_after");
		lua_pushnumber(L, now);
		lua_setfield(L, transfer, "meal_time");
		lua_pushvalue(L, transfer);
		lua_setfield(L, resident, "transfer");
		lua_pushnumber(L, next_transfer + 1.0);
		lua_setfield(L, village, "next_transfer");
		lua_createtable(L, 0, 2);
		lua_pushnumber(L, next_transfer + 1.0);
		lua_setfield(L, -2, "next_transfer");
		lua_pushvalue(L, residents);
		lua_setfield(L, -2, "residents");
		const int village_updates = absolute_index(L, -1);
		if (!call_core(L, "native_village_store_set_village_fields",
					{village_id, village_updates}, 1) ||
				!lua_toboolean(L, -1)) {
			lua_pushnil(L);
			lua_setfield(L, resident, "transfer");
			lua_pushnumber(L, next_transfer);
			lua_setfield(L, village, "next_transfer");
			return result(false);
		}
		lua_pop(L, 1);
		if (!call_api(L, api, "get_active_resident", {village_id, resident_id}, 1) ||
				!lua_rawequal(L, object, -1))
			return result(false);
		lua_pop(L, 1);
		if (!object_method(object, "get_guid", {}, 1))
			return lua_error(L);
		const bool guid_unchanged =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == lua_tostring(L, guid);
		lua_pop(L, 1);
		lua_pushliteral(L, "main");
		const int list_name = absolute_index(L, -1);
		lua_pushinteger(L, index);
		const int stack_index = absolute_index(L, -1);
		if (!object_method(inventory, "get_stack", {list_name, stack_index}, 1))
			return lua_error(L);
		const int current_stack = absolute_index(L, -1);
		if (!object_method(current_stack, "to_string", {}, 1))
			return lua_error(L);
		const bool stack_unchanged =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == lua_tostring(L, value);
		lua_pop(L, 1);
		if (!guid_unchanged || !stack_unchanged ||
				!call_core(L, "can_feed_native_mob", {object, meal}, 1))
			return result(false);
		const bool still_feedable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!still_feedable)
			return result(false);
		lua_pushliteral(L, "main");
		const int main_list = absolute_index(L, -1);
		lua_pushinteger(L, index);
		const int main_index = absolute_index(L, -1);
		if (!object_method(
					inventory, "set_stack", {main_list, main_index, after_stack}, 0))
			return lua_error(L);
		lua_pushliteral(L, "stockpile_committed");
		lua_setfield(L, transfer, "phase");
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, transfer);
		lua_setfield(L, -2, "transfer");
		const int resident_updates = absolute_index(L, -1);
		if (!call_core(L, "native_village_store_set_resident_fields",
					{village_id, resident_id, resident_updates}, 1) ||
				!lua_toboolean(L, -1))
			return result(false);
		lua_pop(L, 1);
		if (!call_core(L, "feed_native_mob", {object, meal}, 1))
			return lua_error(L);
		const bool fed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!fed)
			return result(false);
		lua_pushliteral(L, "mob_committed");
		lua_setfield(L, transfer, "phase");
		lua_newtable(L);
		lua_pushvalue(L, transfer);
		lua_setfield(L, -2, "transfer");
		const int committed_fields = absolute_index(L, -1);
		if (!call_core(L, "native_village_store_set_resident_fields",
					{village_id, resident_id, committed_fields}, 1) ||
				!lua_toboolean(L, -1))
			return result(false);
		lua_pop(L, 1);
		if (!call_core(L, "native_village_reconcile_household_meal",
					{api, village_id, resident_id, actor}, 1))
			return lua_error(L);
		const bool committed = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "committed";
		return result(committed);
	}
	lua_createtable(L, 0, 1);
	lua_pushnumber(L, now + 60.0);
	lua_setfield(L, -2, "next_meal");
	const int cooldown_fields = absolute_index(L, -1);
	if (call_core(L, "native_village_store_set_resident_fields",
				{village_id, resident_id, cooldown_fields}, 1))
		lua_pop(L, 1);
	return result(false);
}
