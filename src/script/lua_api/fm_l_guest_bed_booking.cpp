// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_rules_common.h"

int ModApiFmMob::l_native_guest_bed_service_check(lua_State *L)
{
	luaL_checkstack(L, 16, "native guest bed service check stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 4)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "the inn service is closed");
		return 2;
	}
	lua_getfield(L, 1, "residents");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "the inn service is closed");
		return 2;
	}
	lua_pushvalue(L, 2);
	lua_gettable(L, -2);
	const int resident = lua_gettop(L);
	if (!lua_istable(L, resident)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "the inn service is closed");
		return 2;
	}
	lua_getfield(L, resident, "role");
	const bool innkeeper = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "innkeeper";
	lua_pop(L, 1);
	if (!innkeeper) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "the inn service is closed");
		return 2;
	}
	lua_getfield(L, 4, "is_shop_offer_open");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "the inn service is closed");
		return 2;
	}
	lua_newtable(L);
	lua_getfield(L, 1, "shop_schedules");
	if (lua_istable(L, -1)) {
		lua_pushvalue(L, 2);
		lua_gettable(L, -2);
		lua_remove(L, -2);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "the inn service is closed");
		return 2;
	}
	lua_pop(L, 1);
	lua_getfield(L, 1, "shop_offer_version");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
	}
	const bool version_matches = lua_equal(L, -1, 3) != 0;
	lua_pop(L, 1);
	if (!version_matches) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "inn hours changed; open the conversation again");
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_create_booking(lua_State *L)
{
	luaL_checkstack(L, 32, "native guest bed booking transaction stack");
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TSTRING ||
			lua_type(L, 5) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 5)) ||
			lua_tonumber(L, 5) < 0.0 || !lua_istable(L, 6) || !lua_istable(L, 7) ||
			!lua_isfunction(L, 8) || !lua_isfunction(L, 9) || !lua_isfunction(L, 10) ||
			lua_type(L, 11) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 11)) ||
			lua_tonumber(L, 11) < 0.0)
		return fail("invalid bed booking");
	const double current_time = lua_tonumber(L, 5);
	const double reservation_seconds = lua_tonumber(L, 11);
	lua_getfield(L, 1, "guest_bed_reservations");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, 1, "guest_bed_reservations");
	}
	const int reservations = lua_gettop(L);
	lua_pushvalue(L, 3);
	lua_gettable(L, reservations);
	const int previous = lua_gettop(L);
	if (guest_reservation_active(L, previous, current_time)) {
		lua_getfield(L, previous, "player");
		const bool same_player = lua_equal(L, -1, 4) != 0;
		lua_pop(L, 1);
		if (!same_player)
			return fail("bed was just booked by another visitor");
		lua_pushvalue(L, 8);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, previous);
		lua_pushvalue(L, 6);
		if (lua_pcall(L, 4, 1, 0) != 0 || !lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			return fail("bed booking index could not be verified");
		}
		lua_pop(L, 1);
		lua_createtable(L, 0, 4);
		const int result = lua_gettop(L);
		lua_getfield(L, previous, "id");
		lua_setfield(L, result, "id");
		lua_pushvalue(L, 3);
		lua_setfield(L, result, "bed_id");
		lua_getfield(L, previous, "expires");
		lua_setfield(L, result, "expires");
		lua_pushvalue(L, 7);
		lua_setfield(L, result, "standing");
		return 1;
	}

	lua_newtable(L);
	const int superseded_positions = lua_gettop(L);
	int superseded_count = 1;
	lua_pushnil(L);
	while (lua_next(L, reservations) != 0) {
		const int other_bed_id = lua_gettop(L) - 1;
		const int reservation = lua_gettop(L);
		if (lua_istable(L, reservation)) {
			lua_getfield(L, reservation, "player");
			const bool same_player = lua_equal(L, -1, 4) != 0;
			lua_pop(L, 1);
			if (same_player) {
				if (!lua_equal(L, other_bed_id, 3)) {
					lua_getfield(L, reservation, "position");
					lua_rawseti(L, superseded_positions, superseded_count++);
				}
				lua_pushvalue(L, other_bed_id);
				lua_pushnil(L);
				lua_settable(L, reservations);
			}
		}
		lua_pop(L, 1);
	}

	lua_getfield(L, 1, "next_guest_bed_reservation");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 1);
	}
	const int sequence = lua_gettop(L);
	if (lua_type(L, sequence) != LUA_TNUMBER ||
			!std::isfinite(lua_tonumber(L, sequence)) ||
			std::floor(lua_tonumber(L, sequence)) != lua_tonumber(L, sequence) ||
			lua_tonumber(L, sequence) < 1.0 || lua_tonumber(L, sequence) >= 2147483647.0)
		return fail("bed booking sequence exhausted");

	lua_createtable(L, 0, 5);
	const int reservation = lua_gettop(L);
	lua_pushvalue(L, sequence);
	lua_setfield(L, reservation, "id");
	lua_pushvalue(L, 4);
	lua_setfield(L, reservation, "player");
	lua_pushnumber(L, current_time);
	lua_setfield(L, reservation, "created");
	lua_createtable(L, 0, 3);
	const char *axes[] = {"x", "y", "z"};
	for (const char *axis : axes) {
		lua_getfield(L, 6, axis);
		lua_setfield(L, -2, axis);
	}
	lua_setfield(L, reservation, "position");
	lua_pushnumber(L, current_time + reservation_seconds);
	lua_setfield(L, reservation, "expires");
	lua_pushvalue(L, 3);
	lua_pushvalue(L, reservation);
	lua_settable(L, reservations);

	lua_pushvalue(L, 8);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, reservation);
	lua_pushvalue(L, 6);
	if (lua_pcall(L, 4, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return fail("bed booking index could not be saved");
	}
	lua_pop(L, 1);
	lua_pushvalue(L, 9);
	lua_pushvalue(L, 2);
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, reservations);
	lua_setfield(L, -2, "guest_bed_reservations");
	lua_pushnumber(L, lua_tonumber(L, sequence) + 1.0);
	lua_setfield(L, -2, "next_guest_bed_reservation");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushvalue(L, 10);
		lua_pushvalue(L, 6);
		lua_pcall(L, 1, 0, 0);
		return fail("bed booking could not be saved");
	}
	lua_pop(L, 1);
	for (int i = 1; i < superseded_count; ++i) {
		lua_pushvalue(L, 10);
		lua_rawgeti(L, superseded_positions, i);
		if (lua_pcall(L, 1, 0, 0) != 0)
			lua_pop(L, 1);
	}
	lua_createtable(L, 0, 4);
	lua_pushvalue(L, sequence);
	lua_setfield(L, -2, "id");
	lua_pushvalue(L, 3);
	lua_setfield(L, -2, "bed_id");
	lua_pushnumber(L, current_time + reservation_seconds);
	lua_setfield(L, -2, "expires");
	lua_pushvalue(L, 7);
	lua_setfield(L, -2, "standing");
	return 1;
}

int ModApiFmMob::l_native_guest_bed_renew_booking(lua_State *L)
{
	luaL_checkstack(L, 24, "native guest bed renewal transaction stack");
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TSTRING ||
			lua_type(L, 5) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 5)) ||
			lua_tonumber(L, 5) < 0.0 || !lua_istable(L, 6) || !lua_istable(L, 7) ||
			!lua_isfunction(L, 8) || !lua_isfunction(L, 9) ||
			lua_type(L, 10) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 10)) ||
			lua_tonumber(L, 10) < 0.0 || lua_type(L, 11) != LUA_TNUMBER ||
			!std::isfinite(lua_tonumber(L, 11)) || lua_tonumber(L, 11) < 0.0)
		return fail("invalid bed renewal");
	const double current_time = lua_tonumber(L, 5);
	const double reservation_seconds = lua_tonumber(L, 10);
	const double maximum_seconds = lua_tonumber(L, 11);
	lua_getfield(L, 1, "guest_bed_reservations");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int reservations = lua_gettop(L);
	lua_pushvalue(L, 3);
	lua_gettable(L, reservations);
	const int reservation = lua_gettop(L);
	if (!guest_reservation_active(L, reservation, current_time))
		return fail("your bed booking is no longer active");
	lua_getfield(L, reservation, "player");
	const bool same_player = lua_equal(L, -1, 4) != 0;
	lua_pop(L, 1);
	if (!same_player)
		return fail("your bed booking is no longer active");
	lua_getfield(L, reservation, "expires");
	const double old_expires = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, reservation, "created");
	const bool valid_created =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1)) &&
			lua_tonumber(L, -1) >= 0.0 && lua_tonumber(L, -1) <= current_time;
	const double created = valid_created
								   ? lua_tonumber(L, -1)
								   : std::max(0.0, old_expires - reservation_seconds);
	lua_pop(L, 1);
	const double max_expires = created + maximum_seconds;
	const double expires = std::min(
			max_expires, std::max(old_expires, current_time + reservation_seconds));
	if (expires <= old_expires) {
		lua_createtable(L, 0, 6);
		lua_getfield(L, reservation, "id");
		lua_setfield(L, -2, "id");
		lua_pushvalue(L, 3);
		lua_setfield(L, -2, "bed_id");
		lua_pushnumber(L, created);
		lua_setfield(L, -2, "created");
		lua_pushnumber(L, old_expires);
		lua_setfield(L, -2, "expires");
		lua_pushvalue(L, 7);
		lua_setfield(L, -2, "standing");
		lua_pushboolean(L, false);
		lua_setfield(L, -2, "renewed");
		return 1;
	}
	lua_pushnumber(L, created);
	lua_setfield(L, reservation, "created");
	lua_getfield(L, reservation, "position");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_createtable(L, 0, 3);
		const char *axes[] = {"x", "y", "z"};
		for (const char *axis : axes) {
			lua_getfield(L, 6, axis);
			lua_setfield(L, -2, axis);
		}
		lua_pushvalue(L, -1);
		lua_setfield(L, reservation, "position");
	}
	lua_pop(L, 1);
	lua_pushnumber(L, expires);
	lua_setfield(L, reservation, "expires");
	lua_pushvalue(L, 8);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, reservation);
	lua_pushvalue(L, 6);
	if (lua_pcall(L, 4, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return fail("bed renewal index could not be saved");
	}
	lua_pop(L, 1);
	lua_pushvalue(L, 9);
	lua_pushvalue(L, 2);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, reservations);
	lua_setfield(L, -2, "guest_bed_reservations");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return fail("bed renewal could not be saved");
	}
	lua_pop(L, 1);
	lua_createtable(L, 0, 6);
	lua_getfield(L, reservation, "id");
	lua_setfield(L, -2, "id");
	lua_pushvalue(L, 3);
	lua_setfield(L, -2, "bed_id");
	lua_pushnumber(L, created);
	lua_setfield(L, -2, "created");
	lua_pushnumber(L, expires);
	lua_setfield(L, -2, "expires");
	lua_pushvalue(L, 7);
	lua_setfield(L, -2, "standing");
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "renewed");
	return 1;
}
