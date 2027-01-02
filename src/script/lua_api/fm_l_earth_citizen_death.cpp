// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_citizen_lifecycle_common.h"

int ModApiFmMob::l_native_earth_citizen_settle_meal(lua_State *L)
{
	size_t home_length, guid_length;
	const char *home_data = luaL_checklstring(L, 1, &home_length);
	const char *guid_data = luaL_checklstring(L, 2, &guid_length);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	const std::string home(home_data, home_length), guid(guid_data, guid_length);
	const std::string pending_key = "meal_pending:" + home;
	const auto raw = read_record(L, 3, pending_key);
	if (!raw)
		return boolean_result(L, false);
	if (raw->empty())
		return boolean_result(L, true);
	if (raw->size() > 2048)
		return boolean_result(L, false);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "deserialize");
	lua_remove(L, -2);
	lua_pushlstring(L, raw->data(), raw->size());
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
		return boolean_result(L, false);
	const int pending = lua_gettop(L);
	auto string_field = [&](int table, const char *name, std::string &out) {
		lua_getfield(L, table, name);
		const bool valid = lua_type(L, -1) == LUA_TSTRING;
		if (valid) {
			size_t length;
			const char *value = lua_tolstring(L, -1, &length);
			out.assign(value, length);
		}
		lua_pop(L, 1);
		return valid;
	};
	auto number_field = [&](int table, const char *name, double &out) {
		lua_getfield(L, table, name);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER;
		if (valid)
			out = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	double version;
	std::string stored_guid, slot;
	if (!number_field(pending, "version", version) || version != 1 ||
			!string_field(pending, "guid", stored_guid) ||
			!string_field(pending, "slot", slot) ||
			(slot != "breakfast" && slot != "lunch" && slot != "dinner"))
		return boolean_result(L, false);
	if (stored_guid != guid)
		return boolean_result(L, true);
	lua_getfield(L, pending, "stock");
	if (!lua_isnil(L, -1)) {
		if (!lua_istable(L, -1) || slot != "lunch")
			return boolean_result(L, false);
		const int stock = lua_gettop(L);
		double day, stock_version, stock_slot;
		std::string item, venue, stock_venue, food, list, before, after;
		if (!number_field(pending, "day", day) || !std::isfinite(day) ||
				std::floor(day) != day || !string_field(pending, "item", item) ||
				!string_field(pending, "venue_key", venue) ||
				!number_field(stock, "version", stock_version) || stock_version != 1 ||
				!string_field(stock, "venue_key", stock_venue) || venue != stock_venue ||
				stock_venue.empty() || !string_field(stock, "food", food) ||
				food != item || !string_field(stock, "list", list) || list.empty() ||
				list.size() > 32 || !number_field(stock, "slot", stock_slot) ||
				!std::isfinite(stock_slot) || std::floor(stock_slot) != stock_slot ||
				stock_slot < 1 || stock_slot > 64 ||
				!string_field(stock, "before", before) || before.size() > 256 ||
				!string_field(stock, "after", after) || after.size() > 256)
			return boolean_result(L, false);
		for (unsigned char ch : stock_venue) {
			if ((ch < '0' || ch > '9') && ch != ':' && ch != 'n' && ch != 'w' &&
					ch != 'r' && ch != 'f')
				return boolean_result(L, false);
		}
		lua_getfield(L, stock, "pos");
		const bool has_position = lua_istable(L, -1);
		lua_pop(L, 1);
		if (!has_position)
			return boolean_result(L, false);
		lua_getfield(L, pending, "item");
		const ItemStack food_stack = read_item(L, -1, getGameDef(L)->idef());
		lua_pop(L, 1);
		if (food_stack.empty() || food_stack.count != 1)
			return boolean_result(L, false);
		const std::string meal_key = "meal:" + home;
		const auto previous = read_record(L, 3, meal_key);
		if (!previous)
			return boolean_result(L, false);
		std::string slots;
		const size_t colon = previous->find(':');
		if (colon != std::string::npos && colon > 0) {
			const std::string date = previous->substr(0, colon);
			const size_t start = date[0] == '-' ? 1 : 0;
			bool digits = start < date.size();
			for (size_t i = start; i < date.size(); ++i)
				digits = digits && date[i] >= '0' && date[i] <= '9';
			if (digits && std::strtod(date.c_str(), nullptr) == day)
				slots = previous->substr(colon + 1);
		}
		if (slots.find(slot + ",") == std::string::npos) {
			lua_getfield(L, pending, "day");
			const char *day_text = lua_tostring(L, -1);
			const std::string updated = std::string(day_text) + ":" + slots + slot + ",";
			lua_pop(L, 1);
			if (!write_record(L, 4, meal_key, updated))
				return boolean_result(L, false);
		}
	}
	return boolean_result(L, write_record(L, 4, pending_key, ""));
}

int ModApiFmMob::l_native_earth_citizen_resume_meal(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	const int base = lua_gettop(L);
	const int object = 1, route = 2, storage = 3, meal_stock = 4;
	const int release_seat = 5, settle_retired = 6;
	const int home = [&]() {
		lua_getfield(L, route, "home_key");
		return lua_gettop(L);
	}();
	if (lua_type(L, home) != LUA_TSTRING) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		lua_pushnil(L);
		return 2;
	}
	size_t home_length;
	const char *home_data = lua_tolstring(L, home, &home_length);
	const std::string home_key(home_data, home_length);
	lua_pop(L, 1);

	auto finish = [&](bool stop, int info_ref) {
		lua_settop(L, base);
		lua_pushboolean(L, stop);
		if (info_ref == LUA_NOREF)
			lua_pushnil(L);
		else {
			lua_rawgeti(L, LUA_REGISTRYINDEX, info_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, info_ref);
		}
		return 2;
	};
	int info_ref = LUA_NOREF;
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1))
		return finish(true, info_ref);
	lua_getfield(L, -1, "get_native_mob_identity");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, -1, "get_native_mob_info");
	}
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return finish(true, info_ref);
	lua_pushvalue(L, object);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return finish(true, info_ref);
	}
	info_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_rawgeti(L, LUA_REGISTRYINDEX, info_ref);
	lua_getfield(L, -1, "name");
	const bool is_citizen = lua_type(L, -1) == LUA_TSTRING &&
							std::string(lua_tostring(L, -1)) == "freeminer:npc";
	lua_pop(L, 1);
	lua_getfield(L, -1, "guid");
	std::string guid;
	if (lua_type(L, -1) == LUA_TSTRING) {
		size_t length;
		const char *value = lua_tolstring(L, -1, &length);
		guid.assign(value, length);
	}
	lua_pop(L, 2);
	if (!is_citizen || guid.empty() || guid.size() > 128)
		return finish(true, info_ref);

	const std::string pending_key = "meal_pending:" + home_key;
	lua_getfield(L, storage, "get_string");
	if (!lua_isfunction(L, -1))
		return finish(true, info_ref);
	lua_pushvalue(L, storage);
	lua_pushlstring(L, pending_key.data(), pending_key.size());
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
		return finish(true, info_ref);
	size_t pending_length;
	const char *pending_data = lua_tolstring(L, -1, &pending_length);
	const std::string pending_raw(pending_data, pending_length);
	lua_pop(L, 1);
	if (pending_raw.empty())
		return finish(false, info_ref);
	if (pending_raw.size() > 2048)
		return finish(true, info_ref);

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "deserialize");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return finish(true, info_ref);
	lua_pushlstring(L, pending_raw.data(), pending_raw.size());
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
		return finish(true, info_ref);
	const int pending_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	auto readString = [&](int reference, const char *field, std::string &value) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, reference);
		lua_getfield(L, -1, field);
		const bool valid = lua_type(L, -1) == LUA_TSTRING;
		if (valid) {
			size_t length;
			const char *data = lua_tolstring(L, -1, &length);
			value.assign(data, length);
		}
		lua_settop(L, base);
		return valid;
	};
	auto readNumber = [&](int reference, const char *field, double &value) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, reference);
		lua_getfield(L, -1, field);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER;
		if (valid)
			value = lua_tonumber(L, -1);
		lua_settop(L, base);
		return valid;
	};
	double version = 0.0, day = 0.0;
	std::string pending_guid, slot, receipt, item, venue;
	bool valid = readNumber(pending_ref, "version", version) && version == 1.0 &&
				 readNumber(pending_ref, "day", day) && std::isfinite(day) &&
				 std::floor(day) == day &&
				 readString(pending_ref, "guid", pending_guid) && !pending_guid.empty() &&
				 pending_guid.size() <= 128 && readString(pending_ref, "slot", slot) &&
				 (slot == "breakfast" || slot == "lunch" || slot == "dinner") &&
				 readString(pending_ref, "receipt", receipt) && !receipt.empty() &&
				 receipt.size() <= 128 && readString(pending_ref, "item", item) &&
				 !item.empty() && item.size() <= 256 && validSingleItemStack(L, item);
	lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
	lua_getfield(L, -1, "venue_key");
	const bool has_venue = lua_type(L, -1) == LUA_TSTRING;
	const bool venue_is_nil = lua_isnil(L, -1);
	if (!venue_is_nil && !has_venue)
		valid = false;
	if (has_venue) {
		size_t length;
		const char *data = lua_tolstring(L, -1, &length);
		venue.assign(data, length);
	}
	lua_pop(L, 2);
	if (has_venue) {
		valid = valid && !venue.empty() && venue.size() <= 128;
		for (unsigned char ch : venue)
			valid = valid && ((ch >= '0' && ch <= '9') || ch == ':' || ch == 'n' ||
									 ch == 'w' || ch == 'r' || ch == 'f');
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
	lua_getfield(L, -1, "stock");
	const bool has_stock = !lua_isnil(L, -1);
	if (has_stock) {
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
			return finish(true, info_ref);
		}
		const int stock = lua_gettop(L);
		std::string stock_food, stock_venue;
		lua_getfield(L, stock, "food");
		const bool food_string = lua_type(L, -1) == LUA_TSTRING;
		if (food_string) {
			size_t length;
			const char *data = lua_tolstring(L, -1, &length);
			stock_food.assign(data, length);
		}
		lua_pop(L, 1);
		lua_getfield(L, stock, "venue_key");
		const bool venue_string = lua_type(L, -1) == LUA_TSTRING;
		if (venue_string) {
			size_t length;
			const char *data = lua_tolstring(L, -1, &length);
			stock_venue.assign(data, length);
		}
		lua_pop(L, 1);
		valid = valid && lua_istable(L, stock) && slot == "lunch" && food_string &&
				stock_food == item && venue_string && stock_venue == venue;
	}
	lua_settop(L, base);
	if (!valid) {
		luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
		return finish(true, info_ref);
	}

	auto releaseSeat = [&]() {
		if (slot != "lunch")
			return true;
		std::string seat_venue = venue;
		if (seat_venue.empty()) {
			lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
			lua_getfield(L, -1, "early_meal");
			const bool early = lua_toboolean(L, -1) != 0;
			lua_pop(L, 2);
			if (!early) {
				lua_getfield(L, route, "meal_venue_key");
				if (lua_type(L, -1) == LUA_TSTRING) {
					const char *data = lua_tostring(L, -1);
					if (std::string(data).rfind("home:", 0) != 0)
						seat_venue = data;
				}
				lua_pop(L, 1);
			}
		}
		if (seat_venue.empty())
			return true;
		for (unsigned char ch : seat_venue) {
			if ((ch < '0' || ch > '9') && ch != ':' && ch != 'n' && ch != 'w' &&
					ch != 'r' && ch != 'f')
				return false;
		}
		lua_pushvalue(L, release_seat);
		const std::string seat_key = "lunch:" + seat_venue;
		lua_pushlstring(L, seat_key.data(), seat_key.size());
		lua_pushlstring(L, home_key.data(), home_key.size());
		lua_pushnumber(L, day);
		lua_pushboolean(L, false);
		if (lua_pcall(L, 4, 1, 0) != 0) {
			lua_settop(L, base);
			return false;
		}
		const bool released = lua_toboolean(L, -1) != 0;
		lua_settop(L, base);
		return released;
	};

	if (pending_guid != guid) {
		if (!releaseSeat()) {
			luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
			return finish(true, info_ref);
		}
		lua_pushvalue(L, settle_retired);
		lua_pushlstring(L, home_key.data(), home_key.size());
		lua_pushlstring(L, pending_guid.data(), pending_guid.size());
		if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
			lua_settop(L, base);
			luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
			return finish(true, info_ref);
		}
		lua_settop(L, base);
		luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
		return finish(false, info_ref);
	}

	if (has_stock) {
		lua_getfield(L, meal_stock, "withdraw");
		lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
		lua_getfield(L, -1, "stock");
		lua_remove(L, -2);
		if (!lua_isfunction(L, base + 1) || lua_pcall(L, 1, 1, 0) != 0 ||
				!lua_toboolean(L, -1)) {
			lua_settop(L, base);
			luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
			return finish(true, info_ref);
		}
		lua_settop(L, base);
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "feed_native_mob_once");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
		return finish(true, info_ref);
	}
	lua_pushvalue(L, object);
	lua_getglobal(L, "ItemStack");
	lua_pushlstring(L, item.data(), item.size());
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_settop(L, base);
		luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
		return finish(true, info_ref);
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, pending_ref);
	lua_getfield(L, -1, "receipt");
	lua_remove(L, -2);
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
		return finish(true, info_ref);
	}
	lua_settop(L, base);
	if (!releaseSeat()) {
		luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
		return finish(true, info_ref);
	}

	const std::string meal_key = "meal:" + home_key;
	lua_getfield(L, storage, "get_string");
	lua_pushvalue(L, storage);
	lua_pushlstring(L, meal_key.data(), meal_key.size());
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
		return finish(true, info_ref);
	}
	size_t ledger_length;
	const char *ledger_data = lua_tolstring(L, -1, &ledger_length);
	const std::string ledger(ledger_data, ledger_length);
	lua_settop(L, base);
	std::string previous_slots;
	const size_t colon = ledger.find(':');
	if (colon != std::string::npos && colon > 0) {
		const std::string previous_day = ledger.substr(0, colon);
		char *end = nullptr;
		const double parsed_day = std::strtod(previous_day.c_str(), &end);
		if (end == previous_day.c_str() + previous_day.size() && parsed_day == day)
			previous_slots = ledger.substr(colon + 1);
	}
	bool committed = true;
	if (previous_slots.find(slot + ",") == std::string::npos) {
		std::string updated_day = std::to_string(static_cast<long long>(day));
		const std::string updated = updated_day + ":" + previous_slots + slot + ",";
		lua_getfield(L, storage, "set_string");
		lua_pushvalue(L, storage);
		lua_pushlstring(L, meal_key.data(), meal_key.size());
		lua_pushlstring(L, updated.data(), updated.size());
		if (lua_pcall(L, 3, 1, 0) != 0)
			committed = false;
		else {
			committed = true;
			lua_pop(L, 1);
		}
	}
	if (committed) {
		lua_getfield(L, storage, "set_string");
		lua_pushvalue(L, storage);
		lua_pushlstring(L, pending_key.data(), pending_key.size());
		lua_pushliteral(L, "");
		if (lua_pcall(L, 3, 0, 0) != 0)
			lua_pop(L, 1);
	}
	if (committed && slot == "lunch") {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "set_native_mob_task_target");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, object);
			lua_pushnil(L);
			if (lua_pcall(L, 2, 0, 0) != 0)
				lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		for (const char *field : {"meal_venue_key", "meal_venue_pos", "destination"}) {
			lua_pushnil(L);
			lua_setfield(L, route, field);
		}
	}
	luaL_unref(L, LUA_REGISTRYINDEX, pending_ref);
	return finish(true, info_ref);
}

int ModApiFmMob::l_native_earth_citizen_bound_call(lua_State *L)
{
	const int supplied = lua_gettop(L);
	const int expected = lua_tointeger(L, lua_upvalueindex(3));
	const int bound = lua_tointeger(L, lua_upvalueindex(4));
	lua_pushvalue(L, lua_upvalueindex(1));
	for (int i = 1; i <= expected; ++i) {
		if (i <= supplied)
			lua_pushvalue(L, i);
		else
			lua_pushnil(L);
	}
	for (int i = 1; i <= bound; ++i)
		lua_rawgeti(L, lua_upvalueindex(2), i);
	lua_call(L, expected + bound, LUA_MULTRET);
	return lua_gettop(L) - supplied;
}

int ModApiFmMob::l_native_earth_citizen_bound_queue(lua_State *L)
{
	const int arguments = lua_gettop(L);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, lua_upvalueindex(2));
	for (int i = 1; i <= 3; ++i) {
		if (i <= arguments)
			lua_pushvalue(L, i);
		else
			lua_pushnil(L);
	}
	lua_call(L, 4, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_lifecycle(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	lua_pushcfunction(L, l_native_earth_citizen_rollback_context);
	lua_call(L, 0, 1);
	const int context = lua_gettop(L);
	lua_newtable(L);
	const int result = lua_gettop(L);
	auto bind = [&](lua_CFunction function, int expected,
						std::initializer_list<int> values) {
		lua_pushcfunction(L, function);
		lua_createtable(L, values.size(), 0);
		int i = 0;
		for (int index : values) {
			lua_pushvalue(L, index);
			lua_rawseti(L, -2, ++i);
		}
		lua_pushinteger(L, expected);
		lua_pushinteger(L, values.size());
		lua_pushcclosure(L, l_native_earth_citizen_bound_call, 4);
		return lua_gettop(L);
	};
	auto publish = [&](const char *name, int index) {
		lua_pushvalue(L, index);
		lua_setfield(L, result, name);
	};
	const int settle = bind(l_native_earth_citizen_settle_meal, 2, {1, 2});
	publish("settle_pending_meal_on_retirement", settle);
	lua_pushcfunction(L, l_native_earth_mob_find_at_home);
	lua_setfield(L, result, "find_native_mob_at_home");
	const int active = bind(l_native_earth_wildlife_write_active, 2, {1, 2});
	publish("write_wildlife_active_marker", active);
	const int finalize = bind(l_native_earth_wildlife_finalize, 4, {1, 2});
	publish("finalize_wildlife_spawn", finalize);
	const int persist = bind(l_native_earth_citizen_persist_identity, 2, {1, 2});
	publish("persist_citizen_identity", persist);
	// The queue function takes its context before its event arguments.
	lua_pushcfunction(L, l_native_earth_citizen_queue_rollback);
	lua_pushvalue(L, context);
	lua_pushcclosure(L, l_native_earth_citizen_bound_queue, 2);
	const int queue_callback = lua_gettop(L);
	const int rollback =
			bind(l_native_earth_citizen_rollback_spawn, 4, {1, 2, queue_callback});
	publish("rollback_citizen_spawn", rollback);
	const int retry_rollbacks =
			bind(l_native_earth_citizen_retry_rollbacks, 0, {context, 1, 2});
	publish("retry_citizen_spawn_rollbacks", retry_rollbacks);
	const int retry_deaths =
			bind(l_native_earth_citizen_retry_deaths, 0, {context, 1, 2, settle});
	publish("retry_citizen_death_records", retry_deaths);
	const int on_death =
			bind(l_native_earth_citizen_on_death, 1, {context, 1, 2, 3, settle});
	lua_getglobal(L, "freeminer_earth_mobs");
	luaL_checktype(L, -1, LUA_TTABLE);
	lua_pushvalue(L, on_death);
	lua_setfield(L, -2, "on_citizen_death");
	lua_pop(L, 1);
	lua_pushcfunction(L, l_register_on_native_mob_death);
	lua_pushvalue(L, on_death);
	lua_call(L, 1, 0);
	lua_pushcfunction(L, l_native_earth_wildlife_register_deactivation);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 2, 0);
	lua_pushvalue(L, result);
	return 1;
}
