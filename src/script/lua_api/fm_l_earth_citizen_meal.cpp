// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>

namespace
{
bool validMealVenueKey(const std::string &key)
{
	if (key.empty() || key.size() > 128)
		return false;
	for (const unsigned char ch : key) {
		if (!(std::isdigit(ch) || ch == ':' || ch == 'n' || ch == 'w' || ch == 'r' ||
					ch == 'f'))
			return false;
	}
	return true;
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

bool readStoredString(
		lua_State *L, int storage, const std::string &key, std::string &value)
{
	lua_getfield(L, storage, "get_string");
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

bool writeStoredString(
		lua_State *L, int storage, const std::string &key, const std::string &value)
{
	lua_getfield(L, storage, "set_string");
	lua_pushvalue(L, storage);
	lua_pushlstring(L, key.data(), key.size());
	lua_pushlstring(L, value.data(), value.size());
	if (lua_pcall(L, 3, 0, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

std::string itemStackString(lua_State *L, int item)
{
	lua_getfield(L, item, "to_string");
	lua_pushvalue(L, item);
	lua_call(L, 1, 1);
	size_t length = 0;
	const char *data = lua_tolstring(L, -1, &length);
	const std::string result = data ? std::string(data, length) : std::string();
	lua_pop(L, 1);
	return result;
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_feed_ambient_meal(lua_State *L)
{
	luaL_checkstack(L, 32, "ambient meal transaction stack");
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	luaL_checktype(L, 6, LUA_TTABLE);
	for (int index : {4, 7, 8, 9, 10, 11})
		luaL_checktype(L, index, LUA_TFUNCTION);
	const int base = lua_gettop(L);
	const int object = 1;
	const int route = 2;
	const int position = 3;
	const int storage = 5;
	const int stock = 6;

	lua_pushcfunction(L, l_native_earth_citizen_resume_meal);
	for (int index : {1, 2, 5, 6, 7, 8})
		lua_pushvalue(L, index);
	lua_call(L, 6, 2);
	const bool stop_pending = lua_toboolean(L, -2) != 0;
	const bool has_info = lua_istable(L, -1);
	const int info_ref = has_info ? luaL_ref(L, LUA_REGISTRYINDEX) : LUA_NOREF;
	if (!has_info)
		lua_pop(L, 1);
	lua_settop(L, base);
	if (stop_pending || info_ref == LUA_NOREF) {
		if (info_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, info_ref);
		return 0;
	}
	auto finish = [&]() {
		lua_settop(L, base);
		luaL_unref(L, LUA_REGISTRYINDEX, info_ref);
		return 0;
	};

	auto hungerLimit = [&](const char *setting, int fallback) {
		lua_pushvalue(L, 10);
		lua_pushstring(L, setting);
		lua_pushinteger(L, fallback);
		lua_call(L, 2, 1);
		const double value = luaL_checknumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "settings");
	lua_remove(L, -2);
	const int settings = lua_gettop(L);
	lua_getfield(L, settings, "get_bool");
	lua_pushvalue(L, settings);
	lua_pushliteral(L, "fm_earth_mob_meals");
	lua_pushboolean(L, true);
	lua_call(L, 3, 1);
	const bool meals_enabled = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	if (!meals_enabled)
		return finish();
	const double meal_limit = hungerLimit("fm_earth_mob_meal_hunger_limit", 70);
	const double early_meal_limit =
			std::min(meal_limit, hungerLimit("fm_earth_mob_early_meal_hunger_limit", 30));

	lua_pushvalue(L, 9);
	lua_getfield(L, route, "longitude");
	lua_call(L, 1, 2);
	const int day = lua_gettop(L) - 1;
	const int timeofday = lua_gettop(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, info_ref);
	lua_getfield(L, -1, "hunger");
	const bool has_hunger = lua_type(L, -1) == LUA_TNUMBER;
	const double hunger = lua_tonumber(L, -1);
	lua_pop(L, 2);
	lua_pushcfunction(L, l_native_village_brain_meal_windows);
	lua_pushvalue(L, timeofday);
	lua_pushboolean(L, has_hunger && hunger <= early_meal_limit);
	lua_call(L, 2, 6);
	const int windows = lua_gettop(L) - 5;
	const bool meal_due = lua_toboolean(L, windows + 4) != 0;
	const bool early_meal = lua_toboolean(L, windows + 5) != 0;
	if (!meal_due)
		return finish();
	lua_pushvalue(L, windows + 3);
	const char *slot_data = luaL_checkstring(L, -1);
	const std::string slot(slot_data);
	lua_pop(L, 1);
	const bool lunch = slot == "lunch";
	lua_getfield(L, route, "meal_venue_pos");
	const int route_meal_pos = lua_gettop(L);
	int meal_position = route_meal_pos;
	if (!lunch || early_meal || !lua_istable(L, route_meal_pos)) {
		lua_pop(L, 1);
		lua_getfield(L, route, "home");
		meal_position = lua_gettop(L);
	}
	if (!lua_istable(L, meal_position))
		return finish();
	auto coordinate = [L](int table, const char *axis) {
		lua_getfield(L, table, axis);
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	const double dx = coordinate(position, "x") - coordinate(meal_position, "x");
	const double dy = coordinate(position, "y") - coordinate(meal_position, "y");
	const double dz = coordinate(position, "z") - coordinate(meal_position, "z");
	if (dx * dx + dy * dy + dz * dz > 1.5 * 1.5 || !has_hunger || hunger > meal_limit)
		return finish();

	lua_getfield(L, route, "home_key");
	const char *home_data = luaL_checkstring(L, -1);
	const std::string home_key(home_data);
	lua_pop(L, 1);
	const std::string meal_key = "meal:" + home_key;
	std::string previous;
	if (!readStoredString(L, storage, meal_key, previous))
		return finish();
	const size_t colon = previous.find(':');
	if (colon != std::string::npos && colon > 0) {
		const std::string previous_day = previous.substr(0, colon);
		char *end = nullptr;
		const double parsed_day = std::strtod(previous_day.c_str(), &end);
		if (end == previous_day.c_str() + previous_day.size() &&
				parsed_day == lua_tonumber(L, day) &&
				previous.substr(colon + 1).find(slot + ",") != std::string::npos)
			return finish();
	}

	lua_getglobal(L, "ItemStack");
	lua_pushliteral(L, "freeminer_mobs:ambient_meal");
	if (lua_pcall(L, 1, 1, 0) != 0)
		return finish();
	int meal_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	int stock_pending_ref = LUA_NOREF;
	lua_getfield(L, route, "meal_venue_key");
	std::string venue_key;
	if (lua_type(L, -1) == LUA_TSTRING)
		venue_key = lua_tostring(L, -1);
	lua_pop(L, 1);
	if (lunch && !early_meal && !venue_key.empty() && venue_key.rfind("home:", 0) != 0 &&
			validMealVenueKey(venue_key)) {
		lua_getfield(L, stock, "has_stock");
		lua_pushlstring(L, venue_key.data(), venue_key.size());
		lua_call(L, 1, 1);
		const bool has_stock = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (has_stock) {
			lua_getfield(L, stock, "prepare");
			lua_pushlstring(L, venue_key.data(), venue_key.size());
			lua_pushvalue(L, object);
			lua_call(L, 2, 2);
			if (!lua_istable(L, -2) || lua_isnil(L, -1)) {
				lua_pop(L, 2);
				luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
				return finish();
			}
			const int prepared_meal = luaL_ref(L, LUA_REGISTRYINDEX);
			stock_pending_ref = luaL_ref(L, LUA_REGISTRYINDEX);
			luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
			meal_ref = prepared_meal;
		}
	}
	if (!pushCoreFunction(L, "can_feed_native_mob")) {
		luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
		if (stock_pending_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
		return finish();
	}
	lua_pushvalue(L, object);
	lua_rawgeti(L, LUA_REGISTRYINDEX, meal_ref);
	lua_call(L, 2, 1);
	const bool can_feed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!can_feed) {
		luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
		if (stock_pending_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
		return finish();
	}
	lua_pushvalue(L, 4);
	lua_pushvalue(L, day);
	lua_pushlstring(L, slot.data(), slot.size());
	lua_call(L, 2, 1);
	const bool should_eat = !lua_isboolean(L, -1) || lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!should_eat) {
		luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
		if (stock_pending_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
		return finish();
	}
	const std::string receipt =
			"earthmeal:" + home_key + ":" +
			std::to_string(static_cast<long long>(lua_tonumber(L, day))) + ":" + slot;
	if (receipt.size() > 128) {
		luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
		if (stock_pending_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
		return finish();
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, info_ref);
	lua_getfield(L, -1, "guid");
	const int guid = lua_gettop(L);
	lua_newtable(L);
	const int pending = lua_gettop(L);
	lua_pushinteger(L, 1);
	lua_setfield(L, pending, "version");
	lua_pushvalue(L, day);
	lua_setfield(L, pending, "day");
	lua_pushlstring(L, slot.data(), slot.size());
	lua_setfield(L, pending, "slot");
	lua_pushvalue(L, guid);
	lua_setfield(L, pending, "guid");
	lua_pushlstring(L, receipt.data(), receipt.size());
	lua_setfield(L, pending, "receipt");
	lua_rawgeti(L, LUA_REGISTRYINDEX, meal_ref);
	const std::string meal_string = itemStackString(L, -1);
	lua_pop(L, 1);
	lua_pushlstring(L, meal_string.data(), meal_string.size());
	lua_setfield(L, pending, "item");
	if (stock_pending_ref != LUA_NOREF) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, stock_pending_ref);
		lua_setfield(L, pending, "stock");
	}
	lua_pushboolean(L, early_meal);
	lua_setfield(L, pending, "early_meal");
	if (lunch && !early_meal && !venue_key.empty() && venue_key.rfind("home:", 0) != 0) {
		if (!validMealVenueKey(venue_key)) {
			luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
			if (stock_pending_ref != LUA_NOREF)
				luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
			return finish();
		}
		lua_pushlstring(L, venue_key.data(), venue_key.size());
		lua_setfield(L, pending, "venue_key");
	}
	if (!pushCoreFunction(L, "serialize")) {
		luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
		if (stock_pending_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
		return finish();
	}
	lua_pushvalue(L, pending);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING ||
			lua_objlen(L, -1) > 2048) {
		lua_pop(L, 1);
		luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
		if (stock_pending_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
		return finish();
	}
	const std::string encoded = lua_tostring(L, -1);
	lua_pop(L, 1);
	const std::string pending_key = "meal_pending:" + home_key;
	lua_pushvalue(L, 11);
	lua_pushlstring(L, pending_key.data(), pending_key.size());
	lua_pushlstring(L, encoded.data(), encoded.size());
	lua_call(L, 2, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
		if (stock_pending_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
		return finish();
	}
	if (stock_pending_ref != LUA_NOREF) {
		lua_getfield(L, stock, "withdraw");
		lua_rawgeti(L, LUA_REGISTRYINDEX, stock_pending_ref);
		lua_call(L, 1, 1);
		const bool withdrawn = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!withdrawn) {
			luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
			return finish();
		}
	}
	if (!pushCoreFunction(L, "feed_native_mob_once")) {
		luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
		if (stock_pending_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
		return finish();
	}
	lua_pushvalue(L, object);
	lua_rawgeti(L, LUA_REGISTRYINDEX, meal_ref);
	lua_pushlstring(L, receipt.data(), receipt.size());
	lua_call(L, 3, 1);
	const bool fed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	luaL_unref(L, LUA_REGISTRYINDEX, meal_ref);
	if (stock_pending_ref != LUA_NOREF)
		luaL_unref(L, LUA_REGISTRYINDEX, stock_pending_ref);
	if (!fed)
		return finish();

	bool release_ok = true;
	if (slot == "lunch") {
		std::string release_key;
		lua_rawgeti(L, LUA_REGISTRYINDEX, info_ref);
		lua_pop(L, 1);
		lua_getfield(L, pending, "venue_key");
		if (lua_type(L, -1) == LUA_TSTRING)
			release_key = lua_tostring(L, -1);
		lua_pop(L, 1);
		if (release_key.empty() && !early_meal) {
			lua_getfield(L, route, "meal_venue_key");
			if (lua_type(L, -1) == LUA_TSTRING) {
				const char *key = lua_tostring(L, -1);
				if (std::string(key).rfind("home:", 0) != 0)
					release_key = key;
			}
			lua_pop(L, 1);
		}
		if (!release_key.empty()) {
			if (!validMealVenueKey(release_key)) {
				release_ok = false;
			} else {
				const std::string seat_key = "lunch:" + release_key;
				lua_pushvalue(L, 7);
				lua_pushlstring(L, seat_key.data(), seat_key.size());
				lua_getfield(L, route, "home_key");
				lua_pushvalue(L, day);
				lua_pushboolean(L, false);
				lua_call(L, 4, 1);
				release_ok = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
		}
	}
	if (!release_ok)
		return finish();
	std::string ledger;
	if (!readStoredString(L, storage, meal_key, ledger))
		return finish();
	std::string previous_slots;
	const size_t ledger_colon = ledger.find(':');
	if (ledger_colon != std::string::npos && ledger_colon > 0) {
		const std::string previous_day = ledger.substr(0, ledger_colon);
		char *end = nullptr;
		const double parsed_day = std::strtod(previous_day.c_str(), &end);
		if (end == previous_day.c_str() + previous_day.size() &&
				parsed_day == lua_tonumber(L, day))
			previous_slots = ledger.substr(ledger_colon + 1);
	}
	bool committed = true;
	if (previous_slots.find(slot + ",") == std::string::npos) {
		const std::string updated =
				std::to_string(static_cast<long long>(lua_tonumber(L, day))) + ":" +
				previous_slots + slot + ",";
		committed = writeStoredString(L, storage, meal_key, updated);
	}
	if (committed)
		writeStoredString(L, storage, pending_key, "");
	if (release_ok && committed && slot == "lunch") {
		lua_pushcfunction(L, l_set_native_mob_task_target);
		lua_pushvalue(L, object);
		lua_pushnil(L);
		lua_call(L, 2, 1);
		lua_pop(L, 1);
		for (const char *field : {"meal_venue_key", "meal_venue_pos", "destination"}) {
			lua_pushnil(L);
			lua_setfield(L, route, field);
		}
	}
	return finish();
}

int ModApiFmMob::l_native_earth_citizen_feed_ambient_meal_dispatch(lua_State *L)
{
	lua_pushcfunction(L, l_native_earth_citizen_feed_ambient_meal);
	for (int i = 1; i <= 4; ++i)
		lua_pushvalue(L, i);
	for (int i = 1; i <= 7; ++i)
		lua_pushvalue(L, lua_upvalueindex(i));
	lua_call(L, 11, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_feed_ambient_meal_factory(lua_State *L)
{
	luaL_checkany(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	for (int i = 3; i <= 7; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	for (int i = 1; i <= 7; ++i)
		lua_pushvalue(L, i);
	lua_pushcclosure(L, l_native_earth_citizen_feed_ambient_meal_dispatch, 7);
	return 1;
}
