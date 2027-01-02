// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_content.h"
#include "gamedef.h"
#include "inventory.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
bool integer(lua_State *L, int index, double minimum, double maximum, int &value)
{
	if (lua_type(L, index) != LUA_TNUMBER)
		return false;
	const double number = lua_tonumber(L, index);
	if (!std::isfinite(number) || std::floor(number) != number || number < minimum ||
			number > maximum)
		return false;
	value = static_cast<int>(number);
	return true;
}

bool count_map(lua_State *L, int index, std::map<int, int> &result)
{
	if (!lua_istable(L, index))
		return false;
	lua_pushnil(L);
	while (lua_next(L, index)) {
		int id, count;
		if (!integer(L, -2, 1, 4, id) || !integer(L, -1, 0, 99, count)) {
			lua_pop(L, 2);
			return false;
		}
		result.emplace(id, count);
		lua_pop(L, 1);
	}
	return !result.empty() && result.size() <= 4;
}

bool table_subset_equal(lua_State *L, int first, int second)
{
	lua_pushnil(L);
	while (lua_next(L, first)) {
		lua_pushvalue(L, -2);
		lua_gettable(L, second);
		const bool equal = lua_equal(L, -1, -2);
		lua_pop(L, 2);
		if (!equal) {
			lua_pop(L, 1);
			return false;
		}
	}
	return true;
}

int result(lua_State *L, bool value)
{
	lua_pushboolean(L, value);
	return 1;
}
}

int ModApiFmMob::l_native_earth_market_valid_count_map(lua_State *L)
{
	std::map<int, int> counts;
	return result(L, count_map(L, 1, counts));
}

int ModApiFmMob::l_native_earth_market_same_counts(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2))
		return result(L, false);
	return result(L, table_subset_equal(L, 1, 2) && table_subset_equal(L, 2, 1));
}

int ModApiFmMob::l_native_earth_market_valid_counts(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2))
		return result(L, false);
	std::set<int> expected;
	for (int i = 1, count = lua_objlen(L, 2); i <= count; ++i) {
		lua_rawgeti(L, 2, i);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return result(L, false);
		}
		lua_getfield(L, -1, "id");
		int id;
		const bool valid = integer(L, -1, 1, 4, id);
		lua_pop(L, 2);
		if (!valid)
			return result(L, false);
		expected.insert(id);
	}
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		int id, count;
		if (!integer(L, -2, 1, 4, id) || !integer(L, -1, 0, 99, count) ||
				expected.erase(id) == 0) {
			lua_pop(L, 2);
			return result(L, false);
		}
		lua_pop(L, 1);
	}
	return result(L, expected.empty());
}

int ModApiFmMob::l_native_earth_market_valid_transition(lua_State *L)
{
	std::map<int, int> before, after;
	int id;
	if (!count_map(L, 1, before) || !count_map(L, 2, after) || !integer(L, 3, 1, 4, id))
		return result(L, false);
	const auto entry = before.find(id);
	if (entry == before.end() || entry->second < 1)
		return result(L, false);
	--entry->second;
	return result(L, before == after);
}

int ModApiFmMob::l_native_earth_market_valid_changes(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TNUMBER)
		return result(L, false);
	const double size = lua_tonumber(L, 2);
	if (!std::isfinite(size) || std::floor(size) != size || size < 1 || size > 64)
		return result(L, false);
	int count = 0;
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		int index;
		if (++count > 64 || !integer(L, -2, 1, size, index) || !lua_istable(L, -1)) {
			lua_pop(L, 2);
			return result(L, false);
		}
		const int change = lua_gettop(L);
		for (const char *name : {"before", "after"}) {
			lua_getfield(L, change, name);
			if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) > 1024) {
				lua_pop(L, 3);
				return result(L, false);
			}
			size_t length;
			const char *raw = lua_tolstring(L, -1, &length);
			const ItemStack item = read_item(L, -1, getGameDef(L)->idef());
			const bool same = item.getItemString() == std::string(raw, length);
			lua_pop(L, 1);
			if (!same) {
				lua_pop(L, 2);
				return result(L, false);
			}
		}
		lua_pop(L, 1);
	}
	return result(L, count > 0);
}

int ModApiFmMob::l_native_earth_market_plan_purchase(lua_State *L)
{
	auto *idef = getGameDef(L)->idef();
	const ItemStack sale = read_item(L, 2, idef);
	const ItemStack price = read_item(L, 3, idef);
	auto fail = [&](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	lua_getfield(L, 1, "get_inventory");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1))
		return fail("Player inventory is unavailable");
	const int inventory = lua_gettop(L);
	lua_getfield(L, inventory, "get_size");
	lua_pushvalue(L, inventory);
	lua_pushliteral(L, "main");
	lua_call(L, 2, 1);
	int size;
	if (!integer(L, -1, 1, 64, size))
		return fail("Player inventory size is unsupported");
	lua_pop(L, 1);
	std::vector<ItemStack> after;
	std::vector<std::string> before;
	after.reserve(size);
	before.reserve(size);
	for (int index = 1; index <= size; ++index) {
		lua_getfield(L, inventory, "get_stack");
		lua_pushvalue(L, inventory);
		lua_pushliteral(L, "main");
		lua_pushinteger(L, index);
		lua_call(L, 3, 1);
		after.push_back(read_item(L, -1, idef));
		before.push_back(after.back().getItemString());
		lua_pop(L, 1);
	}
	auto same_type = [](ItemStack first, ItemStack second) {
		if (first.empty() || second.empty())
			return first.empty() && second.empty();
		first.count = 1;
		second.count = 1;
		return first.getItemString() == second.getItemString();
	};
	unsigned paid = 0;
	for (ItemStack &stack : after) {
		if (!same_type(stack, price))
			continue;
		const unsigned count = std::min<unsigned>(price.count - paid, stack.count);
		stack.remove(count);
		paid += count;
		if (paid == price.count)
			break;
	}
	if (paid < price.count)
		return fail("You do not have the payment item");
	unsigned remaining = sale.count;
	for (ItemStack &stack : after) {
		if (!remaining)
			break;
		if (same_type(stack, sale)) {
			const unsigned count = std::min<unsigned>(remaining, stack.freeSpace(idef));
			stack.count += count;
			remaining -= count;
		}
	}
	for (ItemStack &stack : after) {
		if (!remaining)
			break;
		if (stack.empty()) {
			const unsigned count = std::min<unsigned>(remaining, sale.getStackMax(idef));
			stack = sale;
			stack.count = count;
			remaining -= count;
		}
	}
	if (remaining)
		return fail("Make room for the purchase first");
	lua_newtable(L);
	const int changes = lua_gettop(L);
	for (int index = 1; index <= size; ++index) {
		const std::string current = after[index - 1].getItemString();
		if (before[index - 1] == current)
			continue;
		lua_createtable(L, 0, 2);
		lua_pushlstring(L, before[index - 1].data(), before[index - 1].size());
		lua_setfield(L, -2, "before");
		lua_pushlstring(L, current.data(), current.size());
		lua_setfield(L, -2, "after");
		lua_rawseti(L, changes, index);
	}
	lua_pushnil(L);
	lua_pushinteger(L, size);
	lua_pushvalue(L, inventory);
	return 4;
}

int ModApiFmMob::l_native_earth_market_apply_changes(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TTABLE);
	auto *idef = getGameDef(L)->idef();
	auto failure = [&](const char *message) {
		lua_pushboolean(L, false);
		lua_pushstring(L, message);
		return 2;
	};
	auto get_current = [&](int index) {
		lua_getfield(L, 1, "get_stack");
		lua_pushvalue(L, 1);
		lua_pushliteral(L, "main");
		lua_pushvalue(L, index);
		lua_call(L, 3, 1);
		const std::string current = read_item(L, -1, idef).getItemString();
		lua_pop(L, 1);
		return current;
	};
	for (int pass = 0; pass < 2; ++pass) {
		lua_pushnil(L);
		while (lua_next(L, 2)) {
			const int change = lua_gettop(L);
			const int index = change - 1;
			const std::string current = get_current(index);
			lua_getfield(L, change, "before");
			size_t before_length;
			const char *before_value = luaL_checklstring(L, -1, &before_length);
			const std::string before(before_value, before_length);
			lua_pop(L, 1);
			lua_getfield(L, change, "after");
			size_t after_length;
			const char *after_value = luaL_checklstring(L, -1, &after_length);
			const std::string after(after_value, after_length);
			lua_pop(L, 1);
			if (pass == 0 && current != before && current != after)
				return failure(
						"player inventory changed during purchase recovery; contact an administrator");
			if (pass == 1 && current == before) {
				lua_getfield(L, 1, "set_stack");
				lua_pushvalue(L, 1);
				lua_pushliteral(L, "main");
				lua_pushvalue(L, index);
				lua_pushlstring(L, after.data(), after.size());
				if (lua_pcall(L, 4, 0, 0) != 0)
					return failure("market purchase inventory recovery will retry");
			}
			lua_pop(L, 1);
		}
	}
	lua_pushboolean(L, true);
	return 1;
}
