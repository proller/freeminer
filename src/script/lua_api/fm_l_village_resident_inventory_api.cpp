// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace
{
int absolute_index(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

void pushNativeFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		luaL_error(L, "native resident inventory API %s is unavailable", name);
}

void pushApiClosure(lua_State *L, int api, const char *name, const char *action,
		lua_CFunction dispatch)
{
	lua_pushstring(L, action);
	lua_pushvalue(L, api);
	lua_pushcclosure(L, dispatch, 2);
	lua_setfield(L, api, name);
}

bool callObjectMethod(lua_State *L, int object, const char *name, int results)
{
	object = absolute_index(L, object);
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	lua_call(L, 1, results);
	return true;
}

bool callObjectMethodWithArgument(
		lua_State *L, int object, const char *name, int argument, int results)
{
	object = absolute_index(L, object);
	argument = absolute_index(L, argument);
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	lua_pushvalue(L, argument);
	lua_call(L, 2, results);
	return true;
}

bool callObjectMethodWithTwoArguments(
		lua_State *L, int object, const char *name, int first, int second, int results)
{
	object = absolute_index(L, object);
	first = absolute_index(L, first);
	second = absolute_index(L, second);
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	lua_pushvalue(L, first);
	lua_pushvalue(L, second);
	lua_call(L, 3, results);
	return true;
}

bool callObjectMethodWithThreeArguments(lua_State *L, int object, const char *name,
		int first, int second, int third, int results)
{
	object = absolute_index(L, object);
	first = absolute_index(L, first);
	second = absolute_index(L, second);
	third = absolute_index(L, third);
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	lua_pushvalue(L, first);
	lua_pushvalue(L, second);
	lua_pushvalue(L, third);
	lua_call(L, 4, results);
	return true;
}

bool stringFieldEquals(lua_State *L, int table, const char *field, int value)
{
	table = absolute_index(L, table);
	value = absolute_index(L, value);
	lua_getfield(L, table, field);
	const bool equal = lua_type(L, -1) == LUA_TSTRING &&
					   lua_type(L, value) == LUA_TSTRING && lua_rawequal(L, -1, value);
	lua_pop(L, 1);
	return equal;
}

int transferFailure(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}

int swapFailure(lua_State *L, const char *message)
{
	lua_pushboolean(L, false);
	lua_pushstring(L, message);
	return 2;
}

bool clearTransfer(lua_State *L, int village, int resident);
bool saveTransfer(
		lua_State *L, int village, int resident, int transfer, bool save_carried);

std::vector<int> pinArguments(lua_State *L, std::initializer_list<int> arguments)
{
	std::vector<int> pinned;
	pinned.reserve(arguments.size());
	for (int argument : arguments)
		pinned.push_back(absolute_index(L, argument));
	return pinned;
}

void pushArguments(lua_State *L, const std::vector<int> &arguments)
{
	for (int argument : arguments)
		lua_pushvalue(L, argument);
}

bool callApi(lua_State *L, int api, const char *name,
		std::initializer_list<int> arguments, int results)
{
	api = absolute_index(L, api);
	const std::vector<int> pinned = pinArguments(L, arguments);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	pushArguments(L, pinned);
	lua_call(L, static_cast<int>(pinned.size()), results);
	return true;
}

bool callCore(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	const std::vector<int> pinned = pinArguments(L, arguments);
	pushNativeFunction(L, name);
	pushArguments(L, pinned);
	lua_call(L, static_cast<int>(pinned.size()), results);
	return true;
}

void pushShallowCopy(lua_State *L, int source)
{
	source = absolute_index(L, source);
	lua_newtable(L);
	const int copy = absolute_index(L, -1);
	if (!lua_istable(L, source))
		return;
	lua_pushnil(L);
	while (lua_next(L, source) != 0) {
		lua_pushvalue(L, -2);
		lua_pushvalue(L, -2);
		lua_settable(L, copy);
		lua_pop(L, 1);
	}
}

int l_native_village_swap_wield_inventory_slot(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 6) != LUA_TNUMBER ||
			!std::isfinite(lua_tonumber(L, 6)) || lua_tonumber(L, 6) < 1 ||
			lua_tonumber(L, 6) > 8 ||
			std::floor(lua_tonumber(L, 6)) != lua_tonumber(L, 6))
		return swapFailure(L, "invalid swap");
	const int api = lua_upvalueindex(1);
	if (!callApi(L, api, "has_job_lease", {1, 2, 4, 5}, 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "job lease not held");
	}
	lua_pop(L, 1);
	if (!callCore(L, "native_village_store_resident", {1, 2}, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident unavailable");
	}
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool has_transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_transfer) {
		callApi(L, api, "resolve_transfer", {1, 2, 3}, 0);
		lua_settop(L, base);
		return swapFailure(L, "resident inventory transfer is reconciling");
	}
	if (lua_objlen(L, 3) > 64) {
		lua_settop(L, base);
		return swapFailure(L, "invalid swap");
	}
	const int slot = static_cast<int>(lua_tonumber(L, 6));
	if (!callApi(L, api, "get_active_resident", {1, 2}, 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not active");
	}
	const int object = absolute_index(L, -1);
	if (!callObjectMethod(L, object, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is protected or inactive");
	}
	const int position = absolute_index(L, -1);
	if (!callCore(L, "is_protected", {position, 3}, 1) || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is protected or inactive");
	}
	lua_pop(L, 1);
	lua_getfield(L, resident, "inventory");
	pushShallowCopy(L, -1);
	lua_remove(L, -2);
	const int inventory = absolute_index(L, -1);
	lua_rawgeti(L, inventory, slot);
	if (!lua_isstring(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int before_slot = absolute_index(L, -1);
	if (lua_type(L, 7) != LUA_TSTRING || !lua_rawequal(L, before_slot, 7)) {
		lua_settop(L, base);
		return swapFailure(L, "inventory item changed");
	}
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, before_slot);
	lua_call(L, 1, 1);
	const int selected = absolute_index(L, -1);
	if (!callObjectMethod(L, selected, "is_empty", 1)) {
		lua_settop(L, base);
		return swapFailure(L, "selected inventory item is unavailable");
	}
	const bool empty = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!empty) {
		callObjectMethod(L, selected, "get_name", 1);
		const int item_name = absolute_index(L, -1);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_items");
		lua_remove(L, -2);
		lua_pushvalue(L, item_name);
		lua_gettable(L, -2);
		const int definition = absolute_index(L, -1);
		if (!lua_istable(L, definition)) {
			lua_settop(L, base);
			return swapFailure(L, "selected inventory item is not one tool");
		}
		lua_getfield(L, definition, "type");
		const bool is_tool = lua_type(L, -1) == LUA_TSTRING &&
							 std::string_view(lua_tostring(L, -1)) == "tool";
		lua_pop(L, 1);
		callObjectMethod(L, selected, "get_count", 1);
		const bool one_item = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 1;
		lua_pop(L, 1);
		if (!is_tool || !one_item) {
			lua_settop(L, base);
			return swapFailure(L, "selected inventory item is not one tool");
		}
	}
	if (!callObjectMethod(L, object, "get_wielded_item", 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident wield item is unavailable");
	}
	const int wield_item = absolute_index(L, -1);
	if (!callObjectMethod(L, wield_item, "to_string", 1) ||
			lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return swapFailure(L, "resident wield item is unavailable");
	}
	const int before = absolute_index(L, -1);
	if (lua_rawequal(L, before, before_slot)) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushliteral(L, "next_transfer");
	callCore(L, "native_village_store_field", {1, -1}, 1);
	lua_remove(L, -2);
	const int next_transfer = absolute_index(L, -1);
	if (lua_isnil(L, next_transfer)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 1);
	}
	const lua_Number sequence = lua_tonumber(L, -1);
	if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(sequence) || sequence < 1 ||
			sequence > 2147483647 || std::floor(sequence) != sequence) {
		lua_settop(L, base);
		return swapFailure(L, "transfer id limit reached");
	}
	const int sequence_index = absolute_index(L, -1);
	lua_createtable(L, 0, 10);
	const int transfer = absolute_index(L, -1);
	lua_pushvalue(L, sequence_index);
	lua_setfield(L, transfer, "id");
	lua_pushliteral(L, "wield_swap");
	lua_setfield(L, transfer, "kind");
	lua_pushvalue(L, 4);
	lua_setfield(L, transfer, "job_id");
	lua_pushliteral(L, "prepared");
	lua_setfield(L, transfer, "phase");
	lua_pushvalue(L, 6);
	lua_setfield(L, transfer, "index");
	lua_pushvalue(L, 3);
	lua_setfield(L, transfer, "actor");
	lua_pushvalue(L, before);
	lua_setfield(L, transfer, "before");
	lua_pushvalue(L, before_slot);
	lua_setfield(L, transfer, "after");
	lua_pushvalue(L, before_slot);
	lua_setfield(L, transfer, "inventory_before");
	lua_pushvalue(L, before);
	lua_setfield(L, transfer, "inventory_after");
	lua_getfield(L, resident, "carried");
	if (!lua_isstring(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	lua_setfield(L, transfer, "carried_before");
	lua_createtable(L, 0, 1);
	lua_pushnumber(L, sequence + 1);
	lua_setfield(L, -2, "next_transfer");
	callCore(L, "native_village_store_set_village_fields", {1, -1}, 1);
	const bool sequence_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!sequence_saved) {
		lua_settop(L, base);
		return swapFailure(L, "could not save wield swap intent");
	}
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	callCore(L, "native_village_store_set_resident_fields", {1, 2, -1}, 1);
	const bool transfer_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!transfer_saved) {
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, sequence_index);
		lua_setfield(L, -2, "next_transfer");
		callCore(L, "native_village_store_set_village_fields", {1, -1}, 0);
		lua_settop(L, base);
		return swapFailure(L, "could not save wield swap intent");
	}
	if (!callApi(L, api, "has_job_lease", {1, 2, 4, 5}, 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "wield swap state changed");
	}
	lua_pop(L, 1);
	if (!callApi(L, api, "get_active_resident", {1, 2}, 1) ||
			!lua_rawequal(L, object, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "wield swap state changed");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, object, "get_wielded_item", 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "wield swap state changed");
	}
	const int current_item = absolute_index(L, -1);
	if (!callObjectMethod(L, current_item, "to_string", 1) ||
			!lua_rawequal(L, before, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "wield swap state changed");
	}
	lua_pop(L, 2);
	lua_getfield(L, object, "set_wielded_item");
	lua_pushvalue(L, object);
	lua_pushvalue(L, selected);
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "wield swap rejected");
	}
	lua_pop(L, 1);
	lua_pushvalue(L, before);
	lua_rawseti(L, inventory, slot);
	lua_pushliteral(L, "committed");
	lua_setfield(L, transfer, "phase");
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, inventory);
	lua_setfield(L, -2, "inventory");
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	callCore(L, "native_village_store_set_resident_fields", {1, 2, -1}, 1);
	const bool commit_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!commit_saved) {
		lua_settop(L, base);
		return swapFailure(L, "wield swap applied but commit save failed");
	}
	if (!callApi(L, api, "reconcile_wield_transfer", {1, 2, 3}, 2) ||
			!lua_isstring(L, -2) ||
			std::string_view(lua_tostring(L, -2)) != "committed") {
		lua_settop(L, base);
		return swapFailure(L, "could not reconcile wield swap");
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}

int l_native_village_pickup_reserved_slot(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 4) != LUA_TNUMBER ||
			lua_type(L, 5) != LUA_TSTRING || lua_type(L, 6) != LUA_TNUMBER ||
			!std::isfinite(lua_tonumber(L, 6)) || lua_tonumber(L, 6) < 1 ||
			lua_tonumber(L, 6) > 32 ||
			std::floor(lua_tonumber(L, 6)) != lua_tonumber(L, 6))
		return swapFailure(L, "invalid slot");
	const int api = lua_upvalueindex(1);
	const int index = static_cast<int>(lua_tonumber(L, 6));
	if (!callCore(L, "native_village_store_resident", {1, 2}, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "unknown resident");
	}
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool has_transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_transfer) {
		lua_settop(L, base);
		return swapFailure(L, "unreconciled transfer");
	}
	lua_getfield(L, resident, "carried");
	const bool carrying = lua_toboolean(L, -1) &&
						  !(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
	lua_pop(L, 1);
	if (carrying) {
		lua_settop(L, base);
		return swapFailure(L, "resident already carrying");
	}
	if (!callApi(L, api, "get_active_resident", {1, 2}, 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not active");
	}
	const int object = absolute_index(L, -1);
	if (!callObjectMethod(L, object, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not active");
	}
	const int position = absolute_index(L, -1);
	lua_pushliteral(L, "stockpile");
	callCore(L, "native_village_store_field", {1, -1}, 1);
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "stockpile unavailable");
	}
	const int chest = absolute_index(L, -1);
	double distance_squared = 0;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		const lua_Number actor_coordinate = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, chest, axis);
		const lua_Number chest_coordinate = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(actor_coordinate) || !std::isfinite(chest_coordinate)) {
			lua_settop(L, base);
			return swapFailure(L, "stockpile out of reach");
		}
		const double delta = actor_coordinate - chest_coordinate;
		distance_squared += delta * delta;
	}
	if (distance_squared > 16.0) {
		lua_settop(L, base);
		return swapFailure(L, "stockpile out of reach");
	}
	if (!callApi(L, api, "get_stockpile_reservation", {1, 2, 3, 4, 5}, 2) ||
			!lua_istable(L, -2)) {
		const char *message = lua_type(L, -1) == LUA_TSTRING
									  ? lua_tostring(L, -1)
									  : "stockpile reservation unavailable";
		std::string error(message);
		lua_settop(L, base);
		return swapFailure(L, error.c_str());
	}
	const int reservation = absolute_index(L, -2);
	lua_rawgeti(L, reservation, index);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "slot not reserved");
	}
	const int selected = absolute_index(L, -1);
	lua_getfield(L, selected, "stack");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return swapFailure(L, "empty transfer");
	}
	const int before = absolute_index(L, -1);
	lua_getfield(L, selected, "count");
	if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)) ||
			lua_tonumber(L, -1) <= 0) {
		lua_settop(L, base);
		return swapFailure(L, "empty transfer");
	}
	const int count = absolute_index(L, -1);
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, before);
	lua_call(L, 1, 1);
	const int source = absolute_index(L, -1);
	if (!callObjectMethodWithArgument(L, source, "take_item", count, 1) ||
			lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "empty transfer");
	}
	const int taken = absolute_index(L, -1);
	if (!callObjectMethod(L, source, "to_string", 1) || lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return swapFailure(L, "empty transfer");
	}
	const int after = absolute_index(L, -1);
	if (!callObjectMethod(L, taken, "to_string", 1) || lua_type(L, -1) != LUA_TSTRING ||
			lua_objlen(L, -1) == 0) {
		lua_settop(L, base);
		return swapFailure(L, "empty transfer");
	}
	const int carried = absolute_index(L, -1);
	lua_pushliteral(L, "next_transfer");
	callCore(L, "native_village_store_field", {1, -1}, 1);
	lua_remove(L, -2);
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 1);
	}
	const lua_Number sequence = lua_tonumber(L, -1);
	if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(sequence) || sequence < 1 ||
			sequence > 2147483647 || std::floor(sequence) != sequence) {
		lua_settop(L, base);
		return swapFailure(L, "transfer id limit reached");
	}
	const int sequence_index = absolute_index(L, -1);
	lua_createtable(L, 0, 8);
	const int transfer = absolute_index(L, -1);
	lua_pushvalue(L, sequence_index);
	lua_setfield(L, transfer, "id");
	lua_pushvalue(L, 3);
	lua_setfield(L, transfer, "job_id");
	lua_pushliteral(L, "prepared");
	lua_setfield(L, transfer, "phase");
	lua_pushvalue(L, 6);
	lua_setfield(L, transfer, "index");
	lua_pushvalue(L, before);
	lua_setfield(L, transfer, "before");
	lua_pushvalue(L, after);
	lua_setfield(L, transfer, "after");
	lua_pushliteral(L, "");
	lua_setfield(L, transfer, "carried_before");
	lua_pushvalue(L, carried);
	lua_setfield(L, transfer, "carried_after");
	lua_createtable(L, 0, 1);
	lua_pushnumber(L, sequence + 1);
	lua_setfield(L, -2, "next_transfer");
	callCore(L, "native_village_store_set_village_fields", {1, -1}, 1);
	const bool sequence_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!sequence_saved) {
		lua_settop(L, base);
		return swapFailure(L, "could not save stockpile pickup intent");
	}
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	callCore(L, "native_village_store_set_resident_fields", {1, 2, -1}, 1);
	const bool transfer_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!transfer_saved) {
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, sequence_index);
		lua_setfield(L, -2, "next_transfer");
		callCore(L, "native_village_store_set_village_fields", {1, -1}, 0);
		lua_settop(L, base);
		return swapFailure(L, "could not save stockpile pickup intent");
	}
	if (!callApi(L, api, "has_job_lease", {1, 2, 3, 4}, 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "transfer prepared but reservation changed");
	}
	lua_pop(L, 1);
	if (!callApi(L, api, "get_stockpile_reservation", {1, 2, 3, 4, 5}, 2) ||
			!lua_istable(L, -2)) {
		lua_settop(L, base);
		return swapFailure(L, "transfer prepared but reservation changed");
	}
	lua_rawgeti(L, -2, index);
	bool still_reserved = lua_istable(L, -1);
	if (still_reserved) {
		lua_getfield(L, -1, "stack");
		still_reserved = lua_rawequal(L, before, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "count");
		still_reserved = still_reserved && lua_rawequal(L, count, -1);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_pop(L, 2);
	if (!still_reserved) {
		lua_settop(L, base);
		return swapFailure(L, "transfer prepared but reservation changed");
	}
	callCore(L, "get_meta", {chest}, 1);
	const int metadata = absolute_index(L, -1);
	if (!callObjectMethod(L, metadata, "get_inventory", 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "stockpile unavailable");
	}
	const int inventory = absolute_index(L, -1);
	lua_pushliteral(L, "main");
	lua_pushvalue(L, 6);
	if (!callObjectMethodWithTwoArguments(L, inventory, "get_stack", -2, -1, 1) ||
			lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "stockpile unavailable");
	}
	const int actual_stack = absolute_index(L, -1);
	if (!callObjectMethod(L, actual_stack, "to_string", 1) ||
			!lua_rawequal(L, before, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "transfer prepared but source changed");
	}
	lua_pop(L, 4);
	lua_pushliteral(L, "main");
	lua_pushvalue(L, 6);
	if (!callObjectMethodWithThreeArguments(
				L, inventory, "set_stack", -2, -1, source, 0)) {
		lua_settop(L, base);
		return swapFailure(L, "stockpile unavailable");
	}
	lua_pop(L, 2);
	lua_pushliteral(L, "committed");
	lua_setfield(L, transfer, "phase");
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, carried);
	lua_setfield(L, -2, "carried");
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	callCore(L, "native_village_store_set_resident_fields", {1, 2, -1}, 1);
	const bool committed_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!committed_saved) {
		lua_settop(L, base);
		return swapFailure(L, "pickup applied but committed transfer could not be saved");
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	lua_pushnumber(L, sequence);
	return 2;
}

int l_native_village_equip_carried_tool(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_objlen(L, 3) > 64)
		return swapFailure(L, "invalid actor");
	const int api = lua_upvalueindex(1);
	if (!callCore(L, "native_village_store_resident", {1, 2}, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "unknown resident");
	}
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool has_transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_transfer) {
		lua_settop(L, base);
		return swapFailure(L, "unreconciled transfer");
	}
	if (!callApi(L, api, "get_active_resident", {1, 2}, 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not active");
	}
	const int object = absolute_index(L, -1);
	if (!callObjectMethod(L, object, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not active");
	}
	const int position = absolute_index(L, -1);
	if (!callApi(L, api, "is_safe_node_position", {position}, 1) ||
			!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident outside node API range");
	}
	lua_pop(L, 1);
	if (!callCore(L, "is_protected", {position, 3}, 1) || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is protected");
	}
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	if (!lua_isstring(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, -2);
	lua_call(L, 1, 1);
	const int carried = absolute_index(L, -1);
	if (!callObjectMethod(L, carried, "is_empty", 1) || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not carrying one tool");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, carried, "get_count", 1) || !lua_isnumber(L, -1) ||
			lua_tonumber(L, -1) != 1) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not carrying one tool");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, carried, "get_name", 1)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not carrying one tool");
	}
	const int item_name = absolute_index(L, -1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	lua_pushvalue(L, item_name);
	lua_gettable(L, -2);
	const int definition = absolute_index(L, -1);
	if (!lua_istable(L, definition)) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not carrying one tool");
	}
	lua_getfield(L, definition, "type");
	const bool is_tool = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "tool";
	lua_pop(L, 1);
	if (!is_tool) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not carrying one tool");
	}
	if (!callObjectMethod(L, object, "get_wielded_item", 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "wield slot is occupied");
	}
	const int wielded = absolute_index(L, -1);
	if (!callObjectMethod(L, wielded, "is_empty", 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "wield slot is occupied");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, carried, "to_string", 1) || lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return swapFailure(L, "resident is not carrying one tool");
	}
	const int tool = absolute_index(L, -1);
	lua_pushliteral(L, "next_transfer");
	callCore(L, "native_village_store_field", {1, -1}, 1);
	lua_remove(L, -2);
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 1);
	}
	const lua_Number sequence = lua_tonumber(L, -1);
	if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(sequence) || sequence < 1 ||
			sequence > 2147483647 || std::floor(sequence) != sequence) {
		lua_settop(L, base);
		return swapFailure(L, "transfer id limit reached");
	}
	const int sequence_index = absolute_index(L, -1);
	lua_createtable(L, 0, 9);
	const int transfer = absolute_index(L, -1);
	lua_pushvalue(L, sequence_index);
	lua_setfield(L, transfer, "id");
	lua_pushliteral(L, "wield");
	lua_setfield(L, transfer, "kind");
	lua_pushvalue(L, 4);
	lua_setfield(L, transfer, "job_id");
	lua_pushliteral(L, "prepared");
	lua_setfield(L, transfer, "phase");
	lua_pushvalue(L, 3);
	lua_setfield(L, transfer, "actor");
	lua_pushliteral(L, "");
	lua_setfield(L, transfer, "before");
	lua_pushvalue(L, tool);
	lua_setfield(L, transfer, "after");
	lua_pushvalue(L, tool);
	lua_setfield(L, transfer, "carried_before");
	lua_pushliteral(L, "");
	lua_setfield(L, transfer, "carried_after");
	lua_createtable(L, 0, 1);
	lua_pushnumber(L, sequence + 1);
	lua_setfield(L, -2, "next_transfer");
	callCore(L, "native_village_store_set_village_fields", {1, -1}, 1);
	const bool sequence_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!sequence_saved) {
		lua_settop(L, base);
		return swapFailure(L, "could not save tool transfer");
	}
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	callCore(L, "native_village_store_set_resident_fields", {1, 2, -1}, 1);
	const bool transfer_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!transfer_saved) {
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, sequence_index);
		lua_setfield(L, -2, "next_transfer");
		callCore(L, "native_village_store_set_village_fields", {1, -1}, 0);
		lua_settop(L, base);
		return swapFailure(L, "could not save tool transfer");
	}
	if (!callApi(L, api, "get_active_resident", {1, 2}, 1) ||
			!lua_rawequal(L, object, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "tool transfer prepared but resident changed");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, object, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "tool transfer prepared but resident changed");
	}
	const int current_position = absolute_index(L, -1);
	if (!callApi(L, api, "is_safe_node_position", {current_position}, 1) ||
			!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "tool transfer prepared but resident changed");
	}
	lua_pop(L, 1);
	if (!callCore(L, "is_protected", {current_position, 3}, 1) || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "tool transfer prepared but resident changed");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, object, "get_wielded_item", 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "tool transfer prepared but resident changed");
	}
	const int current_wielded = absolute_index(L, -1);
	if (!callObjectMethod(L, current_wielded, "is_empty", 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "tool transfer prepared but resident changed");
	}
	lua_pop(L, 1);
	lua_getfield(L, object, "set_wielded_item");
	lua_pushvalue(L, object);
	lua_pushvalue(L, carried);
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return swapFailure(L, "tool transfer rejected");
	}
	lua_pop(L, 1);
	lua_pushliteral(L, "committed");
	lua_setfield(L, transfer, "phase");
	lua_createtable(L, 0, 2);
	lua_pushliteral(L, "");
	lua_setfield(L, -2, "carried");
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	callCore(L, "native_village_store_set_resident_fields", {1, 2, -1}, 1);
	const bool committed_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!committed_saved) {
		lua_settop(L, base);
		return swapFailure(L, "tool transfer applied but commit could not be saved");
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	lua_pushnumber(L, sequence);
	return 2;
}

int l_native_village_reconcile_carry_transfer(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING)
		return transferFailure(L, "no transfer");
	if (!callCore(L, "native_village_store_resident", {1, 2}, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return transferFailure(L, "no transfer");
	}
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return transferFailure(L, "no transfer");
	}
	const int transfer = absolute_index(L, -1);
	lua_getfield(L, transfer, "kind");
	const bool dropped = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "dropped";
	const bool wield = lua_type(L, -1) == LUA_TSTRING &&
					   (std::string_view(lua_tostring(L, -1)) == "wield" ||
							   std::string_view(lua_tostring(L, -1)) == "wield_swap");
	lua_pop(L, 1);
	if (dropped) {
		lua_settop(L, base);
		return transferFailure(L, "dropped-item transfer needs its source");
	}
	if (wield) {
		lua_settop(L, base);
		return transferFailure(L, "wield transfer needs its resident");
	}
	const int api = lua_upvalueindex(1);
	if (!callApi(L, api, "get_stockpile", {1, 3}, 2) || !lua_istable(L, -2)) {
		const char *message = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1)
															 : "stockpile unavailable";
		std::string error(message);
		lua_settop(L, base);
		return transferFailure(L, error.c_str());
	}
	const int stacks = absolute_index(L, -2);
	lua_getfield(L, transfer, "index");
	const lua_Number slot_number = lua_tonumber(L, -1);
	lua_pop(L, 1);
	const bool valid_slot = std::isfinite(slot_number) && slot_number >= 1 &&
							slot_number <= 32 && std::floor(slot_number) == slot_number;
	if (valid_slot)
		lua_rawgeti(L, stacks, static_cast<int>(slot_number));
	else
		lua_pushnil(L);
	const int source = absolute_index(L, -1);
	lua_getfield(L, resident, "carried");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int carried = absolute_index(L, -1);
	lua_getfield(L, transfer, "phase");
	const bool prepared = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "prepared";
	const bool committed = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "committed";
	lua_pop(L, 1);
	const bool source_before = stringFieldEquals(L, transfer, "before", source);
	const bool carried_before = stringFieldEquals(L, transfer, "carried_before", carried);
	if (prepared && source_before && carried_before) {
		if (!clearTransfer(L, 1, 2)) {
			lua_settop(L, base);
			return transferFailure(L, "could not save aborted transfer");
		}
		lua_settop(L, base);
		lua_pushliteral(L, "aborted");
		return 1;
	}
	bool source_after = stringFieldEquals(L, transfer, "after", source);
	const bool carried_after = stringFieldEquals(L, transfer, "carried_after", carried);
	if (committed && source_before && carried_after && !source_after && valid_slot) {
		// The resident journal can reach durable storage before the mapblock
		// containing the stockpile. Replay only the exact recorded old slot;
		// an independently changed slot remains a conflict.
		lua_pushliteral(L, "stockpile");
		if (!callCore(L, "native_village_store_field", {1, -1}, 1) ||
				!lua_istable(L, -1)) {
			lua_settop(L, base);
			return transferFailure(L, "stockpile unavailable for transfer replay");
		}
		const int chest = absolute_index(L, -1);
		if (!callCore(L, "get_meta", {chest}, 1) ||
				!callObjectMethod(L, -1, "get_inventory", 1) || lua_isnil(L, -1)) {
			lua_settop(L, base);
			return transferFailure(L, "stockpile unavailable for transfer replay");
		}
		const int inventory = absolute_index(L, -1);
		lua_pushliteral(L, "main");
		const int list = absolute_index(L, -1);
		lua_pushinteger(L, static_cast<int>(slot_number));
		const int slot = absolute_index(L, -1);
		if (!callObjectMethodWithTwoArguments(L, inventory, "get_stack", list, slot, 1) ||
				!callObjectMethod(L, -1, "to_string", 1) ||
				!lua_rawequal(L, source, -1)) {
			lua_settop(L, base);
			return transferFailure(L, "transfer source changed during replay");
		}
		lua_getfield(L, transfer, "after");
		const int after = absolute_index(L, -1);
		if (lua_type(L, after) != LUA_TSTRING ||
				!callObjectMethodWithThreeArguments(
						L, inventory, "set_stack", list, slot, after, 1) ||
				!lua_toboolean(L, -1)) {
			lua_settop(L, base);
			return transferFailure(L, "could not replay transfer source");
		}
		source_after = true;
	}
	if (!source_after ||
			!((prepared && carried_before) || (committed && carried_after))) {
		lua_settop(L, base);
		return transferFailure(L, "transfer conflict");
	}
	lua_pushliteral(L, "committed");
	lua_setfield(L, transfer, "phase");
	lua_getfield(L, transfer, "perimeter_retirement_receipt");
	const bool has_receipt = lua_toboolean(L, -1);
	const int receipt = absolute_index(L, -1);
	if (has_receipt) {
		if (!callCore(
					L, "native_village_store_mark_perimeter_salvage", {1, receipt}, 1) ||
				!lua_toboolean(L, -1)) {
			lua_settop(L, base);
			return transferFailure(L, "perimeter salvage receipt conflict");
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, transfer, "carried_after");
	const bool returning_empty = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0;
	lua_pop(L, 1);
	if (returning_empty) {
		lua_getfield(L, transfer, "carried_before");
		const int carried_before_stack = absolute_index(L, -1);
		lua_getfield(L, transfer, "job_id");
		const int job_id = absolute_index(L, -1);
		if (!callCore(L, "native_village_store_clear_returned_planting",
					{1, 2, carried_before_stack, job_id}, 1) ||
				!lua_toboolean(L, -1)) {
			lua_settop(L, base);
			return transferFailure(L, "could not clear returned planting");
		}
		lua_pop(L, 3);
	}
	lua_getfield(L, transfer, "carried_after");
	const int carried_after_stack = absolute_index(L, -1);
	pushNativeFunction(L, "native_village_store_set_resident_fields");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, carried_after_stack);
	lua_setfield(L, -2, "carried");
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	lua_call(L, 3, 1);
	const bool saved = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!saved) {
		lua_settop(L, base);
		return transferFailure(L, "could not save reconciled transfer");
	}
	if (lua_toboolean(L, 4) && !clearTransfer(L, 1, 2)) {
		lua_settop(L, base);
		return transferFailure(L, "could not acknowledge transfer");
	}
	lua_settop(L, base);
	lua_pushliteral(L, "committed");
	return 1;
}

bool clearTransfer(lua_State *L, int village, int resident)
{
	pushNativeFunction(L, "native_village_store_clear_resident_fields");
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	lua_createtable(L, 1, 0);
	lua_pushliteral(L, "transfer");
	lua_rawseti(L, -2, 1);
	lua_call(L, 3, 1);
	const bool cleared = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return cleared;
}

bool saveTransfer(
		lua_State *L, int village, int resident, int transfer, bool save_carried)
{
	pushNativeFunction(L, "native_village_store_set_resident_fields");
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	lua_createtable(L, 0, save_carried ? 2 : 1);
	if (save_carried) {
		lua_getfield(L, transfer, "carried_after");
		lua_setfield(L, -2, "carried");
	}
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	lua_call(L, 3, 1);
	const bool saved = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return saved;
}

int l_native_village_reconcile_wield_transfer(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING)
		return transferFailure(L, "invalid actor");
	pushNativeFunction(L, "native_village_store_resident");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return transferFailure(L, "no wield transfer");
	}
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "transfer");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return transferFailure(L, "no wield transfer");
	}
	const int transfer = absolute_index(L, -1);
	lua_getfield(L, transfer, "kind");
	const bool is_wield = lua_type(L, -1) == LUA_TSTRING &&
						  (std::string_view(lua_tostring(L, -1)) == "wield" ||
								  std::string_view(lua_tostring(L, -1)) == "wield_swap");
	lua_pop(L, 1);
	if (!is_wield) {
		lua_settop(L, base);
		return transferFailure(L, "no wield transfer");
	}
	if (!stringFieldEquals(L, transfer, "actor", 3)) {
		lua_settop(L, base);
		return transferFailure(L, "invalid actor");
	}
	const int api = lua_upvalueindex(1);
	lua_getfield(L, api, "get_active_resident");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 2, 1);
	if (lua_isnil(L, -1)) {
		lua_settop(L, base);
		return transferFailure(L, "resident is not active");
	}
	const int object = absolute_index(L, -1);
	if (!callObjectMethod(L, object, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return transferFailure(L, "resident is not active");
	}
	const int position = absolute_index(L, -1);
	lua_getfield(L, api, "is_safe_node_position");
	lua_pushvalue(L, position);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return transferFailure(L, "resident outside node API range");
	}
	lua_pop(L, 1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	lua_remove(L, -2);
	lua_pushvalue(L, position);
	lua_pushvalue(L, 3);
	lua_call(L, 2, 1);
	if (lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return transferFailure(L, "resident is protected");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, object, "get_wielded_item", 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return transferFailure(L, "resident wield item is unavailable");
	}
	const int item = absolute_index(L, -1);
	if (!callObjectMethod(L, item, "to_string", 1) || lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return transferFailure(L, "resident wield item is unavailable");
	}
	const int wield = absolute_index(L, -1);
	lua_getfield(L, resident, "carried");
	if (!lua_isstring(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int carried = absolute_index(L, -1);
	lua_getfield(L, transfer, "kind");
	const bool is_swap = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "wield_swap";
	lua_pop(L, 1);
	lua_getfield(L, transfer, "phase");
	const bool prepared = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "prepared";
	const bool committed = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "committed";
	lua_pop(L, 1);
	if (is_swap) {
		lua_getfield(L, transfer, "index");
		const lua_Number slot_number = lua_tonumber(L, -1);
		const bool valid_slot = lua_type(L, -1) == LUA_TNUMBER &&
								std::isfinite(slot_number) && slot_number >= 1 &&
								slot_number <= 8 &&
								std::floor(slot_number) == slot_number;
		lua_pop(L, 1);
		if (!valid_slot) {
			lua_settop(L, base);
			return transferFailure(L, "invalid inventory slot in wield swap");
		}
		const int slot = static_cast<int>(slot_number);
		lua_getfield(L, resident, "inventory");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		const int inventory = absolute_index(L, -1);
		lua_rawgeti(L, inventory, slot);
		if (!lua_isstring(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "");
		}
		const int inventory_value = absolute_index(L, -1);
		const bool before_matches = stringFieldEquals(L, transfer, "before", wield);
		const bool inventory_before =
				stringFieldEquals(L, transfer, "inventory_before", inventory_value);
		const bool carried_before =
				stringFieldEquals(L, transfer, "carried_before", carried);
		if (prepared && before_matches && inventory_before && carried_before) {
			if (!clearTransfer(L, 1, 2)) {
				lua_settop(L, base);
				return transferFailure(L, "could not abort wield swap");
			}
			lua_settop(L, base);
			lua_pushliteral(L, "aborted");
			return 1;
		}
		const bool after_matches = stringFieldEquals(L, transfer, "after", wield);
		const bool inventory_after =
				stringFieldEquals(L, transfer, "inventory_after", inventory_value);
		if (after_matches && carried_before && (inventory_before || inventory_after)) {
			lua_getfield(L, transfer, "inventory_after");
			lua_rawseti(L, inventory, slot);
			lua_pushliteral(L, "committed");
			lua_setfield(L, transfer, "phase");
			pushNativeFunction(L, "native_village_store_set_resident_fields");
			lua_pushvalue(L, 1);
			lua_pushvalue(L, 2);
			lua_createtable(L, 0, 2);
			lua_pushvalue(L, inventory);
			lua_setfield(L, -2, "inventory");
			lua_pushvalue(L, transfer);
			lua_setfield(L, -2, "transfer");
			lua_call(L, 3, 1);
			const bool saved = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (!saved || (lua_toboolean(L, 4) && !clearTransfer(L, 1, 2))) {
				lua_settop(L, base);
				return transferFailure(L, "could not reconcile wield swap");
			}
			lua_settop(L, base);
			lua_pushliteral(L, "committed");
			return 1;
		}
		lua_settop(L, base);
		return transferFailure(L, "wield swap conflict");
	}
	const bool before_matches = stringFieldEquals(L, transfer, "before", wield);
	const bool carried_before = stringFieldEquals(L, transfer, "carried_before", carried);
	if (prepared && before_matches && carried_before) {
		if (!clearTransfer(L, 1, 2)) {
			lua_settop(L, base);
			return transferFailure(L, "could not save aborted tool transfer");
		}
		lua_settop(L, base);
		lua_pushliteral(L, "aborted");
		return 1;
	}
	const bool after_matches = stringFieldEquals(L, transfer, "after", wield);
	const bool carried_after = stringFieldEquals(L, transfer, "carried_after", carried);
	if (after_matches && ((prepared && carried_before) || (committed && carried_after))) {
		lua_getfield(L, transfer, "carried_after");
		lua_pushvalue(L, -1);
		lua_setfield(L, resident, "carried");
		lua_pop(L, 1);
		lua_pushliteral(L, "committed");
		lua_setfield(L, transfer, "phase");
		if (!saveTransfer(L, 1, 2, transfer, true)) {
			lua_settop(L, base);
			return transferFailure(L, "could not save reconciled tool transfer");
		}
		if (lua_toboolean(L, 4) && !clearTransfer(L, 1, 2)) {
			lua_settop(L, base);
			return transferFailure(L, "could not save reconciled tool transfer");
		}
		lua_settop(L, base);
		lua_pushliteral(L, "committed");
		return 1;
	}
	lua_settop(L, base);
	return transferFailure(L, "tool transfer conflict");
}
} // namespace

int ModApiFmMob::l_native_village_register_resident_inventory_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushinteger(L, 8);
	lua_setfield(L, 1, "resident_inventory_size");
	const lua_CFunction dispatch = l_native_village_resident_inventory_api_dispatch;
	pushApiClosure(L, 1, "resident_inventory_deliverable_count", "query:count", dispatch);
	pushApiClosure(L, 1, "resident_inventory_summary", "query:summary", dispatch);
	pushApiClosure(L, 1, "resident_inventory_delivery_available",
			"query:delivery_available", dispatch);
	pushApiClosure(
			L, 1, "resident_inventory_has_free_slot", "query:has_free_slot", dispatch);
	pushApiClosure(
			L, 1, "resident_inventory_quarry_batch_full", "query:quarry_full", dispatch);
	pushApiClosure(L, 1, "resident_inventory_item_count", "query:item_count", dispatch);
	pushApiClosure(L, 1, "resident_inventory_item_counts", "query:item_counts", dispatch);
	pushApiClosure(L, 1, "resident_inventory_can_store", "query:can_store", dispatch);
	pushApiClosure(L, 1, "stow_resident_carry", "stow:job", dispatch);
	pushApiClosure(L, 1, "stow_idle_resident_carry", "stow:idle", dispatch);
	pushApiClosure(L, 1, "take_resident_inventory_item", "take", dispatch);
	pushApiClosure(L, 1, "stow_harvest", "stow:harvest", dispatch);
	pushApiClosure(
			L, 1, "resident_inventory_pending_delivery_count", "pending_count", dispatch);
	pushApiClosure(L, 1, "stage_inventory_delivery", "stage", dispatch);
	pushNativeFunction(L, "native_village_flush_resident_death_drops");
	lua_setfield(L, 1, "flush_resident_death_drops");
	pushNativeFunction(L, "native_village_store_resident_carry");
	lua_setfield(L, 1, "get_resident_carry");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_reconcile_wield_transfer, 1);
	lua_setfield(L, 1, "reconcile_wield_transfer");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_swap_wield_inventory_slot, 1);
	lua_setfield(L, 1, "swap_wield_inventory_slot");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_pickup_reserved_slot, 1);
	lua_setfield(L, 1, "pickup_reserved_slot");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_equip_carried_tool, 1);
	lua_setfield(L, 1, "equip_carried_tool");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_reconcile_carry_transfer, 1);
	lua_setfield(L, 1, "reconcile_carry_transfer");
	return 0;
}

int ModApiFmMob::l_native_village_resident_inventory_api_dispatch(lua_State *L)
{
	const int argument_count = lua_gettop(L);
	const char *action = luaL_checkstring(L, lua_upvalueindex(1));
	const int api = lua_upvalueindex(2);
	const auto push_arguments = [L, argument_count]() {
		for (int index = 1; index <= argument_count; ++index)
			lua_pushvalue(L, index);
	};

	if (std::strncmp(action, "query:", 6) == 0) {
		pushNativeFunction(L, "native_village_resident_inventory_query");
		lua_pushstring(L, action + 6);
		push_arguments();
		const bool needs_api = std::strcmp(action + 6, "delivery_available") == 0;
		if (needs_api)
			lua_pushvalue(L, api);
		lua_call(L, argument_count + 1 + (needs_api ? 1 : 0), LUA_MULTRET);
		return lua_gettop(L) - argument_count;
	}

	if (std::strcmp(action, "stow:job") == 0 ||
			std::strcmp(action, "stow:harvest") == 0) {
		pushNativeFunction(L, "native_village_resident_inventory_stow");
		push_arguments();
		lua_pushvalue(L, api);
		lua_pushstring(L, action + 5);
		lua_call(L, argument_count + 2, LUA_MULTRET);
		return lua_gettop(L) - argument_count;
	}
	if (std::strcmp(action, "stow:idle") == 0) {
		pushNativeFunction(L, "native_village_resident_inventory_stow");
		push_arguments();
		lua_pushnil(L);
		lua_pushvalue(L, api);
		lua_pushliteral(L, "idle");
		lua_call(L, 5, LUA_MULTRET);
		return lua_gettop(L) - argument_count;
	}
	if (std::strcmp(action, "take") == 0) {
		pushNativeFunction(L, "native_village_resident_inventory_take");
		push_arguments();
		lua_pushvalue(L, api);
		lua_call(L, argument_count + 1, LUA_MULTRET);
		return lua_gettop(L) - argument_count;
	}
	if (std::strcmp(action, "pending_count") == 0) {
		pushNativeFunction(L, "native_village_resident_inventory_pending_count");
		push_arguments();
		lua_pushvalue(L, api);
		lua_call(L, argument_count + 1, LUA_MULTRET);
		return lua_gettop(L) - argument_count;
	}
	if (std::strcmp(action, "stage") == 0) {
		pushNativeFunction(L, "native_village_resident_inventory_stage");
		push_arguments();
		lua_pushvalue(L, api);
		lua_call(L, argument_count + 1, LUA_MULTRET);
		return lua_gettop(L) - argument_count;
	}
	return luaL_error(L, "unknown resident inventory API action %s", action);
}
