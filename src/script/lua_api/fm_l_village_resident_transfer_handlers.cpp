// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <string>

namespace
{
using namespace FmVillageLua;

int returnString(lua_State *L, const char *value)
{
	lua_pushstring(L, value);
	return 1;
}

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool fieldEqualsString(lua_State *L, int table, const char *name, const char *expected)
{
	lua_getfield(L, table, name);
	lua_pushstring(L, expected);
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
}

bool fieldEqualsValue(lua_State *L, int table, const char *name, int value)
{
	lua_getfield(L, table, name);
	const bool equal = luaValuesEqual(L, -1, value);
	lua_pop(L, 1);
	return equal;
}

bool fieldEqualsField(lua_State *L, int first, const char *first_name, int second,
		const char *second_name)
{
	lua_getfield(L, first, first_name);
	lua_getfield(L, second, second_name);
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
}

int pushCarry(lua_State *L, int api, int village_id, int resident_id)
{
	callApiResults(L, api, "get_resident_carry", {village_id, resident_id}, 1);
	return absoluteIndex(L, -1);
}

int pushLeaseField(lua_State *L, int lease, const char *name)
{
	lua_getfield(L, lease, name);
	return absoluteIndex(L, -1);
}

int deliverHandler(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int job = 1;
	const int village_id = 3;
	const int resident_id = 4;
	const int lease = 5;
	int carried = pushCarry(L, api, village_id, resident_id);
	if (!lua_toboolean(L, carried))
		return returnString(L, "retry");
	if (truthyField(L, carried, "transfer")) {
		lua_getfield(L, job, "actor");
		const int actor = absoluteIndex(L, -1);
		callApiResults(L, api, "resolve_transfer", {village_id, resident_id, actor}, 0);
		carried = pushCarry(L, api, village_id, resident_id);
		if (!lua_toboolean(L, carried))
			return returnString(L, "retry");
		if (truthyField(L, carried, "transfer"))
			return returnString(L, "wait");
	}
	lua_getfield(L, carried, "stack");
	lua_pushliteral(L, "");
	const bool stack_empty = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	if (stack_empty) {
		if (!truthyField(L, job, "inventory_delivery") ||
				truthyField(L, job, "source_job_id"))
			return returnString(L, "done");
		callApiResults(
				L, api, "stage_inventory_delivery", {village_id, resident_id, lease}, 2);
		const int staged = absoluteIndex(L, -1);
		const int saved = absoluteIndex(L, -2);
		if (!lua_toboolean(L, saved))
			return returnString(L, "retry");
		return returnString(L, lua_toboolean(L, staged) ? "wait" : "done");
	}
	lua_getfield(L, job, "actor");
	const int actor = absoluteIndex(L, -1);
	const int lease_job = pushLeaseField(L, lease, "job_id");
	const int lease_token = pushLeaseField(L, lease, "token");
	callApiResults(L, api, "deposit_carried",
			{village_id, resident_id, lease_job, lease_token, actor}, 1);
	const bool success = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return returnString(L, success ? "wait" : "retry");
}

int fetchToolHandler(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int job = 1;
	const int object = 2;
	const int village_id = 3;
	const int resident_id = 4;
	const int lease = 5;
	int carry = pushCarry(L, api, village_id, resident_id);
	if (!lua_toboolean(L, carry))
		return returnString(L, "retry");
	if (truthyField(L, carry, "transfer"))
		return returnString(L, "wait");
	if (!callMethod(L, object, "get_wielded_item", {}, 1))
		lua_pushnil(L);
	const int wield = absoluteIndex(L, -1);
	lua_getfield(L, job, "tool");
	const int tool = absoluteIndex(L, -1);
	lua_getfield(L, job, "actor");
	const int actor = absoluteIndex(L, -1);
	const int lease_job = pushLeaseField(L, lease, "job_id");
	const int lease_token = pushLeaseField(L, lease, "token");

	lua_getfield(L, carry, "stack");
	lua_pushliteral(L, "");
	const bool carry_empty = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);

	if (truthyField(L, job, "bootstrap")) {
		callCoreResults(L, "native_village_store_resident", {village_id, resident_id}, 1);
		const int resident = absoluteIndex(L, -1);
		const bool bootstrap_ok = lua_toboolean(L, resident) &&
								  fieldEqualsString(L, job, "tool", "default:axe_wood");
		bool fields_ok = false;
		if (bootstrap_ok) {
			lua_pushliteral(L, "stockpile_start");
			const int f1 = absoluteIndex(L, -1);
			callCoreResults(L, "native_village_store_field", {village_id, f1}, 1);
			const bool v1 = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_pushliteral(L, "lumber_tool_bootstrap");
			const int f2 = absoluteIndex(L, -1);
			callCoreResults(L, "native_village_store_field", {village_id, f2}, 1);
			const bool v2 = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_pushliteral(L, "setup_actor");
			const int f3 = absoluteIndex(L, -1);
			callCoreResults(L, "native_village_store_field", {village_id, f3}, 1);
			const bool v3 = fieldEqualsValue(L, job, "actor", absoluteIndex(L, -1));
			lua_pop(L, 1);
			fields_ok = v1 && v2 && v3;
		}
		if (!bootstrap_ok || !fields_ok)
			return returnString(L, "retry");
		if (carry_empty) {
			if (!lua_toboolean(L, wield) || !luaItemStackIsEmpty(L, wield))
				return returnString(L, "retry");
			lua_createtable(L, 0, 1);
			const int updates = absoluteIndex(L, -1);
			lua_pushvalue(L, tool);
			lua_setfield(L, updates, "carried");
			callCoreResults(L, "native_village_store_set_resident_fields",
					{village_id, resident_id, updates}, 1);
			const bool stored = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return returnString(L, stored ? "wait" : "retry");
		}
	}
	if (lua_toboolean(L, wield) && !luaItemStackIsEmpty(L, wield)) {
		if (luaItemStackName(L, wield) == stringField(L, job, "tool") && carry_empty)
			return returnString(L, "done");
		callCoreResults(L, "native_village_store_resident", {village_id, resident_id}, 1);
		const int resident = absoluteIndex(L, -1);
		if (!lua_toboolean(L, resident))
			return returnString(L, "retry");
		lua_getfield(L, resident, "inventory");
		const int inventory = absoluteIndex(L, -1);
		if (lua_istable(L, inventory)) {
			for (std::size_t index = 1, count = lua_objlen(L, inventory); index <= count;
					++index) {
				lua_rawgeti(L, inventory, static_cast<lua_Integer>(index));
				const int value = absoluteIndex(L, -1);
				if (pushLuaItemStack(L, value) &&
						luaItemStackName(L, -1) == stringField(L, job, "tool")) {
					lua_pushnumber(L, static_cast<double>(index));
					const int index_value = absoluteIndex(L, -1);
					callApiResults(L, api, "swap_wield_inventory_slot",
							{village_id, resident_id, actor, lease_job, lease_token,
									index_value, value},
							1);
					const bool swapped = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					return returnString(L, swapped ? "wait" : "retry");
				}
			}
		}
		double inventory_size = 8;
		lua_getfield(L, api, "resident_inventory_size");
		if (lua_isnumber(L, -1))
			inventory_size = lua_tonumber(L, -1);
		lua_pop(L, 1);
		for (int index = 1; index <= static_cast<int>(inventory_size); ++index) {
			lua_rawgeti(L, inventory, index);
			const int value = absoluteIndex(L, -1);
			const bool empty = !lua_toboolean(L, value) ||
							   (pushLuaItemStack(L, value) && luaItemStackIsEmpty(L, -1));
			lua_pushliteral(L, "");
			const int empty_stack = absoluteIndex(L, -1);
			if (empty) {
				lua_pushnumber(L, index);
				const int index_value = absoluteIndex(L, -1);
				callApiResults(L, api, "swap_wield_inventory_slot",
						{village_id, resident_id, actor, lease_job, lease_token,
								index_value, empty_stack},
						1);
				const bool swapped = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				return returnString(L, swapped ? "wait" : "retry");
			}
		}
		return returnString(L, "retry");
	}
	if (!carry_empty) {
		lua_getfield(L, carry, "stack");
		const int stack_value = absoluteIndex(L, -1);
		const bool matches = pushLuaItemStack(L, stack_value) &&
							 luaItemStackName(L, -1) == stringField(L, job, "tool");
		if (!matches)
			return returnString(L, "retry");
		callApiResults(L, api, "equip_carried_tool",
				{village_id, resident_id, actor, lease_job}, 1);
		const bool equipped = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return returnString(L, equipped ? "wait" : "retry");
	}
	callCoreResults(L, "native_village_store_resident", {village_id, resident_id}, 1);
	const int resident = absoluteIndex(L, -1);
	if (lua_toboolean(L, resident)) {
		lua_getfield(L, resident, "inventory");
		const int inventory = absoluteIndex(L, -1);
		if (lua_istable(L, inventory)) {
			for (std::size_t index = 1, count = lua_objlen(L, inventory); index <= count;
					++index) {
				lua_rawgeti(L, inventory, static_cast<lua_Integer>(index));
				const int value = absoluteIndex(L, -1);
				if (pushLuaItemStack(L, value) &&
						luaItemStackName(L, -1) == stringField(L, job, "tool")) {
					lua_pushnumber(L, static_cast<double>(index));
					const int index_value = absoluteIndex(L, -1);
					callApiResults(L, api, "swap_wield_inventory_slot",
							{village_id, resident_id, actor, lease_job, lease_token,
									index_value, value},
							1);
					const bool swapped = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					return returnString(L, swapped ? "wait" : "retry");
				}
			}
		}
	}
	callApiResults(L, api, "get_stockpile_reservation",
			{village_id, resident_id, lease_job, lease_token, actor}, 1);
	int reservation = absoluteIndex(L, -1);
	if (!lua_toboolean(L, reservation)) {
		lua_createtable(L, 0, 1);
		const int needs = absoluteIndex(L, -1);
		lua_pushvalue(L, tool);
		lua_pushnumber(L, 1);
		lua_settable(L, needs);
		callApiResults(L, api, "reserve_stockpile",
				{village_id, resident_id, lease_job, lease_token, actor, needs}, 1);
		const bool reserved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!reserved)
			return returnString(L, "retry");
		callApiResults(L, api, "get_stockpile_reservation",
				{village_id, resident_id, lease_job, lease_token, actor}, 1);
		reservation = absoluteIndex(L, -1);
	}
	if (!lua_toboolean(L, reservation) || !lua_istable(L, reservation))
		return returnString(L, "retry");
	lua_pushnil(L);
	if (lua_next(L, reservation) != 0) {
		const int key = absoluteIndex(L, -2);
		callApiResults(L, api, "pickup_reserved_slot",
				{village_id, resident_id, lease_job, lease_token, actor, key}, 1);
		const bool picked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return returnString(L, picked ? "wait" : "retry");
	}
	return returnString(L, "retry");
}

int fetchWheatSeedHandler(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int job = 1;
	const int village_id = 3;
	const int resident_id = 4;
	const int lease = 5;
	int carry = pushCarry(L, api, village_id, resident_id);
	if (!lua_toboolean(L, carry))
		return returnString(L, "retry");
	if (truthyField(L, carry, "transfer"))
		return returnString(L, "wait");
	lua_getfield(L, carry, "stack");
	const int stack_value = absoluteIndex(L, -1);
	lua_pushliteral(L, "");
	const bool stack_empty = luaValuesEqual(L, -1, -2);
	lua_pop(L, 1);
	if (!stack_empty) {
		const bool done = pushLuaItemStack(L, stack_value) &&
						  luaItemStackName(L, -1) == "farming:seed_wheat" &&
						  luaItemStackCount(L, -1) == 1.0;
		return returnString(L, done ? "done" : "retry");
	}
	lua_getfield(L, lease, "job_id");
	const int lease_job = absoluteIndex(L, -1);
	lua_getfield(L, lease, "token");
	const int lease_token = absoluteIndex(L, -1);
	lua_getfield(L, job, "actor");
	const int lease_actor = absoluteIndex(L, -1);
	callApiResults(L, api, "get_stockpile_reservation",
			{village_id, resident_id, lease_job, lease_token, lease_actor}, 1);
	int reservation = absoluteIndex(L, -1);
	if (!lua_toboolean(L, reservation)) {
		lua_createtable(L, 0, 1);
		const int needs = absoluteIndex(L, -1);
		lua_pushliteral(L, "farming:seed_wheat");
		lua_pushnumber(L, 1);
		lua_settable(L, needs);
		callApiResults(L, api, "reserve_stockpile",
				{village_id, resident_id, lease_job, lease_token, lease_actor, needs}, 1);
		const bool reserved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!reserved)
			return returnString(L, "retry");
		callApiResults(L, api, "get_stockpile_reservation",
				{village_id, resident_id, lease_job, lease_token, lease_actor}, 1);
		reservation = absoluteIndex(L, -1);
	}
	if (!lua_toboolean(L, reservation) || !lua_istable(L, reservation))
		return returnString(L, "retry");
	lua_pushnil(L);
	if (lua_next(L, reservation) != 0) {
		const int key = absoluteIndex(L, -2);
		callApiResults(L, api, "pickup_reserved_slot",
				{village_id, resident_id, lease_job, lease_token, lease_actor, key}, 1);
		const bool picked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return returnString(L, picked ? "wait" : "retry");
	}
	return returnString(L, "retry");
}

} // namespace

int ModApiFmMob::l_native_village_register_resident_transfer_handlers(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	lua_getfield(L, api, "register_job_handler");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	const int register_fn = absoluteIndex(L, -1);
	struct Handler
	{
		const char *kind;
		lua_CFunction function;
	};
	static constexpr Handler handlers[] = {
			{"deliver", deliverHandler},
			{"fetch_tool", fetchToolHandler},
			{"fetch_wheat_seed", fetchWheatSeedHandler},
	};
	for (const Handler &handler : handlers) {
		lua_pushvalue(L, register_fn);
		lua_pushstring(L, handler.kind);
		lua_pushvalue(L, api);
		lua_pushcclosure(L, handler.function, 1);
		lua_call(L, 2, 0);
	}
	return 0;
}
