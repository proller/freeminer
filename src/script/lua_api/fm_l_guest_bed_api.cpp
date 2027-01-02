// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

namespace
{
enum class GuestBedApiOperation : lua_Integer
{
	SECONDS_REMAINING,
	IS_RESERVED,
	RESERVED_AT,
	RESERVATION_AT,
	GET_BOOKING,
	CAN_RENEW,
	BOOK,
	RENEW,
};

void callGuestBedHelper(
		lua_State *L, lua_CFunction helper, int argument_count, int result_count)
{
	lua_pushcfunction(L, helper);
	for (int index = 1; index <= argument_count; ++index)
		lua_pushvalue(L, index);
	lua_call(L, argument_count, result_count);
}

void pushGuestBedTime(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_guest_bed_game_time");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		luaL_error(L, "native guest bed clock is unavailable");
	lua_call(L, 0, 1);
}
} // namespace

int ModApiFmMob::l_native_guest_bed_api_dispatch(lua_State *L)
{
	const int base = lua_gettop(L);
	const auto operation =
			static_cast<GuestBedApiOperation>(lua_tointeger(L, lua_upvalueindex(1)));
	switch (operation) {
	case GuestBedApiOperation::SECONDS_REMAINING:
		callGuestBedHelper(L, l_native_guest_bed_seconds_remaining, 1, 1);
		break;
	case GuestBedApiOperation::IS_RESERVED:
		lua_pushcfunction(L, l_native_guest_bed_is_reserved);
		for (int index = 1; index <= 3; ++index)
			lua_pushvalue(L, index);
		pushGuestBedTime(L);
		lua_pushvalue(L, lua_upvalueindex(4));
		lua_call(L, 5, LUA_MULTRET);
		break;
	case GuestBedApiOperation::RESERVED_AT:
		lua_pushcfunction(L, l_native_guest_bed_reserved_at);
		for (int index = 1; index <= 2; ++index)
			lua_pushvalue(L, index);
		pushGuestBedTime(L);
		lua_pushvalue(L, lua_upvalueindex(4));
		lua_call(L, 4, LUA_MULTRET);
		break;
	case GuestBedApiOperation::RESERVATION_AT:
		lua_pushcfunction(L, l_native_guest_bed_reservation_at);
		lua_pushvalue(L, 1);
		pushGuestBedTime(L);
		lua_pushvalue(L, lua_upvalueindex(4));
		lua_call(L, 3, LUA_MULTRET);
		break;
	case GuestBedApiOperation::GET_BOOKING:
		lua_pushcfunction(L, l_native_guest_bed_booking);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		pushGuestBedTime(L);
		lua_call(L, 3, LUA_MULTRET);
		break;
	case GuestBedApiOperation::CAN_RENEW:
		lua_pushcfunction(L, l_native_guest_bed_can_renew);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		pushGuestBedTime(L);
		lua_pushvalue(L, lua_upvalueindex(6));
		lua_pushvalue(L, lua_upvalueindex(7));
		lua_call(L, 5, LUA_MULTRET);
		break;
	case GuestBedApiOperation::BOOK:
	case GuestBedApiOperation::RENEW: {
		lua_pushcfunction(L, operation == GuestBedApiOperation::BOOK
									 ? l_native_guest_bed_book
									 : l_native_guest_bed_renew);
		for (int index = 1; index <= 5; ++index)
			lua_pushvalue(L, index);
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_pushvalue(L, lua_upvalueindex(3));
		lua_pushvalue(L, lua_upvalueindex(5));
		lua_pushvalue(L, lua_upvalueindex(4));
		lua_pushvalue(L, lua_upvalueindex(6));
		int arguments = 10;
		if (operation == GuestBedApiOperation::RENEW) {
			lua_pushvalue(L, lua_upvalueindex(7));
			++arguments;
		}
		lua_call(L, arguments, LUA_MULTRET);
		break;
	}
	}
	return lua_gettop(L) - base;
}

int ModApiFmMob::l_native_guest_bed_register_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_set_village_fields");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native village storage API is unavailable");
	const int store_set_fields = lua_gettop(L);

	struct Method
	{
		const char *name;
		GuestBedApiOperation operation;
	};
	static constexpr Method methods[] = {
			{"guest_bed_seconds_remaining", GuestBedApiOperation::SECONDS_REMAINING},
			{"guest_bed_is_reserved", GuestBedApiOperation::IS_RESERVED},
			{"guest_bed_reserved_at", GuestBedApiOperation::RESERVED_AT},
			{"guest_bed_reservation_at", GuestBedApiOperation::RESERVATION_AT},
			{"get_guest_bed_booking", GuestBedApiOperation::GET_BOOKING},
			{"guest_bed_can_renew", GuestBedApiOperation::CAN_RENEW},
			{"book_guest_bed", GuestBedApiOperation::BOOK},
			{"renew_guest_bed", GuestBedApiOperation::RENEW},
	};
	for (const Method &method : methods) {
		lua_pushinteger(L, static_cast<lua_Integer>(method.operation));
		lua_pushvalue(L, 1);
		lua_pushcfunction(L, l_native_guest_bed_index_write);
		lua_pushcfunction(L, l_native_guest_bed_index_clear);
		lua_pushvalue(L, store_set_fields);
		lua_pushinteger(L, 300);
		lua_pushinteger(L, 900);
		lua_pushcclosure(L, l_native_guest_bed_api_dispatch, 7);
		lua_setfield(L, 1, method.name);
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_on_mods_loaded");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native mod lifecycle API is unavailable");
	lua_pushcfunction(L, l_native_guest_bed_install_rightclick);
	lua_call(L, 1, 0);
	return 0;
}
