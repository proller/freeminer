// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr std::size_t MAX_STOCKS = 256;
constexpr const char *STOCK_PREFIX = "venue_meal_stock:";
constexpr const char *PENDING_PREFIX = "meal_pending:";

int absoluteIndex(lua_State *L, int index)
{
	return index > 0 ? index : lua_gettop(L) + index + 1;
}

int pushFailure(lua_State *L, const char *message)
{
	lua_pushboolean(L, false);
	lua_pushstring(L, message);
	return 2;
}

bool itemStackIsEmpty(lua_State *L, int stack)
{
	stack = absoluteIndex(L, stack);
	lua_getfield(L, stack, "is_empty");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return true;
	}
	lua_pushvalue(L, stack);
	lua_call(L, 1, 1);
	const bool empty = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return empty;
}

std::string itemStackString(lua_State *L, int stack)
{
	stack = absoluteIndex(L, stack);
	lua_getfield(L, stack, "to_string");
	lua_pushvalue(L, stack);
	lua_call(L, 1, 1);
	size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	std::string result = value ? std::string(value, length) : std::string();
	lua_pop(L, 1);
	return result;
}

int itemStackCount(lua_State *L, int stack)
{
	stack = absoluteIndex(L, stack);
	lua_getfield(L, stack, "get_count");
	lua_pushvalue(L, stack);
	lua_call(L, 1, 1);
	const int count = static_cast<int>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	return count;
}

int pushItemStack(lua_State *L, int source)
{
	source = absoluteIndex(L, source);
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, source);
	lua_call(L, 1, 1);
	return luaL_ref(L, LUA_REGISTRYINDEX);
}

void setItemStackCount(lua_State *L, int stack_ref, int count)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, stack_ref);
	lua_getfield(L, -1, "set_count");
	lua_pushvalue(L, -2);
	lua_pushinteger(L, count);
	lua_call(L, 2, 0);
	lua_pop(L, 1);
}

void takeItemStackItem(lua_State *L, int stack_ref, int count)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, stack_ref);
	lua_getfield(L, -1, "take_item");
	lua_pushvalue(L, -2);
	lua_pushinteger(L, count);
	lua_call(L, 2, 1);
	lua_pop(L, 2);
}

bool validVenueKey(const char *key, std::size_t length)
{
	if (length == 0 || length > 128)
		return false;
	for (std::size_t i = 0; i < length; ++i) {
		const unsigned char ch = key[i];
		if (!(std::isdigit(ch) || ch == ':' || ch == 'n' || ch == 'w' || ch == 'r' ||
					ch == 'f'))
			return false;
	}
	return true;
}

bool validPosition(lua_State *L, int index)
{
	if (!lua_istable(L, index))
		return false;
	index = absoluteIndex(L, index);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, index, axis);
		const double value = lua_tonumber(L, -1);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER && std::isfinite(value) &&
						   std::floor(value) == value && std::abs(value) <= 2147483000.0;
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

bool readStorageString(
		lua_State *L, int storage, const std::string &key, std::string &value)
{
	storage = absoluteIndex(L, storage);
	lua_getfield(L, storage, "get_string");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, storage);
	lua_pushlstring(L, key.data(), key.size());
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		return false;
	}
	size_t length = 0;
	const char *data = lua_tolstring(L, -1, &length);
	value.assign(data, length);
	lua_pop(L, 1);
	return true;
}

bool decode(lua_State *L, const std::string &encoded)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "deserialize");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushlstring(L, encoded.data(), encoded.size());
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool storageTable(lua_State *L, int storage)
{
	storage = absoluteIndex(L, storage);
	lua_getfield(L, storage, "to_table");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, storage);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, "fields");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return false;
	}
	lua_remove(L, -2);
	return true;
}

bool parsePositionInteger(const std::string &text, double &value)
{
	if (text.empty())
		return false;
	const std::size_t first_digit = text.front() == '-' ? 1 : 0;
	if (first_digit == text.size())
		return false;
	for (std::size_t i = first_digit; i < text.size(); ++i) {
		if (!std::isdigit(static_cast<unsigned char>(text[i])))
			return false;
	}
	errno = 0;
	char *end = nullptr;
	const long long parsed = std::strtoll(text.c_str(), &end, 10);
	if (errno == ERANGE || end != text.c_str() + text.size() ||
			std::abs(static_cast<double>(parsed)) > 2147483000.0)
		return false;
	value = static_cast<double>(parsed);
	return true;
}

bool readFinitePosition(lua_State *L, int position, double &x, double &y, double &z)
{
	if (!lua_istable(L, position))
		return false;
	position = absoluteIndex(L, position);
	auto read = [&](const char *axis, double &value) {
		lua_getfield(L, position, axis);
		const bool numeric = lua_type(L, -1) == LUA_TNUMBER;
		value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return numeric && std::isfinite(value);
	};
	return read("x", x) && read("y", y) && read("z", z);
}

bool mappedFoodVenueNear(
		lua_State *L, int nearby_ref, int position_ref, const std::string &venue_key)
{
	lua_pushvalue(L, nearby_ref);
	lua_rawgeti(L, LUA_REGISTRYINDEX, position_ref);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int entries = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, entries) != 0) {
		bool matches = false;
		if (lua_istable(L, -1)) {
			const int entry = absoluteIndex(L, -1);
			lua_getfield(L, entry, "key");
			const bool key_matches = lua_type(L, -1) == LUA_TSTRING &&
									 std::string(lua_tostring(L, -1)) == venue_key;
			lua_pop(L, 1);
			if (key_matches) {
				lua_getfield(L, entry, "anchor");
				if (lua_istable(L, -1)) {
					const int anchor = absoluteIndex(L, -1);
					lua_getfield(L, anchor, "kind");
					const bool food_kind =
							lua_type(L, -1) == LUA_TNUMBER && lua_tointeger(L, -1) == 6;
					lua_pop(L, 1);
					if (food_kind) {
						lua_getfield(L, anchor, "pos");
						double ax, ay, az, px, py, pz;
						lua_rawgeti(L, LUA_REGISTRYINDEX, position_ref);
						const bool valid = readFinitePosition(L, -1, px, py, pz) &&
										   readFinitePosition(L, -2, ax, ay, az);
						lua_pop(L, 1);
						if (valid) {
							const double dx = px - ax, dy = py - ay, dz = pz - az;
							matches = dx * dx + dy * dy + dz * dz <= 25.0 * 25.0;
						}
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		if (matches) {
			lua_pop(L, 1); // iteration key
			lua_pop(L, 1); // entries table
			return true;
		}
	}
	lua_pop(L, 1);
	return false;
}

int commandReply(lua_State *L, bool success, const char *message)
{
	lua_settop(L, 2);
	lua_pushboolean(L, success);
	lua_pushstring(L, message);
	return 2;
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_meal_stock_load(lua_State *L)
{
	luaL_checkany(L, 1);
	size_t key_length = 0;
	const char *venue_key = luaL_checklstring(L, 2, &key_length);
	if (!validVenueKey(venue_key, key_length))
		return pushFailure(L, "invalid food venue key");
	const std::string key =
			std::string(STOCK_PREFIX) + std::string(venue_key, key_length);
	std::string raw;
	if (!readStorageString(L, 1, key, raw))
		return pushFailure(L, "food stock storage is unavailable");
	if (raw.empty()) {
		lua_pushnil(L);
		return 1;
	}
	if (raw.size() > 512 || !decode(L, raw) || !lua_istable(L, -1))
		return pushFailure(L, raw.size() > 512 ? "food stock record is oversized"
											   : "food stock record is invalid");
	const int record = absoluteIndex(L, -1);
	lua_getfield(L, record, "version");
	const bool version = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
	lua_pop(L, 1);
	lua_getfield(L, record, "pos");
	const bool position = validPosition(L, -1);
	lua_pop(L, 1);
	auto validStringField = [&](const char *name, std::size_t minimum,
									std::size_t maximum) {
		lua_getfield(L, record, name);
		std::size_t length = 0;
		lua_tolstring(L, -1, &length);
		const bool valid =
				lua_type(L, -1) == LUA_TSTRING && length >= minimum && length <= maximum;
		lua_pop(L, 1);
		return valid;
	};
	const bool valid = version && position && validStringField("owner", 1, 64) &&
					   validStringField("list", 1, 32) &&
					   validStringField("node", 1, 128) &&
					   validStringField("container_owner", 0, 64);
	if (!valid)
		return pushFailure(L, "food stock record is invalid");
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_prepare(lua_State *L)
{
	luaL_checkany(L, 1); // mod storage
	size_t venue_length = 0;
	const char *venue_key = luaL_checklstring(L, 2, &venue_length);
	luaL_checkany(L, 3); // native mob object
	const int base = lua_gettop(L);

	lua_pushcfunction(L, l_native_earth_citizen_meal_stock_load);
	lua_pushvalue(L, 1);
	lua_pushlstring(L, venue_key, venue_length);
	lua_call(L, 2, 2);
	if (!lua_istable(L, -2)) {
		if (lua_isboolean(L, -2) && !lua_toboolean(L, -2)) {
			lua_pushnil(L);
			lua_pushvalue(L, -2);
		}
		return 2;
	}
	lua_pop(L, 1); // unused error result
	const int record_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_settop(L, base);

	auto fail = [&](const char *message) {
		lua_settop(L, base);
		luaL_unref(L, LUA_REGISTRYINDEX, record_ref);
		return pushFailure(L, message);
	};

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
		lua_getfield(L, -1, "pos");
		lua_getfield(L, -2, "owner");
		lua_remove(L, -3);
		lua_call(L, 2, 1);
		const bool protected_position = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (protected_position)
			return fail("registered food stock is protected");
	} else {
		lua_pop(L, 1);
	}

	lua_pushcfunction(L, l_native_earth_citizen_inventory_at);
	lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
	lua_getfield(L, -1, "pos");
	lua_remove(L, -2);
	lua_call(L, 1, 4);
	if (lua_isnil(L, -4))
		return fail("registered food stock is unloaded or unavailable");
	const int owner_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const int node_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const int list_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const int inventory_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	auto releaseInventory = [&]() {
		luaL_unref(L, LUA_REGISTRYINDEX, inventory_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, list_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, owner_ref);
	};

	auto fieldEqualsRef = [&](const char *field, int ref) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
		lua_getfield(L, -1, field);
		lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
		const bool equal = lua_type(L, -1) == LUA_TSTRING &&
						   lua_type(L, -2) == LUA_TSTRING && lua_equal(L, -1, -2);
		lua_pop(L, 3);
		return equal;
	};
	if (!fieldEqualsRef("list", list_ref) || !fieldEqualsRef("node", node_ref) ||
			!fieldEqualsRef("container_owner", owner_ref)) {
		releaseInventory();
		return fail("registered food container changed");
	}

	lua_rawgeti(L, LUA_REGISTRYINDEX, inventory_ref);
	lua_getfield(L, -1, "get_size");
	lua_pushvalue(L, -2);
	lua_rawgeti(L, LUA_REGISTRYINDEX, list_ref);
	lua_call(L, 2, 1);
	const lua_Integer size = luaL_checkinteger(L, -1);
	lua_pop(L, 2); // size and inventory
	for (lua_Integer slot = 1; slot <= size && slot <= 64; ++slot) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, inventory_ref);
		lua_getfield(L, -1, "get_stack");
		lua_pushvalue(L, -2);
		lua_rawgeti(L, LUA_REGISTRYINDEX, list_ref);
		lua_pushinteger(L, slot);
		lua_call(L, 3, 1);
		const int current_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_pop(L, 1); // inventory object left by the method call
		lua_rawgeti(L, LUA_REGISTRYINDEX, current_ref);
		const bool empty = itemStackIsEmpty(L, -1);
		lua_pop(L, 1);
		if (empty) {
			luaL_unref(L, LUA_REGISTRYINDEX, current_ref);
			continue;
		}

		lua_rawgeti(L, LUA_REGISTRYINDEX, current_ref);
		const int food_ref = pushItemStack(L, -1);
		lua_pop(L, 1);
		setItemStackCount(L, food_ref, 1);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "can_feed_native_mob");
		lua_remove(L, -2);
		bool edible = false;
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, 3);
			lua_rawgeti(L, LUA_REGISTRYINDEX, food_ref);
			lua_call(L, 2, 1);
			edible = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		if (!edible) {
			luaL_unref(L, LUA_REGISTRYINDEX, food_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, current_ref);
			continue;
		}

		lua_rawgeti(L, LUA_REGISTRYINDEX, current_ref);
		const int after_ref = pushItemStack(L, -1);
		lua_pop(L, 1);
		takeItemStackItem(L, after_ref, 1);
		lua_rawgeti(L, LUA_REGISTRYINDEX, current_ref);
		const std::string before = itemStackString(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, LUA_REGISTRYINDEX, after_ref);
		const std::string after = itemStackString(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, LUA_REGISTRYINDEX, food_ref);
		const std::string food = itemStackString(L, -1);
		lua_pop(L, 1);

		lua_createtable(L, 0, 7);
		lua_pushinteger(L, 1);
		lua_setfield(L, -2, "version");
		lua_pushlstring(L, venue_key, venue_length);
		lua_setfield(L, -2, "venue_key");
		lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
		lua_getfield(L, -1, "pos");
		lua_remove(L, -2);
		lua_setfield(L, -2, "pos");
		lua_rawgeti(L, LUA_REGISTRYINDEX, list_ref);
		lua_setfield(L, -2, "list");
		lua_pushinteger(L, slot);
		lua_setfield(L, -2, "slot");
		lua_pushlstring(L, before.data(), before.size());
		lua_setfield(L, -2, "before");
		lua_pushlstring(L, after.data(), after.size());
		lua_setfield(L, -2, "after");
		lua_pushlstring(L, food.data(), food.size());
		lua_setfield(L, -2, "food");

		releaseInventory();
		luaL_unref(L, LUA_REGISTRYINDEX, record_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, current_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, after_ref);
		lua_rawgeti(L, LUA_REGISTRYINDEX, food_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, food_ref);
		return 2;
	}
	releaseInventory();
	return fail("registered food stock has no food this citizen can eat");
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_withdraw(lua_State *L)
{
	luaL_checkany(L, 1); // mod storage
	luaL_checktype(L, 2, LUA_TTABLE);
	const int base = lua_gettop(L) - 1;
	const int pending_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
		return pushFailure(L, message);
	};
	auto readString = [&](const char *name, std::string &value, std::size_t maximum) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
		lua_getfield(L, -1, name);
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 2);
			return false;
		}
		size_t length = 0;
		const char *data = lua_tolstring(L, -1, &length);
		if (length > maximum) {
			lua_pop(L, 2);
			return false;
		}
		value.assign(data, length);
		lua_pop(L, 2);
		return true;
	};

	lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
	lua_getfield(L, -1, "version");
	const bool version = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
	lua_pop(L, 2);
	std::string venue_key, list, before, after, food;
	if (!version || !readString("venue_key", venue_key, 128) ||
			!validVenueKey(venue_key.data(), venue_key.size()) ||
			!readString("list", list, 32) || list.empty() ||
			!readString("before", before, 256) || !readString("after", after, 256) ||
			!readString("food", food, 256))
		return fail("food withdrawal record is invalid");
	lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
	lua_getfield(L, -1, "slot");
	const double slot_value = lua_tonumber(L, -1);
	const bool valid_slot = lua_type(L, -1) == LUA_TNUMBER && std::isfinite(slot_value) &&
							std::floor(slot_value) == slot_value && slot_value >= 1 &&
							slot_value <= 64;
	lua_pop(L, 2);
	if (!valid_slot)
		return fail("food withdrawal record is invalid");
	const int slot = static_cast<int>(slot_value);
	lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
	lua_getfield(L, -1, "pos");
	const bool valid_pos = validPosition(L, -1);
	lua_pop(L, 2);
	if (!valid_pos)
		return fail("food withdrawal record is invalid");

	auto makeStack = [&](const std::string &encoded) {
		lua_pushlstring(L, encoded.data(), encoded.size());
		const int ref = pushItemStack(L, -1);
		lua_pop(L, 1);
		return ref;
	};
	const int food_ref = makeStack(food);
	const int before_ref = makeStack(before);
	const int pending_after_ref = makeStack(after);
	if (lua_rawgeti(L, LUA_REGISTRYINDEX, food_ref),
			itemStackIsEmpty(L, -1) || itemStackCount(L, -1) != 1) {
		lua_pop(L, 1);
		for (int ref : {food_ref, before_ref, pending_after_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("food withdrawal item is invalid");
	}
	lua_pop(L, 1);
	if (lua_rawgeti(L, LUA_REGISTRYINDEX, before_ref),
			itemStackIsEmpty(L, -1) || itemStackCount(L, -1) < 1) {
		lua_pop(L, 1);
		for (int ref : {food_ref, before_ref, pending_after_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("food withdrawal source stack is invalid");
	}
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_earth_citizen_meal_stock_load);
	lua_pushvalue(L, 1);
	lua_pushlstring(L, venue_key.data(), venue_key.size());
	lua_call(L, 2, 2);
	if (!lua_istable(L, -2)) {
		std::string message = "food venue stock is no longer registered";
		if (lua_type(L, -1) == LUA_TSTRING)
			message = lua_tostring(L, -1);
		for (int ref : {food_ref, before_ref, pending_after_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail(message.c_str());
	}
	lua_pop(L, 1);
	const int record_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_settop(L, base);

	// Validate the exact one-item stack delta before touching inventory.
	const int expected_food_ref = [&]() {
		lua_rawgeti(L, LUA_REGISTRYINDEX, before_ref);
		const int ref = pushItemStack(L, -1);
		lua_pop(L, 1);
		setItemStackCount(L, ref, 1);
		return ref;
	}();
	const int expected_after_ref = [&]() {
		lua_rawgeti(L, LUA_REGISTRYINDEX, before_ref);
		const int ref = pushItemStack(L, -1);
		lua_pop(L, 1);
		takeItemStackItem(L, ref, 1);
		return ref;
	}();
	const std::string expected_food = [&]() {
		lua_rawgeti(L, LUA_REGISTRYINDEX, expected_food_ref);
		const std::string value = itemStackString(L, -1);
		lua_pop(L, 1);
		return value;
	}();
	const std::string expected_after = [&]() {
		lua_rawgeti(L, LUA_REGISTRYINDEX, expected_after_ref);
		const std::string value = itemStackString(L, -1);
		lua_pop(L, 1);
		return value;
	}();
	const std::string actual_food = [&]() {
		lua_rawgeti(L, LUA_REGISTRYINDEX, food_ref);
		const std::string value = itemStackString(L, -1);
		lua_pop(L, 1);
		return value;
	}();
	const std::string actual_after = [&]() {
		lua_rawgeti(L, LUA_REGISTRYINDEX, pending_after_ref);
		const std::string value = itemStackString(L, -1);
		lua_pop(L, 1);
		return value;
	}();
	if (actual_food != expected_food || actual_after != expected_after) {
		for (int ref : {food_ref, before_ref, pending_after_ref, expected_food_ref,
					 expected_after_ref, record_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("food withdrawal does not match its exact stack delta");
	}

	lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
	lua_getfield(L, -1, "pos");
	const int record_pos_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
	lua_getfield(L, -1, "pos");
	const int pending_pos_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pop(L, 2);
	auto coordinate = [&](int ref, const char *axis, double &value) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
		lua_getfield(L, -1, axis);
		const bool numeric = lua_type(L, -1) == LUA_TNUMBER;
		value = lua_tonumber(L, -1);
		lua_pop(L, 2);
		return numeric;
	};
	double rx, ry, rz, px, py, pz;
	const bool same_position =
			coordinate(record_pos_ref, "x", rx) && coordinate(record_pos_ref, "y", ry) &&
			coordinate(record_pos_ref, "z", rz) && coordinate(pending_pos_ref, "x", px) &&
			coordinate(pending_pos_ref, "y", py) &&
			coordinate(pending_pos_ref, "z", pz) && rx == px && ry == py && rz == pz;
	luaL_unref(L, LUA_REGISTRYINDEX, record_pos_ref);
	luaL_unref(L, LUA_REGISTRYINDEX, pending_pos_ref);
	lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
	lua_getfield(L, -1, "list");
	const bool same_list =
			lua_type(L, -1) == LUA_TSTRING && std::string(lua_tostring(L, -1)) == list;
	lua_pop(L, 2);
	if (!same_position || !same_list) {
		for (int ref : {food_ref, before_ref, pending_after_ref, expected_food_ref,
					 expected_after_ref, record_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("food stock container changed during withdrawal");
	}

	lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
	lua_getfield(L, -1, "pos");
	const int pos_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pop(L, 1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	lua_remove(L, -2);
	bool protected_position = false;
	if (lua_isfunction(L, -1)) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, pos_ref);
		lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
		lua_getfield(L, -1, "owner");
		lua_remove(L, -2);
		lua_call(L, 2, 1);
		protected_position = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	luaL_unref(L, LUA_REGISTRYINDEX, pos_ref);
	if (protected_position) {
		for (int ref : {food_ref, before_ref, pending_after_ref, expected_food_ref,
					 expected_after_ref, record_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("registered food stock is protected");
	}

	lua_pushcfunction(L, l_native_earth_citizen_inventory_at);
	lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
	lua_getfield(L, -1, "pos");
	lua_remove(L, -2);
	lua_call(L, 1, 4);
	if (lua_isnil(L, -4)) {
		for (int ref : {food_ref, before_ref, pending_after_ref, expected_food_ref,
					 expected_after_ref, record_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("food stock container is unavailable");
	}
	const int owner_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const int node_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const int list_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const int inventory_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	auto releaseRefs = [&]() {
		for (int ref : {food_ref, before_ref, pending_after_ref, expected_food_ref,
					 expected_after_ref, record_ref, owner_ref, node_ref, list_ref,
					 inventory_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
	};
	auto refMatchesField = [&](int ref, const char *field) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
		lua_rawgeti(L, LUA_REGISTRYINDEX, record_ref);
		lua_getfield(L, -1, field);
		const bool same = lua_type(L, -1) == LUA_TSTRING &&
						  lua_type(L, -3) == LUA_TSTRING && lua_equal(L, -1, -3);
		lua_pop(L, 3);
		return same;
	};
	if (!refMatchesField(list_ref, "list") || !refMatchesField(node_ref, "node") ||
			!refMatchesField(owner_ref, "container_owner")) {
		releaseRefs();
		return fail("food stock container changed during withdrawal");
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, inventory_ref);
	lua_getfield(L, -1, "get_size");
	lua_pushvalue(L, -2);
	lua_rawgeti(L, LUA_REGISTRYINDEX, list_ref);
	lua_call(L, 2, 1);
	const bool slot_available = lua_tointeger(L, -1) >= slot;
	lua_pop(L, 2);
	if (!slot_available) {
		releaseRefs();
		return fail("food stock container is unavailable");
	}
	auto readCurrentStack = [&]() {
		lua_rawgeti(L, LUA_REGISTRYINDEX, inventory_ref);
		lua_getfield(L, -1, "get_stack");
		lua_pushvalue(L, -2);
		lua_rawgeti(L, LUA_REGISTRYINDEX, list_ref);
		lua_pushinteger(L, slot);
		lua_call(L, 3, 1);
		const std::string value = itemStackString(L, -1);
		lua_pop(L, 2); // stack and inventory receiver
		return value;
	};
	std::string current = readCurrentStack();
	if (current == before) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, inventory_ref);
		lua_getfield(L, -1, "set_stack");
		lua_pushvalue(L, -2);
		lua_rawgeti(L, LUA_REGISTRYINDEX, list_ref);
		lua_pushinteger(L, slot);
		lua_pushlstring(L, after.data(), after.size());
		lua_getglobal(L, "ItemStack");
		lua_insert(L, -2);
		lua_call(L, 1, 1);
		lua_call(L, 4, 0);
		lua_pop(L, 1); // inventory receiver
		current = readCurrentStack();
	}
	if (current != after) {
		releaseRefs();
		return fail("food stock changed during pending withdrawal");
	}
	releaseRefs();
	luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_inventory_at(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (!validPosition(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_node_or_nil");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, -1, "name");
	if (lua_type(L, -1) != LUA_TSTRING || std::string(lua_tostring(L, -1)) == "ignore") {
		lua_pop(L, 2);
		lua_pushnil(L);
		return 1;
	}
	const std::string node_name = lua_tostring(L, -1);
	lua_pop(L, 1);
	lua_pop(L, 1);

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_meta");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int meta = absoluteIndex(L, -1);
	lua_getfield(L, meta, "get_inventory");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, meta);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_isnil(L, -1)) {
		lua_pop(L, 2);
		lua_pushnil(L);
		return 1;
	}
	const int inventory_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	for (const char *method : {"get_size", "get_stack", "set_stack"}) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, inventory_ref);
		lua_getfield(L, -1, method);
		const bool available = lua_isfunction(L, -1);
		lua_pop(L, 2);
		if (!available) {
			luaL_unref(L, LUA_REGISTRYINDEX, inventory_ref);
			lua_pop(L, 1); // metadata
			lua_pushnil(L);
			return 1;
		}
	}

	lua_rawgeti(L, LUA_REGISTRYINDEX, inventory_ref);
	lua_getfield(L, -1, "get_lists");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		luaL_unref(L, LUA_REGISTRYINDEX, inventory_ref);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, -2);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pop(L, 2);
		luaL_unref(L, LUA_REGISTRYINDEX, inventory_ref);
		lua_pushnil(L);
		return 1;
	}
	const int lists = absoluteIndex(L, -1);
	std::vector<std::string> names;
	lua_pushnil(L);
	while (lua_next(L, lists) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING) {
			size_t length = 0;
			const char *name = lua_tolstring(L, -2, &length);
			if (length > 0 && length <= 32) {
				lua_rawgeti(L, LUA_REGISTRYINDEX, inventory_ref);
				lua_getfield(L, -1, "get_size");
				if (lua_isfunction(L, -1)) {
					lua_pushvalue(L, -2);
					lua_pushlstring(L, name, length);
					if (lua_pcall(L, 2, 1, 0) == 0) {
						const double size = lua_tonumber(L, -1);
						if (lua_type(L, -1) == LUA_TNUMBER && size >= 1 && size <= 64)
							names.emplace_back(name, length);
						lua_pop(L, 1);
					} else {
						lua_pop(L, 1);
					}
					lua_pop(L, 1); // inventory receiver kept for the call
				} else {
					lua_pop(L, 2);
				}
			}
		}
		lua_pop(L, 1);
	}
	if (names.empty()) {
		lua_pop(L, 2);
		luaL_unref(L, LUA_REGISTRYINDEX, inventory_ref);
		lua_pushnil(L);
		return 1;
	}
	std::sort(names.begin(), names.end());
	std::string selected = names.front();
	for (const char *preferred : {"main", "default:chest", "food"}) {
		if (std::find(names.begin(), names.end(), preferred) != names.end()) {
			selected = preferred;
			break;
		}
	}
	lua_pop(L, 2); // lists and metadata

	std::string owner;
	lua_getfield(L, meta, "get_string");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, meta);
		lua_pushliteral(L, "owner");
		if (lua_pcall(L, 2, 1, 0) == 0) {
			if (lua_type(L, -1) == LUA_TSTRING)
				owner = lua_tostring(L, -1);
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	} else {
		lua_pop(L, 1);
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, inventory_ref);
	lua_pushlstring(L, selected.data(), selected.size());
	lua_pushlstring(L, node_name.data(), node_name.size());
	lua_pushlstring(L, owner.data(), owner.size());
	luaL_unref(L, LUA_REGISTRYINDEX, inventory_ref);
	return 4;
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_count(lua_State *L)
{
	luaL_checkany(L, 1);
	if (!storageTable(L, 1)) {
		lua_pushinteger(L, MAX_STOCKS);
		return 1;
	}
	const int fields = absoluteIndex(L, -1);
	std::size_t count = 0;
	lua_pushnil(L);
	while (lua_next(L, fields) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING) {
			size_t length = 0;
			const char *key = lua_tolstring(L, -2, &length);
			if (length >= std::strlen(STOCK_PREFIX) &&
					std::string(key, std::strlen(STOCK_PREFIX)) == STOCK_PREFIX)
				++count;
		}
		lua_pop(L, 1);
	}
	lua_pushinteger(L, static_cast<lua_Integer>(count));
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_meal_pending_stock(lua_State *L)
{
	luaL_checkany(L, 1);
	size_t venue_length = 0;
	const char *venue_key = luaL_checklstring(L, 2, &venue_length);
	if (!validVenueKey(venue_key, venue_length)) {
		lua_pushboolean(L, true);
		return 1;
	}
	if (!storageTable(L, 1)) {
		lua_pushboolean(L, true);
		return 1;
	}
	const int fields = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, fields) != 0) {
		bool matching_prefix = false;
		if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING) {
			size_t key_length = 0, raw_length = 0;
			const char *key = lua_tolstring(L, -2, &key_length);
			const char *raw = lua_tolstring(L, -1, &raw_length);
			matching_prefix =
					key_length >= std::strlen(PENDING_PREFIX) &&
					std::string(key, std::strlen(PENDING_PREFIX)) == PENDING_PREFIX &&
					raw_length != 0;
			if (matching_prefix) {
				if (raw_length > 512 || !decode(L, std::string(raw, raw_length)) ||
						!lua_istable(L, -1)) {
					lua_pop(L, 1);
					lua_pushboolean(L, true);
					return 1;
				}
				const int pending = absoluteIndex(L, -1);
				lua_getfield(L, pending, "venue_key");
				const bool same_venue = lua_type(L, -1) == LUA_TSTRING &&
										std::string(lua_tostring(L, -1)) ==
												std::string(venue_key, venue_length);
				lua_pop(L, 1);
				lua_getfield(L, pending, "stock");
				const bool has_stock = !lua_isnil(L, -1);
				lua_pop(L, 2);
				if (same_venue && has_stock) {
					lua_pop(L, 2);
					lua_pushboolean(L, true);
					return 1;
				}
			}
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_api(lua_State *L)
{
	luaL_checkany(L, 1);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	lua_createtable(L, 0, 4);
	for (const auto &method : {std::pair<const char *, lua_CFunction>{"has_stock",
									   l_native_earth_citizen_meal_stock_api_has},
				 {"prepare", l_native_earth_citizen_meal_stock_api_prepare},
				 {"withdraw", l_native_earth_citizen_meal_stock_api_withdraw},
				 {"register_commands",
						 l_native_earth_citizen_meal_stock_api_register_commands}}) {
		const int upvalues = std::string(method.first) == "register_commands" ? 3 : 1;
		for (int index = 1; index <= upvalues; ++index)
			lua_pushvalue(L, index);
		lua_pushcclosure(L, method.second, upvalues);
		lua_setfield(L, -2, method.first);
	}
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_api_has(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	lua_pushcfunction(L, l_native_earth_citizen_meal_stock_load);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_call(L, 2, 2);
	const bool has_stock =
			lua_istable(L, -2) || (lua_isboolean(L, -2) && !lua_toboolean(L, -2));
	lua_pushboolean(L, has_stock);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_api_prepare(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checkany(L, 2);
	lua_pushcfunction(L, l_native_earth_citizen_meal_stock_prepare);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 3, 2);
	return 2;
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_api_withdraw(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushcfunction(L, l_native_earth_citizen_meal_stock_withdraw);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_call(L, 2, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_api_register_commands(lua_State *L)
{
	lua_pushcfunction(L, l_native_earth_citizen_meal_stock_register_commands);
	for (int index = 1; index <= 3; ++index)
		lua_pushvalue(L, lua_upvalueindex(index));
	lua_call(L, 3, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_register_commands(lua_State *L)
{
	luaL_checkany(L, 1);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_chatcommand");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_pushliteral(L, "earth_mob_stock_register");
	lua_createtable(L, 0, 4);
	lua_pushliteral(L, "Link a nearby mapped food venue to a food stock chest");
	lua_setfield(L, -2, "description");
	lua_pushliteral(L, "<venue_key> <x> <y> <z>");
	lua_setfield(L, -2, "params");
	lua_newtable(L);
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "server");
	lua_setfield(L, -2, "privs");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushcclosure(L, l_native_earth_citizen_meal_stock_register_command, 3);
	lua_setfield(L, -2, "func");
	lua_call(L, 2, 0);

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_chatcommand");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_pushliteral(L, "earth_mob_stock_unlink");
	lua_createtable(L, 0, 4);
	lua_pushliteral(L, "Unlink a mapped food venue's stock chest");
	lua_setfield(L, -2, "description");
	lua_pushliteral(L, "<venue_key>");
	lua_setfield(L, -2, "params");
	lua_newtable(L);
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "server");
	lua_setfield(L, -2, "privs");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 3);
	lua_pushcclosure(L, l_native_earth_citizen_meal_stock_unlink_command, 2);
	lua_setfield(L, -2, "func");
	lua_call(L, 2, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_register_command(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	size_t param_length = 0;
	const char *param_data = lua_tolstring(L, 2, &param_length);
	std::istringstream input(std::string(param_data, param_length));
	std::string venue_key, x_text, y_text, z_text, extra;
	double x = 0, y = 0, z = 0;
	if (!(input >> venue_key >> x_text >> y_text >> z_text) || input >> extra ||
			!validVenueKey(venue_key.data(), venue_key.size()) ||
			!parsePositionInteger(x_text, x) || !parsePositionInteger(y_text, y) ||
			!parsePositionInteger(z_text, z))
		return commandReply(
				L, false, "Usage: /earth_mob_stock_register <venue_key> <x> <y> <z>");

	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
	const int position_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	auto fail = [&](const char *message) {
		luaL_unref(L, LUA_REGISTRYINDEX, position_ref);
		return commandReply(L, false, message);
	};

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_player_by_name");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_isnil(L, -1))
		return fail("Usage: /earth_mob_stock_register <venue_key> <x> <y> <z>");
	const int player = absoluteIndex(L, -1);
	lua_getfield(L, player, "get_pos");
	if (!lua_isfunction(L, -1))
		return fail("Usage: /earth_mob_stock_register <venue_key> <x> <y> <z>");
	lua_pushvalue(L, player);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return fail("Usage: /earth_mob_stock_register <venue_key> <x> <y> <z>");
	double player_x, player_y, player_z;
	if (!readFinitePosition(L, -1, player_x, player_y, player_z))
		return fail("Usage: /earth_mob_stock_register <venue_key> <x> <y> <z>");
	const double dx = x - player_x, dy = y - player_y, dz = z - player_z;
	if (dx * dx + dy * dy + dz * dz > 8.0 * 8.0)
		return fail("Stand within 8 nodes of the stock chest");
	lua_settop(L, 2);

	if (!mappedFoodVenueNear(L, lua_upvalueindex(2), position_ref, venue_key))
		return fail("The venue must be a loaded mapped food venue within 25 nodes");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, position_ref);
		lua_pushvalue(L, 1);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return fail("The food stock chest is protected");
		const bool is_protected = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (is_protected)
			return fail("The food stock chest is protected");
	} else {
		lua_pop(L, 1);
	}

	lua_pushcfunction(L, l_native_earth_citizen_inventory_at);
	lua_rawgeti(L, LUA_REGISTRYINDEX, position_ref);
	lua_call(L, 1, 4);
	if (lua_isnil(L, -4))
		return fail(
				"Position must contain a loaded node with a 1-64 slot inventory list");
	const int owner_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const int node_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const int list_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const int inventory_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	std::string owner;
	lua_rawgeti(L, LUA_REGISTRYINDEX, owner_ref);
	if (lua_type(L, -1) == LUA_TSTRING)
		owner = lua_tostring(L, -1);
	lua_pop(L, 1);
	if (!owner.empty() && owner != lua_tostring(L, 1)) {
		for (int ref : {owner_ref, node_ref, list_ref, inventory_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("Only the stock chest owner can register its inventory");
	}

	lua_pushcfunction(L, l_native_earth_citizen_meal_stock_load);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushlstring(L, venue_key.data(), venue_key.size());
	lua_call(L, 2, 2);
	const bool invalid_old = lua_isboolean(L, -2) && !lua_toboolean(L, -2);
	const bool has_old = lua_istable(L, -2);
	lua_pop(L, 2);
	if (invalid_old) {
		for (int ref : {owner_ref, node_ref, list_ref, inventory_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("Existing food stock registration is corrupt");
	}
	if (has_old) {
		lua_pushcfunction(L, l_native_earth_citizen_meal_pending_stock);
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushlstring(L, venue_key.data(), venue_key.size());
		lua_call(L, 2, 1);
		const bool pending = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (pending) {
			for (int ref : {owner_ref, node_ref, list_ref, inventory_ref})
				luaL_unref(L, LUA_REGISTRYINDEX, ref);
			return fail(
					"A meal withdrawal is pending for this venue; retry it before changing stock");
		}
	} else {
		lua_pushcfunction(L, l_native_earth_citizen_meal_stock_count);
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_call(L, 1, 1);
		const bool full = lua_tointeger(L, -1) >= static_cast<lua_Integer>(MAX_STOCKS);
		lua_pop(L, 1);
		if (full) {
			for (int ref : {owner_ref, node_ref, list_ref, inventory_ref})
				luaL_unref(L, LUA_REGISTRYINDEX, ref);
			return fail("Earth food stock registration limit reached");
		}
	}

	lua_createtable(L, 0, 6);
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "version");
	lua_rawgeti(L, LUA_REGISTRYINDEX, position_ref);
	lua_setfield(L, -2, "pos");
	lua_pushvalue(L, 1);
	lua_setfield(L, -2, "owner");
	lua_rawgeti(L, LUA_REGISTRYINDEX, list_ref);
	lua_setfield(L, -2, "list");
	lua_rawgeti(L, LUA_REGISTRYINDEX, node_ref);
	lua_setfield(L, -2, "node");
	lua_rawgeti(L, LUA_REGISTRYINDEX, owner_ref);
	lua_setfield(L, -2, "container_owner");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	lua_remove(L, -2);
	lua_insert(L, -2);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING ||
			lua_objlen(L, -1) > 512) {
		for (int ref : {owner_ref, node_ref, list_ref, inventory_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("Could not serialize food stock registration");
	}
	const int serialized_index = absoluteIndex(L, -1);
	const std::string storage_key = std::string(STOCK_PREFIX) + venue_key;
	lua_pushvalue(L, lua_upvalueindex(3));
	lua_pushlstring(L, storage_key.data(), storage_key.size());
	lua_pushvalue(L, serialized_index);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		for (int ref : {owner_ref, node_ref, list_ref, inventory_ref})
			luaL_unref(L, LUA_REGISTRYINDEX, ref);
		return fail("Could not save food stock registration");
	}
	for (int ref : {owner_ref, node_ref, list_ref, inventory_ref})
		luaL_unref(L, LUA_REGISTRYINDEX, ref);
	luaL_unref(L, LUA_REGISTRYINDEX, position_ref);
	return commandReply(
			L, true, "Mapped venue now uses this chest's real food inventory");
}

int ModApiFmMob::l_native_earth_citizen_meal_stock_unlink_command(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	size_t length = 0;
	const char *param = lua_tolstring(L, 2, &length);
	const std::string venue_key(param, length);
	if (!validVenueKey(venue_key.data(), venue_key.size()))
		return commandReply(L, false, "Usage: /earth_mob_stock_unlink <venue_key>");
	lua_pushcfunction(L, l_native_earth_citizen_meal_stock_load);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushlstring(L, venue_key.data(), venue_key.size());
	lua_call(L, 2, 2);
	const bool invalid = lua_isboolean(L, -2) && !lua_toboolean(L, -2);
	const bool exists = lua_istable(L, -2);
	lua_pop(L, 2);
	if (invalid)
		return commandReply(L, false, "Food stock registration is corrupt");
	if (!exists)
		return commandReply(L, true, "No food stock chest is linked to that venue");
	lua_pushcfunction(L, l_native_earth_citizen_meal_pending_stock);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushlstring(L, venue_key.data(), venue_key.size());
	lua_call(L, 2, 1);
	const bool pending = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (pending)
		return commandReply(L, false,
				"A meal withdrawal is pending for this venue; retry it before unlinking");
	lua_pushvalue(L, lua_upvalueindex(2));
	const std::string key = std::string(STOCK_PREFIX) + venue_key;
	lua_pushlstring(L, key.data(), key.size());
	lua_pushliteral(L, "");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1))
		return commandReply(L, false, "Could not save food stock unlink");
	return commandReply(L, true, "Food stock chest unlinked");
}
