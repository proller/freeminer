// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
using namespace FmVillageLua;

constexpr int kMaxPlayerDeliveryReceipts = 128;
constexpr int kMaxPlayerInventorySlots = 256;

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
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

bool fieldEqualsString(lua_State *L, int table, const char *name, const char *expected)
{
	lua_getfield(L, table, name);
	lua_pushstring(L, expected);
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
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

bool validCounter(lua_State *L, int value, double minimum, double maximum)
{
	value = absoluteIndex(L, value);
	if (lua_type(L, value) != LUA_TNUMBER)
		return false;
	const double number = lua_tonumber(L, value);
	return std::isfinite(number) && std::floor(number) == number && number >= minimum &&
		   number <= maximum;
}

bool validRequest(lua_State *L, int request)
{
	if (!lua_istable(L, request))
		return false;
	lua_getfield(L, request, "version");
	const int version = absoluteIndex(L, -1);
	lua_getfield(L, request, "quantity");
	const int quantity = absoluteIndex(L, -1);
	lua_getfield(L, request, "contributed");
	const int contributed = absoluteIndex(L, -1);
	const bool valid =
			validCounter(L, version, 1, 2147483647) &&
			validCounter(L, quantity, 1, 999) &&
			validCounter(L, contributed, 0,
					lua_isnumber(L, quantity) ? lua_tonumber(L, quantity) : -1);
	lua_pop(L, 3);
	return valid;
}

bool pushItemStackFromValue(lua_State *L, int value)
{
	return pushLuaItemStack(L, value);
}

void itemStackSetCount(lua_State *L, int stack, double count)
{
	lua_pushnumber(L, count);
	const int count_index = absoluteIndex(L, -1);
	callMethod(L, stack, "set_count", {count_index}, 0);
}

void itemStackTakeItem(lua_State *L, int stack, double count)
{
	lua_pushnumber(L, count);
	const int count_index = absoluteIndex(L, -1);
	callMethod(L, stack, "take_item", {count_index}, 0);
}

int itemStackAddItem(lua_State *L, int stack, int item)
{
	if (!callMethod(L, stack, "add_item", {item}, 1))
		lua_pushnil(L);
	return absoluteIndex(L, -1);
}

bool itemStackItemFits(lua_State *L, int stack, int item)
{
	if (!callMethod(L, stack, "item_fits", {item}, 1))
		lua_pushboolean(L, 0);
	const bool fits = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return fits;
}

bool itemStackEquals(lua_State *L, int stack, int other)
{
	if (!callMethod(L, stack, "equals", {other}, 1))
		lua_pushboolean(L, 0);
	const bool equal = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return equal;
}

std::string itemStackToString(lua_State *L, int stack)
{
	if (!callMethod(L, stack, "to_string", {}, 1))
		lua_pushnil(L);
	const std::string text = luaValueString(L, -1);
	lua_pop(L, 1);
	return text;
}

std::string inventoryStackString(lua_State *L, int inventory, int index)
{
	lua_pushliteral(L, "main");
	const int list = absoluteIndex(L, -1);
	if (!callMethod(L, inventory, "get_stack", {list, index}, 1)) {
		lua_pushnil(L);
	}
	const int stack = absoluteIndex(L, -1);
	const std::string text = itemStackToString(L, stack);
	lua_pop(L, 1);
	return text;
}

void inventorySetStack(lua_State *L, int inventory, int index, int stack)
{
	lua_pushliteral(L, "main");
	const int list = absoluteIndex(L, -1);
	callMethod(L, inventory, "set_stack", {list, index, stack}, 0);
}

bool sameReward(lua_State *L, int candidate, int reward)
{
	if (!pushItemStackFromValue(L, candidate))
		return false;
	const int stack = absoluteIndex(L, -1);
	const std::string stack_name = luaItemStackName(L, stack);
	const std::string reward_name = luaItemStackName(L, reward);
	const double stack_count = luaItemStackCount(L, stack);
	const double reward_count = luaItemStackCount(L, reward);
	if (stack_name != reward_name || stack_count < reward_count)
		return false;
	itemStackSetCount(L, stack, reward_count);
	const bool equal = itemStackEquals(L, stack, reward);
	lua_pop(L, 1);
	return equal;
}

bool validChanges(lua_State *L, int changes, int maximum_index)
{
	if (!lua_istable(L, changes))
		return false;
	int count = 0;
	lua_pushnil(L);
	while (lua_next(L, changes) != 0) {
		const int value_top = lua_gettop(L);
		const int index = absoluteIndex(L, value_top - 1);
		const int change = absoluteIndex(L, value_top);
		bool ok = lua_type(L, index) == LUA_TNUMBER &&
				  lua_tonumber(L, index) == std::floor(lua_tonumber(L, index)) &&
				  lua_tonumber(L, index) >= 1 &&
				  lua_tonumber(L, index) <= maximum_index && lua_istable(L, change);
		if (ok) {
			for (const char *field : {"before", "after"}) {
				lua_getfield(L, change, field);
				const bool is_string =
						lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) <= 4096;
				if (!is_string) {
					ok = false;
				} else if (lua_objlen(L, -1) > 0) {
					const int serialized_index = absoluteIndex(L, -1);
					if (!pushItemStackFromValue(L, serialized_index)) {
						ok = false;
					} else {
						const int stack = absoluteIndex(L, -1);
						if (luaItemStackIsEmpty(L, stack) ||
								itemStackToString(L, stack) !=
										stringValue(L, serialized_index))
							ok = false;
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
				if (!ok)
					break;
			}
		}
		lua_settop(L, value_top - 1);
		if (!ok)
			return false;
		++count;
	}
	return count > 0;
}

bool changesMatch(lua_State *L, int changes, int inventory)
{
	if (!lua_istable(L, changes))
		return false;
	lua_pushnil(L);
	while (lua_next(L, changes) != 0) {
		const int value_top = lua_gettop(L);
		const int index = absoluteIndex(L, value_top - 1);
		const int change = absoluteIndex(L, value_top);
		const std::string current = inventoryStackString(L, inventory, index);
		const std::string before = stringField(L, change, "before");
		const std::string after = stringField(L, change, "after");
		lua_settop(L, value_top - 1);
		if (current != before && current != after)
			return false;
	}
	return true;
}

void applyChanges(lua_State *L, int changes, int inventory)
{
	if (!lua_istable(L, changes))
		return;
	lua_pushnil(L);
	while (lua_next(L, changes) != 0) {
		const int value_top = lua_gettop(L);
		const int index = absoluteIndex(L, value_top - 1);
		const int change = absoluteIndex(L, value_top);
		const std::string current = inventoryStackString(L, inventory, index);
		const std::string before = stringField(L, change, "before");
		if (current == before) {
			lua_getfield(L, change, "after");
			const int after = absoluteIndex(L, -1);
			pushItemStackFromValue(L, after);
			const int stack = absoluteIndex(L, -1);
			inventorySetStack(L, inventory, index, stack);
			lua_pop(L, 1);
		}
		lua_settop(L, value_top - 1);
	}
}

bool parseNonce(const std::string &nonce, double *offer, double *version)
{
	const std::size_t first = nonce.find(':');
	const std::size_t second =
			first == std::string::npos ? first : nonce.find(':', first + 1);
	if (first == std::string::npos || second == std::string::npos || first == 0)
		return false;
	if (nonce.find(':', second + 1) != std::string::npos)
		return false;
	auto validChars = [](const std::string &part) {
		for (unsigned char c : part) {
			if (!std::isalnum(c) && c != '_' && c != '-')
				return false;
		}
		return !part.empty();
	};
	if (!validChars(nonce.substr(0, first)))
		return false;
	const std::string offer_part = nonce.substr(first + 1, second - first - 1);
	const std::string version_part = nonce.substr(second + 1);
	if (offer_part.empty() || version_part.empty())
		return false;
	for (unsigned char c : offer_part)
		if (!std::isdigit(c))
			return false;
	for (unsigned char c : version_part)
		if (!std::isdigit(c))
			return false;
	*offer = std::strtod(offer_part.c_str(), nullptr);
	*version = std::strtod(version_part.c_str(), nullptr);
	return true;
}

void pruneReceipts(lua_State *L, int village)
{
	lua_getfield(L, village, "operations");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	const int operations = absoluteIndex(L, -1);
	struct Receipt
	{
		std::string nonce;
		double offer;
		double version;
	};
	std::vector<Receipt> receipts;
	lua_pushnil(L);
	while (lua_next(L, operations) != 0) {
		const int value_top = lua_gettop(L);
		const int nonce = absoluteIndex(L, value_top - 1);
		const int operation = absoluteIndex(L, value_top);
		bool match = lua_type(L, nonce) == LUA_TSTRING && lua_istable(L, operation) &&
					 fieldEqualsString(L, operation, "phase", "committed");
		if (match) {
			lua_getfield(L, operation, "kind");
			const bool kind_delivery = lua_type(L, -1) == LUA_TSTRING &&
									   stringValue(L, -1) == "player_delivery";
			const bool kind_nil = lua_isnil(L, -1);
			lua_pop(L, 1);
			if (!kind_delivery) {
				lua_getfield(L, operation, "delivered");
				const bool delivered_string = lua_type(L, -1) == LUA_TSTRING;
				lua_pop(L, 1);
				match = kind_nil && delivered_string;
			}
		}
		if (match) {
			double offer = 0, version = 0;
			const std::string nonce_text = stringValue(L, nonce);
			if (parseNonce(nonce_text, &offer, &version))
				receipts.push_back({nonce_text, offer, version});
		}
		lua_settop(L, value_top - 1);
	}
	if (receipts.size() <= static_cast<std::size_t>(kMaxPlayerDeliveryReceipts))
		return;
	std::sort(receipts.begin(), receipts.end(), [](const Receipt &a, const Receipt &b) {
		if (a.version != b.version)
			return a.version > b.version;
		if (a.offer != b.offer)
			return a.offer > b.offer;
		return a.nonce > b.nonce;
	});
	for (std::size_t index = kMaxPlayerDeliveryReceipts; index < receipts.size();
			++index) {
		lua_pushlstring(L, receipts[index].nonce.data(), receipts[index].nonce.size());
		lua_pushnil(L);
		lua_settable(L, operations);
	}
}

int openStockpile(lua_State *L, int village, std::string *error)
{
	lua_getfield(L, village, "stockpile");
	const int position = absoluteIndex(L, -1);
	bool position_ok = lua_istable(L, position);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		position_ok = position_ok && lua_type(L, -1) == LUA_TNUMBER;
		lua_pop(L, 1);
	}
	if (!position_ok) {
		*error = "saved delivery needs operator review: invalid stockpile position";
		return 0;
	}
	callCoreResults(L, "get_node_or_nil", {position}, 1);
	const int node = absoluteIndex(L, -1);
	const bool node_ok =
			lua_toboolean(L, node) && lua_istable(L, node) &&
			stringFieldEquals(L, node, "name", "freeminer_villagers:stockpile");
	if (!node_ok) {
		*error = "village stockpile is unavailable for delivery recovery";
		return 0;
	}
	int meta = 0;
	if (!hasCoreFunction(L, "get_meta")) {
		*error = "village stockpile is unavailable for delivery recovery";
		return 0;
	}
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "get_meta");
	lua_pushvalue(L, position);
	lua_call(L, 1, 1);
	meta = absoluteIndex(L, -1);
	lua_pushliteral(L, "village_id");
	const int key = absoluteIndex(L, -1);
	if (!callMethod(L, meta, "get_string", {key}, 1))
		lua_pushnil(L);
	lua_getfield(L, village, "id");
	const bool same_village = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	if (!same_village) {
		*error = "village stockpile identity changed; contact an administrator";
		return 0;
	}
	if (!callMethod(L, meta, "get_inventory", {}, 1)) {
		*error = "village stockpile is unavailable for delivery recovery";
		return 0;
	}
	const int inventory = absoluteIndex(L, -1);
	lua_pushliteral(L, "main");
	const int list = absoluteIndex(L, -1);
	if (!callMethod(L, inventory, "get_size", {list}, 1))
		lua_pushnil(L);
	const double size = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (size != 32.0) {
		*error = "village stockpile inventory changed; contact an administrator";
		return 0;
	}
	return inventory;
}

bool playerIsPlayer(lua_State *L, int player)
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
	const bool result = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return result;
}

int reconcilePlayerDeliveries(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village_id = 1;
	const int player = 2;
	pushCoreFields(L, {"id", "operations", "request", "stockpile"});
	const int field_list = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_fields", {village_id, field_list}, 1);
	const int village = absoluteIndex(L, -1);
	if (!lua_toboolean(L, village) || !lua_istable(L, village))
		return pushFalseString(L, "unknown village");
	if (!playerIsPlayer(L, player))
		return pushFalseString(L, "player unavailable");
	lua_getfield(L, player, "get_player_name");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
	} else {
		lua_pushvalue(L, player);
		lua_call(L, 1, 1);
	}
	const int player_name = absoluteIndex(L, -1);
	lua_getfield(L, player, "get_inventory");
	if (!lua_isfunction(L, -1)) {
		return pushFalseString(L, "player unavailable");
	}
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	const int player_inventory = absoluteIndex(L, -1);
	lua_getfield(L, village, "operations");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, 1);
		return 1;
	}
	const int operations = absoluteIndex(L, -1);
	int stock_inventory = 0;
	lua_pushnil(L);
	while (lua_next(L, operations) != 0) {
		const int value_top = lua_gettop(L);
		const int operation = absoluteIndex(L, value_top);
		bool matches = lua_istable(L, operation) &&
					   fieldEqualsString(L, operation, "phase", "prepared") &&
					   fieldEqualsValue(L, operation, "player", player_name);
		if (matches) {
			lua_getfield(L, operation, "kind");
			const bool kind_delivery = lua_type(L, -1) == LUA_TSTRING &&
									   stringValue(L, -1) == "player_delivery";
			const bool kind_nil = lua_isnil(L, -1);
			lua_pop(L, 1);
			if (!kind_delivery) {
				lua_getfield(L, operation, "delivered");
				const bool delivered_string = lua_type(L, -1) == LUA_TSTRING;
				lua_pop(L, 1);
				lua_getfield(L, operation, "slot");
				const bool slot_number = lua_type(L, -1) == LUA_TNUMBER;
				lua_pop(L, 1);
				matches = kind_nil && delivered_string && slot_number;
			}
		}
		if (!matches) {
			lua_settop(L, value_top - 1);
			continue;
		}
		lua_getfield(L, operation, "kind");
		lua_pushliteral(L, "player_delivery");
		const bool kind_ok = luaValuesEqual(L, -1, -2);
		lua_pop(L, 2);
		lua_getfield(L, operation, "player_size");
		const int player_size = absoluteIndex(L, -1);
		const bool size_counter =
				validCounter(L, player_size, 1, kMaxPlayerInventorySlots);
		lua_pushliteral(L, "main");
		const int list = absoluteIndex(L, -1);
		if (!callMethod(L, player_inventory, "get_size", {list}, 1))
			lua_pushnil(L);
		const bool size_matches = lua_isnumber(L, -1) && lua_isnumber(L, player_size) &&
								  lua_tonumber(L, -1) == lua_tonumber(L, player_size);
		lua_pop(L, 1);
		lua_getfield(L, operation, "player_changes");
		const int player_changes = absoluteIndex(L, -1);
		const bool changes_player = validChanges(L, player_changes,
				lua_isnumber(L, player_size)
						? static_cast<int>(lua_tonumber(L, player_size))
						: 0);
		lua_getfield(L, operation, "stock_changes");
		const int stock_changes = absoluteIndex(L, -1);
		const bool changes_stock = validChanges(L, stock_changes, 32);
		lua_getfield(L, operation, "request_version");
		const int request_version = absoluteIndex(L, -1);
		lua_getfield(L, operation, "request_before");
		const int request_before = absoluteIndex(L, -1);
		lua_getfield(L, operation, "request_after");
		const int request_after = absoluteIndex(L, -1);
		const bool counters_ok =
				validCounter(L, request_version, 1, 2147483647) &&
				validCounter(L, request_before, 0, 999) &&
				lua_isnumber(L, request_after) && lua_isnumber(L, request_before) &&
				lua_tonumber(L, request_after) == lua_tonumber(L, request_before) + 1.0;
		lua_getfield(L, operation, "finishing");
		const bool finishing_boolean = lua_type(L, -1) == LUA_TBOOLEAN;
		lua_pop(L, 1);
		if (!kind_ok || !size_counter || !size_matches || !changes_player ||
				!changes_stock || !counters_ok || !finishing_boolean) {
			return pushFalseString(L, "a saved player delivery needs operator review");
		}
		lua_getfield(L, village, "request");
		const int request = absoluteIndex(L, -1);
		bool request_ok = validRequest(L, request);
		if (request_ok) {
			lua_getfield(L, request, "quantity");
			const double quantity = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			lua_getfield(L, operation, "finishing");
			const bool finishing = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			const bool finishing_matches =
					finishing == (lua_isnumber(L, request_after) &&
										 lua_tonumber(L, request_after) == quantity);
			request_ok =
					lua_isnumber(L, request_after) &&
					lua_tonumber(L, request_after) <= quantity && finishing_matches &&
					fieldEqualsField(L, request, "version", operation, "request_version");
			if (request_ok) {
				lua_getfield(L, request, "contributed");
				const bool contributed_before =
						!lua_isnumber(L, request_before) || !lua_isnumber(L, -1)
								? false
								: lua_tonumber(L, -1) == lua_tonumber(L, request_before);
				const bool contributed_after =
						!lua_isnumber(L, request_after) || !lua_isnumber(L, -1)
								? false
								: lua_tonumber(L, -1) == lua_tonumber(L, request_after);
				lua_pop(L, 1);
				request_ok = contributed_before || contributed_after;
			}
		}
		if (!request_ok)
			return pushFalseString(
					L, "delivery request changed; contact an administrator");
		if (!stock_inventory) {
			std::string error;
			stock_inventory = openStockpile(L, village, &error);
			if (!stock_inventory)
				return pushFalseString(L, error);
		}
		if (!changesMatch(L, player_changes, player_inventory) ||
				!changesMatch(L, stock_changes, stock_inventory))
			return pushFalseString(L,
					"a saved player delivery conflicts with changed inventory; contact an administrator");
		applyChanges(L, player_changes, player_inventory);
		applyChanges(L, stock_changes, stock_inventory);
		lua_getfield(L, request, "contributed");
		const bool contributed_equals_before =
				lua_isnumber(L, -1) && lua_isnumber(L, request_before) &&
				lua_tonumber(L, -1) == lua_tonumber(L, request_before);
		if (contributed_equals_before) {
			lua_pop(L, 1);
			lua_pushvalue(L, request_after);
			lua_setfield(L, request, "contributed");
		} else {
			lua_pop(L, 1);
		}
		if (truthyField(L, operation, "finishing")) {
			lua_getfield(L, operation, "player");
			lua_setfield(L, request, "rewarded_to");
		}
		setStringField(L, operation, "phase", "committed");
		pruneReceipts(L, village);
		if (!hasCoreFunction(L, "native_village_store_set_village_fields"))
			return pushFalseString(
					L, "delivery was applied but its recovery record could not be saved");
		lua_createtable(L, 0, 2);
		const int update = absoluteIndex(L, -1);
		lua_getfield(L, village, "operations");
		lua_setfield(L, update, "operations");
		lua_getfield(L, village, "request");
		lua_setfield(L, update, "request");
		callCoreResults(
				L, "native_village_store_set_village_fields", {village_id, update}, 1);
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saved)
			return pushFalseString(
					L, "delivery was applied but its recovery record could not be saved");
		lua_pushboolean(L, 1);
		lua_pushliteral(L, "recovered");
		return 2;
	}
	lua_pushboolean(L, 1);
	return 1;
}

int buildPlayerChanges(lua_State *L, int player, int delivered, int reward)
{
	lua_getfield(L, player, "get_inventory");
	if (!lua_isfunction(L, -1))
		return pushNilString(L, "Player inventory is outside the delivery limit");
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	const int inventory = absoluteIndex(L, -1);
	lua_pushliteral(L, "main");
	const int list = absoluteIndex(L, -1);
	callMethod(L, inventory, "get_size", {list}, 1);
	const double size = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (size < 1 || size > kMaxPlayerInventorySlots || std::floor(size) != size)
		return pushNilString(L, "Player inventory is outside the delivery limit");
	lua_createtable(L, 0, 0);
	const int before = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int after = absoluteIndex(L, -1);
	for (int index = 1; index <= static_cast<int>(size); ++index) {
		const int loop_top = lua_gettop(L);
		lua_pushnumber(L, index);
		const int index_value = absoluteIndex(L, -1);
		const std::string before_string = inventoryStackString(L, inventory, index_value);
		lua_pushlstring(L, before_string.data(), before_string.size());
		lua_rawseti(L, before, index);
		lua_pushlstring(L, before_string.data(), before_string.size());
		const int before_index = absoluteIndex(L, -1);
		pushItemStackFromValue(L, before_index);
		lua_rawseti(L, after, index);
		lua_settop(L, loop_top);
	}
	lua_getfield(L, player, "get_wield_index");
	if (!lua_isfunction(L, -1))
		return pushNilString(L, "Invalid wielded item slot");
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	if (lua_type(L, -1) != LUA_TNUMBER) {
		lua_pop(L, 1);
		return pushNilString(L, "Invalid wielded item slot");
	}
	const double wield_number = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (std::floor(wield_number) != wield_number || wield_number < 1 ||
			wield_number > size)
		return pushNilString(L, "Invalid wielded item slot");
	const int wield_index = static_cast<int>(wield_number);
	lua_rawgeti(L, after, wield_index);
	const int held = absoluteIndex(L, -1);
	const std::string held_name = luaItemStackName(L, held);
	const std::string delivered_name = luaItemStackName(L, delivered);
	if (luaItemStackIsEmpty(L, held) || held_name != delivered_name)
		return pushNilString(L, "Hold the exact requested item");
	itemStackTakeItem(L, held, luaItemStackCount(L, delivered));
	if (!luaItemStackIsEmpty(L, reward)) {
		pushItemStackFromValue(L, reward);
		const int remaining = absoluteIndex(L, -1);
		for (int index = 1; index <= static_cast<int>(size); ++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, after, index);
			const int stack = absoluteIndex(L, -1);
			if (!luaItemStackIsEmpty(L, stack) &&
					itemStackItemFits(L, stack, remaining)) {
				if (!callMethod(L, stack, "add_item", {remaining}, 1))
					lua_pushnil(L);
				lua_replace(L, remaining);
			}
			lua_settop(L, loop_top);
			if (luaItemStackIsEmpty(L, remaining))
				break;
		}
		for (int index = 1; index <= static_cast<int>(size); ++index) {
			if (luaItemStackIsEmpty(L, remaining))
				break;
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, after, index);
			const int stack = absoluteIndex(L, -1);
			if (luaItemStackIsEmpty(L, stack)) {
				if (!callMethod(L, stack, "add_item", {remaining}, 1))
					lua_pushnil(L);
				lua_replace(L, remaining);
			}
			lua_settop(L, loop_top);
		}
		if (!luaItemStackIsEmpty(L, remaining))
			return pushNilString(L, "Make room for the reward first");
	}
	lua_createtable(L, 0, 0);
	const int changes = absoluteIndex(L, -1);
	for (int index = 1; index <= static_cast<int>(size); ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, after, index);
		const int stack = absoluteIndex(L, -1);
		const std::string after_string = itemStackToString(L, stack);
		lua_rawgeti(L, before, index);
		const std::string before_string = stringValue(L, -1);
		if (after_string != before_string) {
			lua_createtable(L, 0, 2);
			const int change = absoluteIndex(L, -1);
			lua_pushlstring(L, before_string.data(), before_string.size());
			lua_setfield(L, change, "before");
			lua_pushlstring(L, after_string.data(), after_string.size());
			lua_setfield(L, change, "after");
			lua_rawseti(L, changes, index);
		}
		lua_settop(L, loop_top);
	}
	lua_pushvalue(L, changes);
	lua_pushnumber(L, size);
	return 2;
}

int completePlayerDelivery(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int session = 1;
	const int player = 2;
	if (!lua_istable(L, session)) {
		return pushFalseString(L, "This offer is no longer open");
	}
	lua_getfield(L, session, "village");
	const bool village_string = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	lua_getfield(L, session, "guid");
	const bool guid_ok = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
	lua_pop(L, 1);
	lua_getfield(L, session, "request_version");
	const bool version_ok = validCounter(L, -1, 0, 2147483647);
	lua_pop(L, 1);
	lua_getfield(L, session, "offer");
	const bool offer_ok = validCounter(L, -1, 1, 9007199254740000.0);
	lua_pop(L, 1);
	if (!village_string || !guid_ok || !version_ok || !offer_ok)
		return pushFalseString(L, "This offer is no longer open");
	lua_getfield(L, session, "object");
	const int object = absoluteIndex(L, -1);
	if (!playerIsPlayer(L, player) || !lua_toboolean(L, object))
		return pushFalseString(L, "This offer is no longer open");
	lua_getfield(L, object, "get_pos");
	const bool has_get_pos = lua_isfunction(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, object, "get_guid");
	const bool has_get_guid = lua_isfunction(L, -1) != 0;
	lua_pop(L, 1);
	if (!has_get_pos || !has_get_guid)
		return pushFalseString(L, "This offer is no longer open");
	lua_getfield(L, session, "village");
	const int session_village = absoluteIndex(L, -1);
	callApiResults(L, api, "reconcile_player_deliveries", {session_village, player}, 2);
	const int recovery_result = absoluteIndex(L, -1);
	const int recovered = absoluteIndex(L, -2);
	if (!lua_toboolean(L, recovered)) {
		lua_pushnil(L);
		lua_pushvalue(L, recovery_result);
		return 2;
	}
	if (lua_type(L, recovery_result) == LUA_TSTRING &&
			stringValue(L, recovery_result) == "recovered") {
		lua_pushboolean(L, 1);
		lua_pushliteral(L, "Your previous delivery was recovered; open a new offer");
		return 2;
	}
	pushCoreFields(L, {"id", "operations", "request", "stockpile"});
	const int field_list = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_fields", {session_village, field_list}, 1);
	const int village = absoluteIndex(L, -1);
	int request = 0;
	if (lua_toboolean(L, village) && lua_istable(L, village)) {
		lua_getfield(L, village, "request");
		request = absoluteIndex(L, -1);
	} else {
		lua_pushnil(L);
		request = absoluteIndex(L, -1);
	}
	lua_getfield(L, object, "get_guid");
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	lua_getfield(L, session, "guid");
	const bool guid_matches = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	bool is_current_target = false;
	if (guid_matches) {
		lua_getfield(L, player, "get_pos");
		lua_pushvalue(L, player);
		lua_call(L, 1, 1);
		const int player_pos = absoluteIndex(L, -1);
		lua_getfield(L, object, "get_pos");
		lua_pushvalue(L, object);
		lua_call(L, 1, 1);
		const int object_pos = absoluteIndex(L, -1);
		lua_pushnumber(L, 4);
		const int range = absoluteIndex(L, -1);
		is_current_target =
				(lua_toboolean(L, player_pos) && lua_toboolean(L, object_pos))
						? apiCallTruthy(L, api, "near", {player_pos, object_pos, range})
						: false;
	}
	bool request_valid = validRequest(L, request);
	if (request_valid) {
		lua_getfield(L, request, "contributed");
		const double contributed = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
		lua_pop(L, 1);
		lua_getfield(L, request, "quantity");
		const double quantity = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
		lua_pop(L, 1);
		request_valid = contributed < quantity && guid_matches && is_current_target;
		if (request_valid) {
			lua_getfield(L, session, "request_version");
			lua_getfield(L, request, "version");
			request_valid = luaValuesEqual(L, -1, -2);
			lua_pop(L, 2);
		}
	}
	if (!request_valid)
		return pushFalseString(L, "This offer is no longer open");
	lua_getfield(L, session, "offer");
	std::string offer_text = luaValueString(L, -1);
	lua_getfield(L, request, "version");
	std::string version_text = luaValueString(L, -1);
	const std::string nonce =
			stringValue(L, session_village) + ":" + offer_text + ":" + version_text;
	lua_getfield(L, village, "operations");
	if (!lua_toboolean(L, -1) || !lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int operations = absoluteIndex(L, -1);
	lua_pushvalue(L, operations);
	lua_setfield(L, village, "operations");
	lua_pushlstring(L, nonce.data(), nonce.size());
	lua_gettable(L, operations);
	if (lua_toboolean(L, -1)) {
		lua_pushnil(L);
		lua_pushliteral(L, "already committed");
		return 2;
	}
	lua_pop(L, 1);
	int pending_count = 0;
	lua_pushnil(L);
	while (lua_next(L, operations) != 0) {
		const int value_top = lua_gettop(L);
		const int operation = absoluteIndex(L, value_top);
		bool prepared = lua_istable(L, operation) &&
						fieldEqualsString(L, operation, "phase", "prepared");
		if (prepared) {
			lua_getfield(L, operation, "kind");
			const bool kind_delivery = lua_type(L, -1) == LUA_TSTRING &&
									   stringValue(L, -1) == "player_delivery";
			const bool kind_nil = lua_isnil(L, -1);
			lua_pop(L, 1);
			if (kind_delivery) {
				++pending_count;
			} else if (kind_nil) {
				lua_getfield(L, operation, "delivered");
				const bool delivered_string = lua_type(L, -1) == LUA_TSTRING;
				lua_pop(L, 1);
				lua_getfield(L, operation, "slot");
				const bool slot_number = lua_type(L, -1) == LUA_TNUMBER;
				lua_pop(L, 1);
				if (delivered_string && slot_number)
					++pending_count;
			}
		}
		lua_settop(L, value_top - 1);
	}
	if (pending_count > 0) {
		lua_pushnil(L);
		lua_pushliteral(L, "A player delivery is awaiting recovery");
		return 2;
	}
	lua_getfield(L, player, "get_wielded_item");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
	} else {
		lua_pushvalue(L, player);
		lua_call(L, 1, 1);
	}
	const int held = absoluteIndex(L, -1);
	if (!lua_toboolean(L, held)) {
		lua_pushnil(L);
		lua_pushliteral(L, "Hold the exact requested item");
		return 2;
	}
	const std::string held_name = luaItemStackName(L, held);
	lua_getfield(L, request, "item");
	lua_pushlstring(L, held_name.data(), held_name.size());
	const bool held_matches = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	if (!lua_toboolean(L, held) || luaItemStackIsEmpty(L, held) || !held_matches) {
		lua_pushnil(L);
		lua_pushliteral(L, "Hold the exact requested item");
		return 2;
	}
	lua_getfield(L, request, "actor");
	const int actor = absoluteIndex(L, -1);
	callApiResults(L, api, "get_stockpile", {session_village, actor}, 1);
	const int slots = absoluteIndex(L, -1);
	callApiResults(L, api, "get_stockpile_slot_locks", {session_village, actor}, 1);
	const int locks = absoluteIndex(L, -1);
	if (!lua_toboolean(L, slots) || !lua_toboolean(L, locks) || !lua_istable(L, slots) ||
			!lua_istable(L, locks)) {
		lua_pushnil(L);
		lua_pushliteral(L, "Stockpile unavailable or protected");
		return 2;
	}
	pushItemStackFromValue(L, held);
	const int delivered = absoluteIndex(L, -1);
	itemStackSetCount(L, delivered, 1);
	int destination = 0;
	for (std::size_t index = 1, count = lua_objlen(L, slots); index <= count; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, slots, static_cast<lua_Integer>(index));
		const int value = absoluteIndex(L, -1);
		lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
		const bool locked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!locked && pushItemStackFromValue(L, value)) {
			const int candidate = absoluteIndex(L, -1);
			if (itemStackItemFits(L, candidate, delivered))
				destination = static_cast<int>(index);
		}
		lua_settop(L, loop_top);
		if (destination)
			break;
	}
	if (!destination) {
		lua_pushnil(L);
		lua_pushliteral(L, "Stockpile has no unlocked space; your item was not taken");
		return 2;
	}
	lua_createtable(L, 0, 0);
	const int stock_before = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int stock_after = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, slots); index <= count; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, slots, static_cast<lua_Integer>(index));
		const int value = absoluteIndex(L, -1);
		pushItemStackFromValue(L, value);
		lua_rawseti(L, stock_before, static_cast<int>(index));
		pushItemStackFromValue(L, value);
		lua_rawseti(L, stock_after, static_cast<int>(index));
		lua_settop(L, loop_top);
	}
	lua_rawgeti(L, stock_after, destination);
	const int destination_stack = absoluteIndex(L, -1);
	itemStackAddItem(L, destination_stack, delivered);
	lua_getfield(L, request, "contributed");
	const double contributed = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	lua_getfield(L, request, "quantity");
	const double quantity = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	const bool finishing = contributed + 1 == quantity;
	if (finishing)
		lua_getfield(L, request, "reward");
	else
		lua_pushliteral(L, "");
	const int reward = absoluteIndex(L, -1);
	pushItemStackFromValue(L, reward);
	const int reward_stack = absoluteIndex(L, -1);
	int reward_slot = 0;
	if (!luaItemStackIsEmpty(L, reward_stack)) {
		const std::string reward_name = luaItemStackName(L, reward_stack);
		for (std::size_t index = 1, count = lua_objlen(L, stock_after); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
			const bool locked = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!locked) {
				lua_rawgeti(L, stock_after, static_cast<lua_Integer>(index));
				const int candidate = absoluteIndex(L, -1);
				if (luaItemStackName(L, candidate) == reward_name &&
						sameReward(L, candidate, reward_stack))
					reward_slot = static_cast<int>(index);
			}
			lua_settop(L, loop_top);
			if (reward_slot)
				break;
		}
		if (!reward_slot) {
			lua_pushnil(L);
			lua_pushliteral(
					L, "The promised reward is sold out; your item was not taken");
			return 2;
		}
		lua_rawgeti(L, stock_after, reward_slot);
		const int reward_stack_at = absoluteIndex(L, -1);
		itemStackTakeItem(L, reward_stack_at, luaItemStackCount(L, reward_stack));
	}
	lua_createtable(L, 0, 0);
	const int stock_changes = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, stock_after); index <= count;
			++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, stock_after, static_cast<lua_Integer>(index));
		const int after = absoluteIndex(L, -1);
		const std::string after_string = itemStackToString(L, after);
		lua_rawgeti(L, stock_before, static_cast<lua_Integer>(index));
		const int before = absoluteIndex(L, -1);
		const std::string before_string = itemStackToString(L, before);
		if (before_string != after_string) {
			lua_createtable(L, 0, 2);
			const int change = absoluteIndex(L, -1);
			lua_pushlstring(L, before_string.data(), before_string.size());
			lua_setfield(L, change, "before");
			lua_pushlstring(L, after_string.data(), after_string.size());
			lua_setfield(L, change, "after");
			lua_rawseti(L, stock_changes, static_cast<int>(index));
		}
		lua_settop(L, loop_top);
	}
	// Build player changes via helper.
	{
		// buildPlayerChanges(L, player, delivered, reward) pushes 2 results.
		const int changes = buildPlayerChanges(L, player, delivered, reward_stack);
		(void)changes;
	}
	const int player_size_value = absoluteIndex(L, -1);
	const int player_changes = absoluteIndex(L, -2);
	if (!lua_toboolean(L, player_changes)) {
		lua_pushnil(L);
		lua_pushvalue(L, player_size_value);
		return 2;
	}
	bool changes_empty = true;
	if (lua_istable(L, player_changes)) {
		lua_pushnil(L);
		if (lua_next(L, player_changes) != 0) {
			changes_empty = false;
			lua_pop(L, 2);
		}
	}
	if (changes_empty) {
		lua_pushnil(L);
		lua_pushliteral(L, "The delivery reward matches the item being offered");
		return 2;
	}
	lua_getfield(L, village, "stockpile");
	const int stockpile_pos = absoluteIndex(L, -1);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "get_meta");
	lua_pushvalue(L, stockpile_pos);
	lua_call(L, 1, 1);
	const int meta = absoluteIndex(L, -1);
	if (!callMethod(L, meta, "get_inventory", {}, 1)) {
		lua_pushnil(L);
		lua_pushliteral(L, "Stockpile changed; inspect the village stockpile");
		return 2;
	}
	const int inventory = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, stock_changes) != 0) {
		const int value_top = lua_gettop(L);
		const int index = absoluteIndex(L, value_top - 1);
		const int change = absoluteIndex(L, value_top);
		const std::string current = inventoryStackString(L, inventory, index);
		const std::string before = stringField(L, change, "before");
		lua_rawgeti(L, locks, static_cast<int>(lua_tonumber(L, index)));
		const bool locked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_settop(L, value_top - 1);
		if (current != before || locked) {
			lua_pushnil(L);
			lua_pushliteral(L, "Stockpile changed; inspect the village stockpile");
			return 2;
		}
	}
	lua_getfield(L, player, "get_inventory");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		lua_pushliteral(L, "This offer is no longer open");
		return 2;
	}
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	const int current_inventory = absoluteIndex(L, -1);
	if (!changesMatch(L, player_changes, current_inventory)) {
		lua_pushnil(L);
		lua_pushliteral(L, "Player inventory changed; open the offer again");
		return 2;
	}
	lua_getfield(L, player, "get_player_name");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		lua_pushliteral(L, "This offer is no longer open");
		return 2;
	}
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	const int player_name = absoluteIndex(L, -1);
	lua_createtable(L, 0, 12);
	const int operation = absoluteIndex(L, -1);
	setStringField(L, operation, "kind", "player_delivery");
	setStringField(L, operation, "phase", "prepared");
	lua_pushvalue(L, player_name);
	lua_setfield(L, operation, "player");
	lua_pushvalue(L, player_size_value);
	lua_setfield(L, operation, "player_size");
	lua_pushvalue(L, player_changes);
	lua_setfield(L, operation, "player_changes");
	lua_pushvalue(L, stock_changes);
	lua_setfield(L, operation, "stock_changes");
	lua_getfield(L, request, "version");
	lua_setfield(L, operation, "request_version");
	lua_getfield(L, request, "contributed");
	lua_setfield(L, operation, "request_before");
	setNumberField(L, operation, "request_after", contributed + 1);
	setBoolField(L, operation, "finishing", finishing);
	lua_pushlstring(L, nonce.data(), nonce.size());
	lua_pushvalue(L, operation);
	lua_settable(L, operations);
	if (!hasCoreFunction(L, "native_village_store_set_village_fields")) {
		lua_pushnil(L);
		lua_pushliteral(L, "Could not save delivery intent; nothing was changed");
		return 2;
	}
	lua_createtable(L, 0, 2);
	const int update = absoluteIndex(L, -1);
	lua_getfield(L, village, "operations");
	lua_setfield(L, update, "operations");
	lua_getfield(L, village, "request");
	lua_setfield(L, update, "request");
	callCoreResults(
			L, "native_village_store_set_village_fields", {session_village, update}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_getfield(L, village, "id");
		const int village_id = absoluteIndex(L, -1);
		lua_pushlstring(L, nonce.data(), nonce.size());
		const int nonce_index = absoluteIndex(L, -1);
		callApiResults(
				L, api, "_verify_operation", {village_id, nonce_index, operation}, 2);
		const int verify_error = absoluteIndex(L, -1);
		const int verified = absoluteIndex(L, -2);
		const bool strict_false =
				lua_type(L, verified) == LUA_TBOOLEAN && !lua_toboolean(L, verified);
		const bool strict_true =
				lua_type(L, verified) == LUA_TBOOLEAN && lua_toboolean(L, verified);
		if (strict_false) {
			lua_pushlstring(L, nonce.data(), nonce.size());
			lua_pushnil(L);
			lua_settable(L, operations);
			lua_pushnil(L);
			lua_pushliteral(L, "Could not save delivery intent; nothing was changed");
			return 2;
		}
		if (!strict_true) {
			std::string message =
					"Delivery intent could not be verified; retry after storage recovers";
			if (lua_toboolean(L, verify_error))
				message += ": " + luaValueString(L, verify_error);
			lua_pushnil(L);
			lua_pushlstring(L, message.data(), message.size());
			return 2;
		}
	}
	callApiResults(L, api, "reconcile_player_deliveries", {session_village, player}, 2);
	const int commit_error = absoluteIndex(L, -1);
	const int committed = absoluteIndex(L, -2);
	if (!lua_toboolean(L, committed)) {
		lua_pushnil(L);
		lua_pushvalue(L, commit_error);
		return 2;
	}
	lua_pushboolean(L, 1);
	if (finishing)
		lua_pushliteral(L, "Delivery complete");
	else
		lua_pushliteral(L, "Thank you for helping the village");
	return 2;
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_delivery_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	setClosureField(L, api, "reconcile_player_deliveries", reconcilePlayerDeliveries);
	setClosureField(L, api, "complete_player_delivery", completePlayerDelivery);
	return 0;
}
