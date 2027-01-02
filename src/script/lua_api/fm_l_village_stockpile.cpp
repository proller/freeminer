// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

namespace
{
using namespace FmVillageLua;

std::unordered_map<lua_State *, int> g_stockpile_reservations;

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

int callCoreAll(lua_State *L, const char *name, std::initializer_list<int> arguments)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	const int call_top = lua_gettop(L);
	const int arg_count = static_cast<int>(arguments.size());
	lua_call(L, arg_count, LUA_MULTRET);
	return lua_gettop(L) - call_top + 1 + arg_count;
}

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

std::string stringValue(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TSTRING)
		return std::string();
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	return text ? std::string(text, length) : std::string();
}

std::string fieldText(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	std::string text = luaValueString(L, -1);
	lua_pop(L, 1);
	return text;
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

int pushNilString(lua_State *L, const std::string &message)
{
	lua_pushnil(L);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int pushFalseString(lua_State *L, const std::string &message)
{
	lua_pushboolean(L, 0);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

bool sameCell(lua_State *L, int first, int second)
{
	if (!lua_toboolean(L, first) || !lua_toboolean(L, second) || !lua_istable(L, first) ||
			!lua_istable(L, second))
		return false;
	return fieldEqualsField(L, first, "x", second, "x") &&
		   fieldEqualsField(L, first, "y", second, "y") &&
		   fieldEqualsField(L, first, "z", second, "z");
}

bool stringIsItemName(const std::string &name)
{
	if (name.empty() || name.size() > 128)
		return false;
	const std::size_t colon = name.find(':');
	if (colon == std::string::npos || colon == 0 || colon + 1 >= name.size())
		return false;
	if (name.find(':', colon + 1) != std::string::npos)
		return false;
	auto validPart = [](const std::string &part) {
		for (unsigned char c : part) {
			if (!std::isalnum(c) && c != '_' && c != '-')
				return false;
		}
		return !part.empty();
	};
	return validPart(name.substr(0, colon)) && validPart(name.substr(colon + 1));
}

void pushReservationsRoot(lua_State *L)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, g_stockpile_reservations[L]);
}

int activeReservations(lua_State *L, int api, int village_id, int snapshot)
{
	pushReservationsRoot(L);
	const int root = absoluteIndex(L, -1);
	lua_pushvalue(L, village_id);
	lua_gettable(L, root);
	int entries = 0;
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		entries = absoluteIndex(L, -1);
	} else {
		lua_pop(L, 1);
		lua_newtable(L);
		entries = absoluteIndex(L, -1);
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, entries);
		lua_settable(L, root);
	}
	const int snapshot_index = snapshot ? absoluteIndex(L, snapshot) : 0;
	lua_createtable(L, 0, 0);
	const int removals = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, entries) != 0) {
		const int value_top = lua_gettop(L);
		const int job_id = absoluteIndex(L, value_top - 1);
		const int reservation = absoluteIndex(L, value_top);
		bool valid = false;
		if (lua_istable(L, reservation)) {
			lua_getfield(L, reservation, "resident");
			const int resident = absoluteIndex(L, -1);
			lua_getfield(L, reservation, "token");
			const int token = absoluteIndex(L, -1);
			valid = apiCallTruthy(
					L, api, "has_job_lease", {village_id, resident, job_id, token});
			if (valid && snapshot_index) {
				lua_getfield(L, reservation, "slots");
				if (lua_istable(L, -1)) {
					const int slots = absoluteIndex(L, -1);
					lua_pushnil(L);
					while (lua_next(L, slots) != 0) {
						const int slot_top = lua_gettop(L);
						const int index = absoluteIndex(L, slot_top - 1);
						const int entry = absoluteIndex(L, slot_top);
						bool matches = false;
						if (lua_istable(L, entry)) {
							lua_getfield(L, entry, "stack");
							lua_pushvalue(L, index);
							lua_gettable(L, snapshot_index);
							matches = luaValuesEqual(L, -1, -2);
							lua_pop(L, 2);
						}
						lua_settop(L, slot_top - 1);
						if (!matches) {
							valid = false;
							break;
						}
					}
				}
				lua_pop(L, 1); // slots
			}
		}
		if (!valid) {
			lua_pushvalue(L, job_id);
			rawArrayAppend(L, removals, -1);
			lua_pop(L, 1);
		}
		lua_settop(L, value_top - 1);
	}
	for (std::size_t index = 1, count = lua_objlen(L, removals); index <= count;
			++index) {
		lua_rawgeti(L, removals, static_cast<lua_Integer>(index));
		lua_pushvalue(L, -1);
		lua_pushnil(L);
		lua_settable(L, entries);
		lua_pop(L, 1);
	}
	lua_pushvalue(L, entries);
	return absoluteIndex(L, -1);
}

int pushPendingSlots(lua_State *L, int village_id, int except_resident, int except_job)
{
	callCoreResults(L, "native_village_store_stock_pending_slots",
			{village_id, except_resident, except_job}, 3);
	return absoluteIndex(L, -3);
}

bool slotLocked(lua_State *L, int api, int pos, int listname, int index)
{
	if (lua_type(L, listname) != LUA_TSTRING || stringValue(L, listname) != "main")
		return false;
	callCoreResults(L, "get_meta", {pos}, 1);
	const int meta = absoluteIndex(L, -1);
	if (!lua_istable(L, meta) && !lua_toboolean(L, meta))
		return false;
	lua_pushliteral(L, "village_id");
	const int key = absoluteIndex(L, -1);
	if (!callMethod(L, meta, "get_string", {key}, 1))
		lua_pushnil(L);
	if (lua_type(L, -1) == LUA_TSTRING && stringValue(L, -1).empty())
		return false;
	if (lua_isnil(L, -1))
		return false;
	const int village_id = absoluteIndex(L, -1);
	lua_pushnil(L);
	const int nil_index = absoluteIndex(L, -1);
	const int pending = pushPendingSlots(L, village_id, nil_index, nil_index);
	if (lua_istable(L, pending)) {
		lua_pushvalue(L, index);
		lua_gettable(L, pending);
		if (lua_toboolean(L, -1))
			return true;
	}
	if (!callMethod(L, meta, "get_inventory", {}, 1))
		return false;
	const int inventory = absoluteIndex(L, -1);
	lua_createtable(L, 32, 0);
	const int snapshot = absoluteIndex(L, -1);
	for (int slot = 1; slot <= 32; ++slot) {
		lua_pushliteral(L, "main");
		const int list = absoluteIndex(L, -1);
		lua_pushnumber(L, slot);
		const int slot_index = absoluteIndex(L, -1);
		if (!callMethod(L, inventory, "get_stack", {list, slot_index}, 1))
			lua_pushnil(L);
		const int stack = absoluteIndex(L, -1);
		if (!callMethod(L, stack, "to_string", {}, 1))
			lua_pushnil(L);
		lua_rawseti(L, snapshot, slot);
	}
	const int entries = activeReservations(L, api, village_id, snapshot);
	lua_pushnil(L);
	while (lua_next(L, entries) != 0) {
		const int value_top = lua_gettop(L);
		const int reservation = absoluteIndex(L, value_top);
		bool locked = false;
		if (lua_istable(L, reservation)) {
			lua_getfield(L, reservation, "slots");
			if (lua_istable(L, -1)) {
				const int slots = absoluteIndex(L, -1);
				lua_pushvalue(L, index);
				lua_gettable(L, slots);
				locked = lua_toboolean(L, -1) != 0;
			}
		}
		lua_settop(L, value_top - 1);
		if (locked)
			return true;
	}
	return false;
}

bool playerName(lua_State *L, int player, int *out_name)
{
	if (!lua_toboolean(L, player))
		return false;
	lua_getfield(L, player, "is_player");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, player);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool is_player = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!is_player)
		return false;
	lua_getfield(L, player, "get_player_name");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	*out_name = absoluteIndex(L, -1);
	return true;
}

bool permitted(lua_State *L, int pos, int player)
{
	int name = 0;
	if (!playerName(L, player, &name))
		return false;
	if (!hasCoreFunction(L, "is_protected"))
		return true;
	callCoreResults(L, "is_protected", {pos, name}, 1);
	const bool protected_pos = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return !protected_pos;
}

int stockpileOnConstruct(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	const int pos = 1;
	callCoreResults(L, "get_meta", {pos}, 1);
	const int meta = absoluteIndex(L, -1);
	if (!callMethod(L, meta, "get_inventory", {}, 1))
		return 0;
	const int inventory = absoluteIndex(L, -1);
	lua_pushliteral(L, "main");
	const int list = absoluteIndex(L, -1);
	lua_pushnumber(L, 32);
	const int size = absoluteIndex(L, -1);
	callMethod(L, inventory, "set_size", {list, size}, 0);
	lua_pushliteral(L, "formspec");
	const int formspec_key = absoluteIndex(L, -1);
	lua_pushliteral(L,
			"size[8,9]list[current_name;main;0,0;8,4;]list[current_player;main;0,5;8,4;]listring[]");
	const int formspec = absoluteIndex(L, -1);
	callMethod(L, meta, "set_string", {formspec_key, formspec}, 0);
	lua_pushliteral(L, "village_id");
	const int vid_key = absoluteIndex(L, -1);
	if (!callMethod(L, meta, "get_string", {vid_key}, 1))
		lua_pushnil(L);
	const std::string village_id =
			lua_toboolean(L, -1) ? stringValue(L, -1) : std::string();
	const std::string infotext =
			village_id.empty() ? "Village Stockpile" : "Village Stockpile: " + village_id;
	lua_pushliteral(L, "infotext");
	const int info_key = absoluteIndex(L, -1);
	lua_pushlstring(L, infotext.data(), infotext.size());
	const int info_value = absoluteIndex(L, -1);
	callMethod(L, meta, "set_string", {info_key, info_value}, 0);
	return 0;
}

int stockpileCanDig(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	if (!permitted(L, 1, 2)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	callCoreResults(L, "get_meta", {1}, 1);
	const int meta = absoluteIndex(L, -1);
	if (!callMethod(L, meta, "get_inventory", {}, 1)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const int inventory = absoluteIndex(L, -1);
	lua_pushliteral(L, "main");
	const int list = absoluteIndex(L, -1);
	const bool empty = callMethod(L, inventory, "is_empty", {list}, 1)
							   ? lua_toboolean(L, -1) != 0
							   : false;
	lua_pushboolean(L, empty ? 1 : 0);
	return 1;
}

int inventoryPutOrTake(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	const bool allowed = permitted(L, 1, 5) && !slotLocked(L, api, 1, 2, 3);
	if (!allowed) {
		lua_pushnumber(L, 0);
		return 1;
	}
	if (!callMethod(L, 4, "get_count", {}, 1))
		lua_pushnumber(L, 0);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
	}
	return 1;
}

int inventoryMove(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 7)
		lua_settop(L, 7);
	const bool allowed = permitted(L, 1, 7) && !slotLocked(L, api, 1, 2, 3) &&
						 !slotLocked(L, api, 1, 4, 5);
	if (!allowed) {
		lua_pushnumber(L, 0);
		return 1;
	}
	lua_pushvalue(L, 6);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnumber(L, 0);
	}
	return 1;
}

int targetInRange(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	callCoreResults(L, "native_village_stockpile_target_in_range", {1, 2}, 1);
	return 1;
}

bool acceptedCandidate(lua_State *L, int api, int stockpile, int excluded, int candidate)
{
	if (!apiCallTruthy(L, api, "stockpile_target_in_range", {stockpile, candidate}))
		return false;
	if (lua_toboolean(L, excluded) && sameCell(L, candidate, excluded))
		return false;
	if (hasCoreFunction(L, "is_protected")) {
		lua_pushliteral(L, "");
		const int empty = absoluteIndex(L, -1);
		callCoreResults(L, "is_protected", {candidate, empty}, 1);
		const bool protected_pos = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (protected_pos)
			return false;
	}
	if (!hasCoreFunction(L, "line_of_sight"))
		return true;
	if (!hasApiFunction(L, api, "line_to_node_clear"))
		return true;
	return apiCallTruthy(L, api, "line_to_node_clear", {candidate, stockpile});
}

int acceptedStockpileCallback(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int stockpile = lua_upvalueindex(2);
	const int excluded = lua_upvalueindex(3);
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	const bool ok = acceptedCandidate(L, api, stockpile, excluded, 1);
	lua_pushboolean(L, ok ? 1 : 0);
	return 1;
}

int findStockpileStanding(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 4)
		lua_settop(L, 4);
	const int stockpile = 1;
	const int actor = 2;
	const int origin = 3;
	const int excluded = 4;
	if (lua_toboolean(L, origin) && hasApiFunction(L, api, "find_reachable_standing")) {
		lua_getfield(L, api, "find_reachable_standing");
		lua_pushvalue(L, origin);
		lua_pushvalue(L, stockpile);
		lua_pushvalue(L, actor);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushvalue(L, api);
		lua_pushvalue(L, stockpile);
		lua_pushvalue(L, excluded);
		lua_pushcclosure(L, acceptedStockpileCallback, 3);
		lua_pushnumber(L, 1);
		lua_pushnumber(L, 1);
		lua_pushnumber(L, 8);
		lua_call(L, 9, 1);
		if (lua_toboolean(L, -1))
			return 1;
		lua_pop(L, 1);
	}
	if (hasApiFunction(L, api, "find_standing_candidates")) {
		lua_pushvalue(L, stockpile);
		lua_pushvalue(L, actor);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnumber(L, 4);
		callApiResults(L, api, "find_standing_candidates", {-5, -4, -3, -2, -1}, 1);
		const int candidates = absoluteIndex(L, -1);
		if (lua_istable(L, candidates)) {
			for (std::size_t index = 1, count = lua_objlen(L, candidates); index <= count;
					++index) {
				lua_rawgeti(L, candidates, static_cast<lua_Integer>(index));
				const int candidate = absoluteIndex(L, -1);
				if (acceptedCandidate(L, api, stockpile, excluded, candidate)) {
					lua_pushvalue(L, candidate);
					return 1;
				}
				lua_pop(L, 1);
			}
		}
	}
	if (hasApiFunction(L, api, "find_standing")) {
		callApiResults(L, api, "find_standing", {stockpile, actor}, 1);
		if (lua_toboolean(L, -1)) {
			const int standing = absoluteIndex(L, -1);
			if (acceptedCandidate(L, api, stockpile, excluded, standing)) {
				lua_pushvalue(L, standing);
				return 1;
			}
		}
	}
	lua_pushnil(L);
	return 1;
}

int refreshStockStanding(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int travel = 1;
	const int object = 2;
	if (!lua_toboolean(L, travel) || !lua_istable(L, travel)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, travel, "job");
	const int job = absoluteIndex(L, -1);
	if (!lua_istable(L, job)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, job, "id");
	const int job_id = absoluteIndex(L, -1);
	lua_getfield(L, travel, "village");
	const int village = absoluteIndex(L, -1);
	lua_getfield(L, travel, "resident");
	const int resident = absoluteIndex(L, -1);
	lua_getfield(L, travel, "token");
	const int token = absoluteIndex(L, -1);
	auto jobField = [&](const char *name, int *out) {
		lua_pushstring(L, name);
		const int key = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_job_field", {village, job_id, key}, 1);
		*out = absoluteIndex(L, -1);
	};
	int kind = 0, actor = 0, old_target = 0, old_stock = 0;
	jobField("kind", &kind);
	jobField("actor", &actor);
	jobField("target", &old_target);
	jobField("stock_target", &old_stock);
	callCoreResults(L, "native_village_store_resident_carry", {village, resident}, 1);
	const int carry = absoluteIndex(L, -1);
	bool carried_is_empty = false;
	if (lua_toboolean(L, carry) && lua_istable(L, carry)) {
		lua_getfield(L, carry, "stack");
		carried_is_empty = lua_type(L, -1) == LUA_TSTRING && stringValue(L, -1).empty();
		lua_pop(L, 1);
	}
	const std::string kind_text =
			lua_type(L, kind) == LUA_TSTRING ? stringValue(L, kind) : std::string();
	const bool stock_trip = kind_text == "fetch_wheat_seed" ||
							kind_text == "fetch_crop_seed" || kind_text == "fetch_tool" ||
							kind_text == "deliver" || kind_text == "process" ||
							(kind_text == "build" && carried_is_empty) ||
							(kind_text == "path_repair_fill" && carried_is_empty);
	if (!stock_trip) {
		lua_pushboolean(L, 0);
		return 1;
	}
	if (!apiCallTruthy(L, api, "has_job_lease", {village, resident, job_id, token})) {
		lua_pushboolean(L, 0);
		return 1;
	}
	if (!callMethod(L, object, "get_pos", {}, 1))
		lua_pushnil(L);
	const int origin = absoluteIndex(L, -1);
	lua_pushliteral(L, "stockpile");
	const int stockpile_field = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_field", {village, stockpile_field}, 1);
	const int stockpile = absoluteIndex(L, -1);
	if (!lua_toboolean(L, origin) || !lua_toboolean(L, old_target) ||
			!lua_toboolean(L, stockpile)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	callApiResults(
			L, api, "find_stockpile_standing", {stockpile, actor, origin, old_target}, 1);
	const int target = absoluteIndex(L, -1);
	if (!lua_toboolean(L, target)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_createtable(L, 0, 2);
	const int update = absoluteIndex(L, -1);
	lua_pushvalue(L, target);
	lua_setfield(L, update, "target");
	lua_pushvalue(L, target);
	lua_setfield(L, update, "stock_target");
	callCoreResults(
			L, "native_village_store_set_job_fields", {village, job_id, update}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_pop(L, 1);
	if (apiCallTruthy(L, api, "retarget_work", {object, target, village, resident})) {
		lua_pushnil(L);
		lua_setfield(L, travel, "stockpile_close_approach");
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_createtable(L, 0, 2);
	const int restore = absoluteIndex(L, -1);
	lua_pushvalue(L, old_target);
	lua_setfield(L, restore, "target");
	lua_pushvalue(L, old_stock);
	lua_setfield(L, restore, "stock_target");
	callCoreResults(
			L, "native_village_store_set_job_fields", {village, job_id, restore}, 0);
	lua_pushboolean(L, 0);
	return 1;
}

int releaseStockReservation(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 4)
		lua_settop(L, 4);
	const int entries = activeReservations(L, api, 1, 0);
	lua_pushvalue(L, 3);
	lua_gettable(L, entries);
	const int existing = absoluteIndex(L, -1);
	if (lua_toboolean(L, existing) && lua_istable(L, existing) &&
			fieldEqualsValue(L, existing, "resident", 1) &&
			fieldEqualsValue(L, existing, "token", 4)) {
		lua_pushvalue(L, 3);
		lua_pushnil(L);
		lua_settable(L, entries);
	}
	return 0;
}

int getStockpileSlotLocks(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const bool have_except = lua_gettop(L) >= 3;
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	callApiResults(L, api, "get_stockpile", {1, 2}, 2);
	const int err = absoluteIndex(L, -1);
	const int stacks = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stacks)) {
		lua_pushnil(L);
		lua_pushvalue(L, err);
		return 2;
	}
	int except_resident = 0;
	if (have_except) {
		except_resident = 3;
	} else {
		lua_pushnil(L);
		except_resident = absoluteIndex(L, -1);
	}
	lua_pushnil(L);
	const int nil_index = absoluteIndex(L, -1);
	const int locked = pushPendingSlots(L, 1, except_resident, nil_index);
	const int entries = activeReservations(L, api, 1, stacks);
	lua_pushnil(L);
	while (lua_next(L, entries) != 0) {
		const int value_top = lua_gettop(L);
		const int reservation = absoluteIndex(L, value_top);
		if (lua_istable(L, reservation)) {
			lua_getfield(L, reservation, "slots");
			if (lua_istable(L, -1)) {
				const int slots = absoluteIndex(L, -1);
				lua_pushnil(L);
				while (lua_next(L, slots) != 0) {
					lua_pushvalue(L, -2);
					lua_pushboolean(L, 1);
					lua_settable(L, locked);
					lua_pop(L, 1);
				}
			}
		}
		lua_settop(L, value_top - 1);
	}
	lua_pushvalue(L, locked);
	return 1;
}

int bindStockpile(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	callCoreResults(L, "native_village_store_bind_stockpile", {1, 2}, 2);
	const int err = absoluteIndex(L, -1);
	const int ok = absoluteIndex(L, -2);
	if (!lua_toboolean(L, ok)) {
		lua_pushboolean(L, 0);
		if (lua_toboolean(L, err))
			lua_pushvalue(L, err);
		else
			lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	lua_pushboolean(L, 1);
	return 1;
}

int getStockpile(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	callCoreResults(L, "native_village_store_get_stockpile", {1, 2}, 2);
	const int err = absoluteIndex(L, -1);
	const int stacks = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stacks)) {
		lua_pushnil(L);
		if (lua_toboolean(L, err))
			lua_pushvalue(L, err);
		else
			lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	lua_pushvalue(L, stacks);
	return 1;
}

int findUnreservedStockpileSlot(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	if (lua_type(L, 3) != LUA_TSTRING || lua_objlen(L, 3) > 128)
		return pushNilString(L, "invalid item name");
	callApiResults(L, api, "get_stockpile", {1, 2}, 2);
	const int err = absoluteIndex(L, -1);
	const int stacks = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stacks)) {
		lua_pushnil(L);
		lua_pushvalue(L, err);
		return 2;
	}
	lua_pushnil(L);
	const int nil_index = absoluteIndex(L, -1);
	callCoreResults(
			L, "native_village_store_stock_pending_slots", {1, nil_index, nil_index}, 3);
	const int locked = absoluteIndex(L, -3);
	const int sapling_counts = absoluteIndex(L, -2);
	const int hard_locked = absoluteIndex(L, -1);
	const int entries = activeReservations(L, api, 1, stacks);
	return callCoreAll(L, "native_village_find_unreserved_slot",
			{stacks, 3, locked, sapling_counts, hard_locked, entries});
}

int validateSaplingReservation(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	if (!apiCallTruthy(L, api, "has_job_lease", {1, 2, 3, 4}))
		return pushFalseString(L, "lease not held");
	lua_pushliteral(L, "sapling_reservation");
	const int key = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_job_field", {1, 3, key}, 1);
	const int saved = absoluteIndex(L, -1);
	if (!lua_toboolean(L, saved))
		return pushFalseString(L, "sapling reservation missing");
	callApiResults(L, api, "get_stockpile", {1, 5}, 2);
	const int err = absoluteIndex(L, -1);
	const int stacks = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stacks)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, err);
		return 2;
	}
	lua_pushnil(L);
	const int nil_index = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_stock_pending_slots", {1, nil_index, 3}, 3);
	const int other_saplings = absoluteIndex(L, -2);
	const int entries = activeReservations(L, api, 1, stacks);
	return callCoreAll(L, "native_village_validate_sapling_reservation",
			{stacks, saved, other_saplings, entries});
}

int reserveStockpile(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 6)
		lua_settop(L, 6);
	const int village_id = 1;
	const int resident_id = 2;
	const int job_id = 3;
	const int token = 4;
	const int actor = 5;
	const int requested = 6;
	if (!apiCallTruthy(L, api, "has_job_lease", {village_id, resident_id, job_id, token}))
		return pushFalseString(L, "lease not held");
	if (!lua_istable(L, requested))
		return pushFalseString(L, "invalid request");
	lua_createtable(L, 0, 0);
	const int names = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, requested) != 0) {
		const int value_top = lua_gettop(L);
		const int name = absoluteIndex(L, value_top - 1);
		const int count = absoluteIndex(L, value_top);
		const bool name_ok = lua_type(L, name) == LUA_TSTRING &&
							 stringIsItemName(stringValue(L, name));
		const bool count_ok =
				lua_type(L, count) == LUA_TNUMBER &&
				std::isfinite(lua_tonumber(L, count)) &&
				std::floor(lua_tonumber(L, count)) == lua_tonumber(L, count) &&
				lua_tonumber(L, count) >= 1 && lua_tonumber(L, count) <= 1000000;
		lua_settop(L, value_top - 1);
		if (!name_ok || !count_ok || lua_objlen(L, names) >= 32)
			return pushFalseString(L, "invalid request");
		lua_pushvalue(L, name);
		rawArrayAppend(L, names, -1);
		lua_pop(L, 1);
	}
	if (lua_objlen(L, names) == 0)
		return pushFalseString(L, "invalid request");
	lua_getglobal(L, "table");
	const int lib = absoluteIndex(L, -1);
	lua_getfield(L, lib, "sort");
	lua_pushvalue(L, names);
	lua_call(L, 1, 0);
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 2);
	const int err = absoluteIndex(L, -1);
	const int stacks = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stacks)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, err);
		return 2;
	}
	const int entries = activeReservations(L, api, village_id, stacks);
	lua_pushvalue(L, job_id);
	lua_gettable(L, entries);
	if (lua_toboolean(L, -1))
		return pushFalseString(L, "job already reserved");
	lua_pop(L, 1);
	lua_pushliteral(L, "sapling_reservation");
	const int sr_key = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_job_field", {village_id, job_id, sr_key}, 1);
	const int sapling_reservation = absoluteIndex(L, -1);
	if (lua_toboolean(L, sapling_reservation) && lua_istable(L, sapling_reservation)) {
		lua_getfield(L, sapling_reservation, "name");
		const int sr_name = absoluteIndex(L, -1);
		lua_getfield(L, sapling_reservation, "index");
		const int sr_index = absoluteIndex(L, -1);
		bool ok = lua_objlen(L, names) == 1;
		if (ok) {
			lua_rawgeti(L, names, 1);
			ok = luaValuesEqual(L, -1, sr_name);
			lua_pop(L, 1);
		}
		if (ok) {
			lua_pushvalue(L, sr_name);
			lua_gettable(L, requested);
			lua_getfield(L, sapling_reservation, "count");
			ok = luaValuesEqual(L, -1, -2);
			lua_pop(L, 2);
		}
		const bool index_ok =
				lua_type(L, sr_index) == LUA_TNUMBER &&
				std::floor(lua_tonumber(L, sr_index)) == lua_tonumber(L, sr_index) &&
				lua_tonumber(L, sr_index) >= 1 && lua_tonumber(L, sr_index) <= 32;
		ok = ok && index_ok;
		if (!ok)
			return pushFalseString(
					L, "request does not match the saved sapling reservation");
		lua_pushnil(L);
		const int nil_index = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_stock_pending_slots",
				{village_id, nil_index, job_id}, 3);
		const int other_saplings = absoluteIndex(L, -2);
		const int hard_locked = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, entries) != 0) {
			const int value_top = lua_gettop(L);
			const int reservation = absoluteIndex(L, value_top);
			if (lua_istable(L, reservation)) {
				lua_getfield(L, reservation, "slots");
				if (lua_istable(L, -1)) {
					const int slots = absoluteIndex(L, -1);
					lua_pushnil(L);
					while (lua_next(L, slots) != 0) {
						lua_pushvalue(L, -2);
						lua_pushboolean(L, 1);
						lua_settable(L, hard_locked);
						lua_pop(L, 1);
					}
				}
			}
			lua_settop(L, value_top - 1);
		}
		lua_pushvalue(L, sr_index);
		lua_gettable(L, stacks);
		const int stack_value = absoluteIndex(L, -1);
		if (!pushLuaItemStack(L, stack_value))
			return pushFalseString(L, "saved sapling reservation changed");
		const int stack = absoluteIndex(L, -1);
		const std::string stack_name = luaItemStackName(L, stack);
		const double stack_count = luaItemStackCount(L, stack);
		lua_pushvalue(L, sr_index);
		lua_gettable(L, hard_locked);
		const bool hard = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_pushvalue(L, sr_index);
		lua_gettable(L, other_saplings);
		const double other =
				lua_toboolean(L, -1) && lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_pushvalue(L, sr_name);
		lua_gettable(L, requested);
		const double requested_count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		const std::string sr_name_text = stringValue(L, sr_name);
		if (hard || stack_name != sr_name_text || stack_count - other < requested_count)
			return pushFalseString(L, "saved sapling reservation changed");
		lua_createtable(L, 0, 3);
		const int reservation = absoluteIndex(L, -1);
		lua_pushvalue(L, resident_id);
		lua_setfield(L, reservation, "resident");
		lua_pushvalue(L, token);
		lua_setfield(L, reservation, "token");
		lua_createtable(L, 0, 1);
		const int slots = absoluteIndex(L, -1);
		lua_createtable(L, 0, 4);
		const int slot_entry = absoluteIndex(L, -1);
		lua_pushvalue(L, stack_value);
		lua_setfield(L, slot_entry, "stack");
		lua_pushvalue(L, sr_name);
		lua_setfield(L, slot_entry, "name");
		lua_pushvalue(L, sr_index);
		lua_gettable(L, requested);
		lua_setfield(L, slot_entry, "count");
		setNumberField(L, slot_entry, "locked", stack_count);
		lua_pushvalue(L, sr_index);
		lua_pushvalue(L, slot_entry);
		lua_settable(L, slots);
		lua_setfield(L, reservation, "slots");
		lua_pushvalue(L, job_id);
		lua_pushvalue(L, reservation);
		lua_settable(L, entries);
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_pushnil(L);
	const int nil_index = absoluteIndex(L, -1);
	const int used = pushPendingSlots(L, village_id, nil_index, nil_index);
	lua_pushnil(L);
	while (lua_next(L, entries) != 0) {
		const int value_top = lua_gettop(L);
		const int reservation = absoluteIndex(L, value_top);
		if (lua_istable(L, reservation)) {
			lua_getfield(L, reservation, "slots");
			if (lua_istable(L, -1)) {
				const int slots = absoluteIndex(L, -1);
				lua_pushnil(L);
				while (lua_next(L, slots) != 0) {
					lua_pushvalue(L, -2);
					lua_pushboolean(L, 1);
					lua_settable(L, used);
					lua_pop(L, 1);
				}
			}
		}
		lua_settop(L, value_top - 1);
	}
	callCoreResults(L, "native_village_select_reservation_slots",
			{stacks, names, requested, used}, 1);
	const int selected = absoluteIndex(L, -1);
	if (!lua_toboolean(L, selected))
		return pushFalseString(L, "insufficient unreserved stock");
	lua_createtable(L, 0, 3);
	const int reservation = absoluteIndex(L, -1);
	lua_pushvalue(L, resident_id);
	lua_setfield(L, reservation, "resident");
	lua_pushvalue(L, token);
	lua_setfield(L, reservation, "token");
	lua_pushvalue(L, selected);
	lua_setfield(L, reservation, "slots");
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, reservation);
	lua_settable(L, entries);
	lua_pushboolean(L, 1);
	return 1;
}

int releaseStockpile(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 4)
		lua_settop(L, 4);
	if (!apiCallTruthy(L, api, "has_job_lease", {1, 2, 3, 4}))
		return pushFalseString(L, "lease not held");
	const int entries = activeReservations(L, api, 1, 0);
	lua_pushvalue(L, 3);
	lua_gettable(L, entries);
	const int reservation = absoluteIndex(L, -1);
	if (!lua_toboolean(L, reservation) || !lua_istable(L, reservation) ||
			!fieldEqualsValue(L, reservation, "resident", 2) ||
			!fieldEqualsValue(L, reservation, "token", 4))
		return pushFalseString(L, "reservation not held");
	lua_pushvalue(L, 3);
	lua_pushnil(L);
	lua_settable(L, entries);
	lua_pushboolean(L, 1);
	return 1;
}

int getStockpileReservation(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	if (!apiCallTruthy(L, api, "has_job_lease", {1, 2, 3, 4}))
		return pushNilString(L, "lease not held");
	callApiResults(L, api, "get_stockpile", {1, 5}, 2);
	const int err = absoluteIndex(L, -1);
	const int stacks = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stacks)) {
		lua_pushnil(L);
		lua_pushvalue(L, err);
		return 2;
	}
	const int entries = activeReservations(L, api, 1, stacks);
	lua_pushvalue(L, 3);
	lua_gettable(L, entries);
	const int reservation = absoluteIndex(L, -1);
	if (!lua_toboolean(L, reservation) || !lua_istable(L, reservation) ||
			!fieldEqualsValue(L, reservation, "resident", 2) ||
			!fieldEqualsValue(L, reservation, "token", 4))
		return pushNilString(L, "reservation not held");
	lua_getfield(L, reservation, "slots");
	const int slots = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int result = absoluteIndex(L, -1);
	if (lua_istable(L, slots)) {
		lua_pushnil(L);
		while (lua_next(L, slots) != 0) {
			const int value_top = lua_gettop(L);
			const int index = absoluteIndex(L, value_top - 1);
			const int entry = absoluteIndex(L, value_top);
			lua_createtable(L, 0, 3);
			const int copy = absoluteIndex(L, -1);
			if (lua_istable(L, entry)) {
				lua_getfield(L, entry, "stack");
				lua_setfield(L, copy, "stack");
				lua_getfield(L, entry, "name");
				lua_setfield(L, copy, "name");
				lua_getfield(L, entry, "count");
				lua_setfield(L, copy, "count");
			}
			lua_pushvalue(L, index);
			lua_pushvalue(L, copy);
			lua_settable(L, result);
			lua_settop(L, value_top - 1);
		}
	}
	lua_pushvalue(L, result);
	return 1;
}

int getStockShortages(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village_id = 1;
	const int actor = 2;
	lua_getfield(L, api, "_house_plank_templates");
	lua_pop(L, 1);
	auto fieldValue = [&](const char *name, int *out) {
		lua_pushstring(L, name);
		const int key = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_field", {village_id, key}, 1);
		*out = absoluteIndex(L, -1);
	};
	int residents = 0, projects = 0, building_wood = 0, stock_targets = 0,
		job_stock_targets = 0;
	fieldValue("residents", &residents);
	if (!lua_toboolean(L, residents))
		return pushNilString(L, "village record unavailable");
	fieldValue("projects", &projects);
	fieldValue("building_wood", &building_wood);
	fieldValue("stock_targets", &stock_targets);
	fieldValue("job_stock_targets", &job_stock_targets);
	lua_createtable(L, 0, 5);
	const int village = absoluteIndex(L, -1);
	lua_pushvalue(L, residents);
	lua_setfield(L, village, "residents");
	lua_pushvalue(L, projects);
	lua_setfield(L, village, "projects");
	lua_pushvalue(L, building_wood);
	lua_setfield(L, village, "building_wood");
	lua_pushvalue(L, stock_targets);
	lua_setfield(L, village, "stock_targets");
	lua_pushvalue(L, job_stock_targets);
	lua_setfield(L, village, "job_stock_targets");
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 2);
	const int err = absoluteIndex(L, -1);
	const int stacks = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stacks))
		return pushNilString(L, lua_toboolean(L, err)
										? luaValueString(L, err)
										: std::string("stockpile unavailable"));
	const int nil_index = (lua_pushnil(L), absoluteIndex(L, -1));
	const int locked_slots = pushPendingSlots(L, village_id, nil_index, nil_index);
	const int locks = activeReservations(L, api, village_id, stacks);
	callCoreResults(
			L, "native_village_stock_inputs", {village, stacks, locks, locked_slots}, 1);
	const int inputs = absoluteIndex(L, -1);
	if (!lua_toboolean(L, inputs))
		return pushNilString(L, "native stock inputs unavailable");
	lua_createtable(L, 0, 0);
	const int max_targets = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int add_targets = absoluteIndex(L, -1);
	bool homeless = false;
	if (lua_istable(L, residents)) {
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			const int value_top = lua_gettop(L);
			if (lua_istable(L, -1) && !truthyField(L, -1, "bed")) {
				homeless = true;
				lua_settop(L, value_top - 1);
				break;
			}
			lua_settop(L, value_top - 1);
		}
	}
	bool house_project = false;
	if (lua_istable(L, projects)) {
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, value_top);
			bool match = false;
			if (lua_istable(L, project) && !truthyField(L, project, "complete")) {
				lua_getfield(L, project, "template");
				if (lua_type(L, -1) == LUA_TSTRING) {
					const std::string tpl = stringValue(L, -1);
					match = tpl.compare(0, 13, "starter_house") == 0;
				}
				lua_pop(L, 1);
			}
			lua_settop(L, value_top - 1);
			if (match) {
				house_project = true;
				break;
			}
		}
	}
	if (homeless && !house_project && hasApiFunction(L, api, "get_template_materials")) {
		lua_pushvalue(L, building_wood);
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "default:wood");
		}
		const int wood = absoluteIndex(L, -1);
		lua_getfield(L, api, "_house_plank_templates");
		int tpl = 0;
		if (lua_istable(L, -1)) {
			const int plank_templates = absoluteIndex(L, -1);
			lua_pushvalue(L, wood);
			lua_gettable(L, plank_templates);
			if (lua_toboolean(L, -1))
				tpl = absoluteIndex(L, -1);
		}
		if (tpl) {
			callApiResults(L, api, "get_template_materials", {tpl}, 1);
			const int bill = absoluteIndex(L, -1);
			if (lua_istable(L, bill)) {
				lua_pushnil(L);
				while (lua_next(L, bill) != 0) {
					const int value_top = lua_gettop(L);
					const int name = absoluteIndex(L, value_top - 1);
					const int count = absoluteIndex(L, value_top);
					if (lua_type(L, name) == LUA_TSTRING &&
							lua_type(L, count) == LUA_TNUMBER &&
							lua_tonumber(L, count) > 0) {
						lua_pushvalue(L, name);
						lua_gettable(L, max_targets);
						double existing = lua_toboolean(L, -1) && lua_isnumber(L, -1)
												  ? lua_tonumber(L, -1)
												  : 0.0;
						lua_pop(L, 1);
						lua_pushvalue(L, name);
						lua_pushnumber(L, std::max(existing, lua_tonumber(L, count)));
						lua_settable(L, max_targets);
					}
					lua_settop(L, value_top - 1);
				}
			}
		}
	}
	if (hasApiFunction(L, api, "get_build_bill")) {
		callApiResults(L, api, "get_build_bill", {village_id}, 1);
		const int bills = absoluteIndex(L, -1);
		if (lua_istable(L, bills)) {
			for (std::size_t index = 1, count = lua_objlen(L, bills); index <= count;
					++index) {
				lua_rawgeti(L, bills, static_cast<lua_Integer>(index));
				const int bill = absoluteIndex(L, -1);
				if (lua_istable(L, bill) && fieldEqualsValue(L, bill, "actor", actor)) {
					lua_pushnil(L);
					while (lua_next(L, bill) != 0) {
						const int value_top = lua_gettop(L);
						const int name = absoluteIndex(L, value_top - 1);
						const int count = absoluteIndex(L, value_top);
						if (lua_type(L, count) == LUA_TNUMBER &&
								lua_tonumber(L, count) > 0) {
							const std::string name_text = lua_type(L, name) == LUA_TSTRING
																  ? stringValue(L, name)
																  : std::string();
							if (name_text != "actor" && name_text != "project") {
								lua_pushvalue(L, name);
								lua_gettable(L, add_targets);
								double existing =
										lua_toboolean(L, -1) && lua_isnumber(L, -1)
												? lua_tonumber(L, -1)
												: 0.0;
								lua_pop(L, 1);
								lua_pushvalue(L, name);
								lua_pushnumber(L, existing + lua_tonumber(L, count));
								lua_settable(L, add_targets);
							}
						}
						lua_settop(L, value_top - 1);
					}
				}
				lua_pop(L, 1);
			}
		}
	}
	return callCoreAll(L, "native_village_stock_shortages",
			{village, inputs, max_targets, add_targets});
}

int unmetStockCount(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	if (!lua_istable(L, 1)) {
		lua_pushnumber(L, 0);
		return 1;
	}
	callCoreResults(L, "native_village_unmet_stock_count", {1}, 1);
	return 1;
}

int getFoodReserve(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 4)
		lua_settop(L, 4);
	const int village_id = 1;
	const int actor = 2;
	const int meal_values = 3;
	const int meals_per_resident = 4;
	const bool budget_ok = lua_istable(L, meal_values) &&
						   lua_type(L, meals_per_resident) == LUA_TNUMBER &&
						   std::floor(lua_tonumber(L, meals_per_resident)) ==
								   lua_tonumber(L, meals_per_resident) &&
						   lua_tonumber(L, meals_per_resident) >= 1 &&
						   lua_tonumber(L, meals_per_resident) <= 1000;
	if (!budget_ok)
		return pushNilString(L, "invalid food budget");
	int entries = 0;
	lua_pushnil(L);
	while (lua_next(L, meal_values) != 0) {
		const int value_top = lua_gettop(L);
		const int name = absoluteIndex(L, value_top - 1);
		const int value = absoluteIndex(L, value_top);
		++entries;
		const bool entry_ok =
				entries <= 128 && lua_type(L, name) == LUA_TSTRING &&
				lua_objlen(L, name) >= 1 && lua_objlen(L, name) <= 256 &&
				lua_type(L, value) == LUA_TNUMBER &&
				std::floor(lua_tonumber(L, value)) == lua_tonumber(L, value) &&
				lua_tonumber(L, value) >= 1 && lua_tonumber(L, value) <= 1000;
		lua_settop(L, value_top - 1);
		if (!entry_ok)
			return pushNilString(L, "invalid meal value");
	}
	lua_pushliteral(L, "residents");
	const int key = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_field", {village_id, key}, 1);
	const int residents = absoluteIndex(L, -1);
	if (!lua_toboolean(L, residents))
		return pushNilString(L, "village record unavailable");
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 2);
	const int err = absoluteIndex(L, -1);
	const int stacks = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stacks)) {
		lua_pushnil(L);
		lua_pushvalue(L, err);
		return 2;
	}
	const int locks = activeReservations(L, api, village_id, stacks);
	lua_pushnil(L);
	const int nil_index = absoluteIndex(L, -1);
	const int locked = pushPendingSlots(L, village_id, nil_index, nil_index);
	lua_pushnil(L);
	while (lua_next(L, locks) != 0) {
		const int value_top = lua_gettop(L);
		const int reservation = absoluteIndex(L, value_top);
		if (lua_istable(L, reservation)) {
			lua_getfield(L, reservation, "slots");
			if (lua_istable(L, -1)) {
				const int slots = absoluteIndex(L, -1);
				lua_pushnil(L);
				while (lua_next(L, slots) != 0) {
					lua_pushvalue(L, -2);
					lua_pushboolean(L, 1);
					lua_settable(L, locked);
					lua_pop(L, 1);
				}
			}
		}
		lua_settop(L, value_top - 1);
	}
	return callCoreAll(L, "native_village_food_reserve",
			{stacks, residents, locks, locked, meal_values, meals_per_resident});
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_stockpile_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	auto ref_it = g_stockpile_reservations.find(L);
	if (ref_it != g_stockpile_reservations.end())
		luaL_unref(L, LUA_REGISTRYINDEX, ref_it->second);
	lua_newtable(L);
	g_stockpile_reservations[L] = luaL_ref(L, LUA_REGISTRYINDEX);
	const char *node_name = "freeminer_villagers:stockpile";
	setClosureField(L, api, "stockpile_target_in_range", targetInRange);
	setClosureField(L, api, "find_stockpile_standing", findStockpileStanding);
	setClosureField(L, api, "refresh_stock_standing", refreshStockStanding);
	setClosureField(L, api, "_release_stock_reservation", releaseStockReservation);
	setClosureField(L, api, "get_stockpile_slot_locks", getStockpileSlotLocks);
	setClosureField(L, api, "bind_stockpile", bindStockpile);
	setClosureField(L, api, "get_stockpile", getStockpile);
	setClosureField(
			L, api, "find_unreserved_stockpile_slot", findUnreservedStockpileSlot);
	setClosureField(
			L, api, "validate_sapling_job_reservation", validateSaplingReservation);
	setClosureField(L, api, "reserve_stockpile", reserveStockpile);
	setClosureField(L, api, "release_stockpile", releaseStockpile);
	setClosureField(L, api, "get_stockpile_reservation", getStockpileReservation);
	setClosureField(L, api, "get_stock_shortages", getStockShortages);
	setClosureField(L, api, "unmet_stock_count", unmetStockCount);
	setClosureField(L, api, "get_food_reserve", getFoodReserve);

	if (hasCoreFunction(L, "register_node")) {
		lua_getglobal(L, "core");
		const int core = absoluteIndex(L, -1);
		lua_getfield(L, core, "register_node");
		lua_pushstring(L, node_name);
		lua_createtable(L, 0, 7);
		const int node = absoluteIndex(L, -1);
		lua_pushliteral(L, "Village Stockpile");
		lua_setfield(L, node, "description");
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "fm_mob_npc.png^[resize:16x16");
		lua_rawseti(L, -2, 1);
		lua_setfield(L, node, "tiles");
		lua_createtable(L, 0, 2);
		setNumberField(L, -1, "choppy", 2);
		setNumberField(L, -1, "oddly_breakable_by_hand", 2);
		lua_setfield(L, node, "groups");
		lua_pushcfunction(L, stockpileOnConstruct);
		lua_setfield(L, node, "on_construct");
		lua_pushcfunction(L, stockpileCanDig);
		lua_setfield(L, node, "can_dig");
		lua_pushvalue(L, api);
		lua_pushcclosure(L, inventoryPutOrTake, 1);
		lua_setfield(L, node, "allow_metadata_inventory_put");
		lua_pushvalue(L, api);
		lua_pushcclosure(L, inventoryPutOrTake, 1);
		lua_setfield(L, node, "allow_metadata_inventory_take");
		lua_pushvalue(L, api);
		lua_pushcclosure(L, inventoryMove, 1);
		lua_setfield(L, node, "allow_metadata_inventory_move");
		lua_call(L, 2, 0);
	}
	if (hasCoreFunction(L, "register_craft")) {
		lua_getglobal(L, "core");
		const int core = absoluteIndex(L, -1);
		lua_getfield(L, core, "register_craft");
		lua_createtable(L, 0, 2);
		const int craft = absoluteIndex(L, -1);
		lua_pushstring(L, node_name);
		lua_setfield(L, craft, "output");
		lua_createtable(L, 3, 0);
		const int recipe = absoluteIndex(L, -1);
		const char *rows[3][3] = {{"group:wood", "group:wood", "group:wood"},
				{"group:wood", "", "group:wood"},
				{"group:wood", "group:wood", "group:wood"}};
		for (int row = 0; row < 3; ++row) {
			lua_createtable(L, 3, 0);
			const int recipe_row = absoluteIndex(L, -1);
			for (int column = 0; column < 3; ++column) {
				lua_pushstring(L, rows[row][column]);
				lua_rawseti(L, recipe_row, column + 1);
			}
			lua_rawseti(L, recipe, row + 1);
		}
		lua_setfield(L, craft, "recipe");
		lua_call(L, 1, 0);
	}
	return 0;
}
