#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include "common/c_converter.h"
#include "database/database.h"
#include "environment.h"
#include "server.h"
#include "server/fm_value.h"
#include "serverenvironment.h"
#include "scripting_server.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
constexpr const char *GUEST_BED_STORAGE_MOD = "freeminer_villagers";

bool safe_position_table(lua_State *L, int index)
{
	index = index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
	if (!lua_istable(L, index))
		return false;
	const char *axes[] = {"x", "y", "z"};
	for (const char *axis : axes) {
		lua_getfield(L, index, axis);
		const bool safe = lua_type(L, -1) == LUA_TNUMBER &&
						  lua_tonumber(L, -1) >= -32767.0 &&
						  lua_tonumber(L, -1) <= 32766.0;
		lua_pop(L, 1);
		if (!safe)
			return false;
	}
	return true;
}

bool guest_bed_index_key(lua_State *L, int position, std::string &key)
{
	if (!safe_position_table(L, position))
		return false;
	position = position > 0 || position <= LUA_REGISTRYINDEX
					   ? position
					   : lua_gettop(L) + position + 1;
	key = "guest_bed_index:";
	bool first = true;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		std::size_t length = 0;
		const char *value = lua_tolstring(L, -1, &length);
		if (!value) {
			lua_pop(L, 1);
			return false;
		}
		if (!first)
			key += ':';
		first = false;
		key.append(value, length);
		lua_pop(L, 1);
	}
	return true;
}

bool push_core_function(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}

bool push_guest_village_view(
		lua_State *L, int village_id, const char *const *fields, int field_count)
{
	if (push_core_function(L, "native_village_store_fields")) {
		lua_pushvalue(L, village_id);
		lua_createtable(L, field_count, 0);
		for (int i = 0; i < field_count; ++i) {
			lua_pushstring(L, fields[i]);
			lua_rawseti(L, -2, i + 1);
		}
		if (lua_pcall(L, 2, 1, 0) == 0 && lua_istable(L, -1))
			return true;
		lua_pop(L, 1);
	}
	if (!push_core_function(L, "native_village_store_load")) {
		lua_pushnil(L);
		return false;
	}
	lua_pushvalue(L, village_id);
	if (lua_pcall(L, 1, 2, 0) != 0) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	if (lua_istable(L, -2)) {
		lua_remove(L, -1);
		return true;
	}
	lua_pop(L, 2);
	lua_pushnil(L);
	return false;
}

int guest_bed_rightclick(lua_State *L)
{
	luaL_checkstack(L, 20, "native guest bed right-click stack");
	const int argument_count = lua_gettop(L);
	auto call_original = [&]() {
		lua_settop(L, argument_count);
		lua_pushvalue(L, lua_upvalueindex(1));
		for (int i = 1; i <= argument_count; ++i)
			lua_pushvalue(L, i);
		lua_call(L, argument_count, LUA_MULTRET);
		return lua_gettop(L) - argument_count;
	};
	auto send_message = [L](const std::string &player, const char *message) {
		if (!push_core_function(L, "chat_send_player"))
			return;
		lua_pushlstring(L, player.data(), player.size());
		lua_pushstring(L, message);
		if (lua_pcall(L, 2, 0, 0) != 0)
			lua_pop(L, 1);
	};
	if (argument_count < 2 || lua_isnil(L, 2))
		return call_original();
	lua_getfield(L, 2, "is_player");
	if (!lua_isfunction(L, -1))
		return call_original();
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return call_original();
	const bool is_player = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!is_player)
		return call_original();
	lua_getfield(L, 2, "get_player_name");
	if (!lua_isfunction(L, -1))
		return call_original();
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
		return call_original();
	std::size_t player_length = 0;
	const char *player_value = lua_tolstring(L, -1, &player_length);
	const std::string player(player_value, player_length);
	lua_pop(L, 1);
	if (!push_core_function(L, "native_guest_bed_position_from_node")) {
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	const int bed_position = lua_gettop(L);
	if (!push_core_function(L, "native_guest_bed_game_time")) {
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	if (lua_pcall(L, 0, 1, 0) != 0) {
		lua_pop(L, 1);
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	if (lua_type(L, -1) != LUA_TNUMBER) {
		lua_pop(L, 1);
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	const double current_time = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!push_core_function(L, "native_guest_bed_reservation_at")) {
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	lua_pushvalue(L, bed_position);
	lua_pushnumber(L, current_time);
	if (!push_core_function(L, "native_guest_bed_index_clear")) {
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	if (lua_pcall(L, 3, 2, 0) != 0) {
		lua_pop(L, 1);
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	const int reservation = lua_gettop(L) - 1;
	const bool lookup_failed = !lua_isnil(L, -1);
	if (lookup_failed) {
		send_message(player, "Bed booking information is unavailable; please try again.");
		return 0;
	}
	if (lua_istable(L, reservation)) {
		lua_getfield(L, reservation, "player");
		const bool reserved_for_other =
				lua_type(L, -1) == LUA_TSTRING && lua_tostring(L, -1) != player;
		lua_pop(L, 1);
		if (reserved_for_other) {
			send_message(player, "This bed is booked by another village guest.");
			return 0;
		}
	}
	return call_original();
}

bool point_values(lua_State *L, int index, double values[3])
{
	index = index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
	if (!lua_istable(L, index))
		return false;
	const char *axes[] = {"x", "y", "z"};
	for (int axis = 0; axis < 3; ++axis) {
		lua_getfield(L, index, axes[axis]);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER;
		if (valid)
			values[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

bool inside_bounds(lua_State *L, int position, int bounds)
{
	double point[3] = {};
	if (!point_values(L, position, point) || !lua_istable(L, bounds))
		return false;
	const char *minimum_fields[] = {"x", "y", "z"};
	const char *maximum_fields[] = {"x", "y", "z"};
	for (int axis = 0; axis < 3; ++axis) {
		lua_getfield(L, bounds, "min");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_getfield(L, -1, minimum_fields[axis]);
		const bool min_valid = lua_type(L, -1) == LUA_TNUMBER;
		const double minimum = min_valid ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 2);
		lua_getfield(L, bounds, "max");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_getfield(L, -1, maximum_fields[axis]);
		const bool max_valid = lua_type(L, -1) == LUA_TNUMBER;
		const double maximum = max_valid ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 2);
		if (!min_valid || !max_valid || point[axis] < minimum || point[axis] > maximum)
			return false;
	}
	return true;
}

bool inside_xz_radius(lua_State *L, int position, int center, double radius)
{
	position = position > 0 || position <= LUA_REGISTRYINDEX
					   ? position
					   : lua_gettop(L) + position + 1;
	center = center > 0 || center <= LUA_REGISTRYINDEX ? center
													   : lua_gettop(L) + center + 1;
	if (!lua_istable(L, position) || !lua_istable(L, center))
		return false;
	lua_getfield(L, position, "x");
	const bool position_x_valid = lua_type(L, -1) == LUA_TNUMBER;
	const double position_x = position_x_valid ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, position, "z");
	const bool position_z_valid = lua_type(L, -1) == LUA_TNUMBER;
	const double position_z = position_z_valid ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, center, "x");
	const bool center_x_valid = lua_type(L, -1) == LUA_TNUMBER;
	const double center_x = center_x_valid ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, center, "z");
	const bool center_z_valid = lua_type(L, -1) == LUA_TNUMBER;
	const double center_z = center_z_valid ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (!position_x_valid || !position_z_valid || !center_x_valid || !center_z_valid)
		return false;
	const double dx = position_x - center_x;
	const double dz = position_z - center_z;
	return dx * dx + dz * dz <= radius * radius;
}

bool inside_radius(lua_State *L, int position, int center, double radius)
{
	double first[3] = {};
	double second[3] = {};
	if (!point_values(L, position, first) || !point_values(L, center, second))
		return false;
	double distance_squared = 0.0;
	for (int axis = 0; axis < 3; ++axis) {
		const double delta = first[axis] - second[axis];
		distance_squared += delta * delta;
	}
	return distance_squared <= radius * radius;
}

int placer_get_player_name(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	return 1;
}

int placer_get_look_dir(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	return 1;
}

int placer_get_player_control(lua_State *L)
{
	lua_createtable(L, 0, 1);
	lua_pushboolean(L, false);
	lua_setfield(L, -2, "sneak");
	return 1;
}

int placer_is_player(lua_State *L)
{
	lua_pushboolean(L, false);
	return 1;
}

ModStorageDatabase *guest_bed_storage_database(lua_State *L)
{
	Server *server = ModApiBase::getServer(L);
	return server ? server->getModStorageDatabase() : nullptr;
}

void push_village_placer(lua_State *L, int actor_name, int look_direction)
{
	actor_name = actor_name > 0 || actor_name <= LUA_REGISTRYINDEX
						 ? actor_name
						 : lua_gettop(L) + actor_name + 1;
	look_direction = look_direction > 0 || look_direction <= LUA_REGISTRYINDEX
							 ? look_direction
							 : lua_gettop(L) + look_direction + 1;
	lua_createtable(L, 0, 4);
	lua_pushvalue(L, actor_name);
	lua_pushcclosure(L, placer_get_player_name, 1);
	lua_setfield(L, -2, "get_player_name");
	lua_pushvalue(L, look_direction);
	lua_pushcclosure(L, placer_get_look_dir, 1);
	lua_setfield(L, -2, "get_look_dir");
	lua_pushcfunction(L, placer_get_player_control);
	lua_setfield(L, -2, "get_player_control");
	lua_pushcfunction(L, placer_is_player);
	lua_setfield(L, -2, "is_player");
}

bool guest_reservation_active(lua_State *L, int reservation, double current_time)
{
	reservation = reservation > 0 || reservation <= LUA_REGISTRYINDEX
						  ? reservation
						  : lua_gettop(L) + reservation + 1;
	if (!lua_istable(L, reservation))
		return false;
	lua_getfield(L, reservation, "player");
	const bool player_valid =
			lua_type(L, -1) == LUA_TSTRING && lua_tostring(L, -1)[0] != '\0';
	lua_pop(L, 1);
	lua_getfield(L, reservation, "id");
	const bool id_valid = lua_type(L, -1) == LUA_TNUMBER &&
						  std::isfinite(lua_tonumber(L, -1)) &&
						  std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, reservation, "expires");
	const bool expiry_valid =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
	const double expires = expiry_valid ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	return player_valid && id_valid && expiry_valid && expires > current_time;
}

void push_guest_reservation_copy(lua_State *L, int reservation)
{
	lua_createtable(L, 0, 5);
	for (const char *field : {"id", "player", "created", "expires"}) {
		lua_getfield(L, reservation, field);
		lua_setfield(L, -2, field);
	}
	lua_getfield(L, reservation, "position");
	if (lua_istable(L, -1)) {
		const int source = lua_gettop(L);
		lua_createtable(L, 0, 3);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, source, axis);
			lua_setfield(L, -2, axis);
		}
		lua_setfield(L, -3, "position");
	}
	lua_pop(L, 1);
}

bool guest_reservation_player_differs(lua_State *L, int reservation, int player)
{
	reservation = reservation > 0 || reservation <= LUA_REGISTRYINDEX
						  ? reservation
						  : lua_gettop(L) + reservation + 1;
	player = player > 0 || player <= LUA_REGISTRYINDEX ? player
													   : lua_gettop(L) + player + 1;
	lua_getfield(L, reservation, "player");
	const bool differs = lua_equal(L, -1, player) == 0;
	lua_pop(L, 1);
	return differs;
}

void clear_guest_reservation_index(lua_State *L, int clear_function, int reservation)
{
	clear_function = clear_function > 0 || clear_function <= LUA_REGISTRYINDEX
							 ? clear_function
							 : lua_gettop(L) + clear_function + 1;
	reservation = reservation > 0 || reservation <= LUA_REGISTRYINDEX
						  ? reservation
						  : lua_gettop(L) + reservation + 1;
	if (!lua_isfunction(L, clear_function))
		return;
	lua_pushvalue(L, clear_function);
	lua_getfield(L, reservation, "position");
	if (lua_pcall(L, 1, 0, 0) != 0)
		lua_pop(L, 1);
}

int guest_bed_booking_orchestrate(lua_State *L, bool renew)
{
	luaL_checkstack(L, 32, "native guest bed booking orchestration stack");
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	if (lua_type(L, 2) != LUA_TSTRING || lua_objlen(L, 2) == 0 || lua_objlen(L, 2) > 64 ||
			lua_type(L, 3) != LUA_TSTRING || lua_objlen(L, 3) == 0 ||
			lua_objlen(L, 3) > 96 || lua_type(L, 4) != LUA_TSTRING ||
			lua_objlen(L, 4) == 0 || lua_objlen(L, 4) > 64 || !lua_istable(L, 6) ||
			!lua_isfunction(L, 7) || !lua_isfunction(L, 8) || !lua_isfunction(L, 9) ||
			lua_type(L, 10) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 10)) ||
			lua_tonumber(L, 10) < 0.0 ||
			(renew && (lua_type(L, 11) != LUA_TNUMBER ||
							  !std::isfinite(lua_tonumber(L, 11)) ||
							  lua_tonumber(L, 11) < 0.0)))
		return fail(renew ? "invalid bed renewal" : "invalid bed booking");
	const int original_top = lua_gettop(L);
	static constexpr const char *BOOK_FIELDS[] = {"beds", "boundary",
			"guest_bed_reservations", "meeting", "next_guest_bed_reservation",
			"residents", "resource_areas", "sector_approach_bounds", "sectors",
			"setup_actor", "shop_offer_version", "shop_schedules", "stockpile"};
	static constexpr const char *RENEW_FIELDS[] = {"beds", "boundary",
			"guest_bed_reservations", "meeting", "residents", "resource_areas",
			"sector_approach_bounds", "sectors", "setup_actor", "shop_offer_version",
			"shop_schedules", "stockpile"};
	const char *const *fields = renew ? RENEW_FIELDS : BOOK_FIELDS;
	const int field_count = renew ? 12 : 13;
	if (!push_guest_village_view(L, 1, fields, field_count))
		return fail("village service unavailable");
	const int village = lua_gettop(L);
	if (!push_core_function(L, "native_guest_bed_game_time"))
		return fail("village service unavailable");
	if (lua_pcall(L, 0, 1, 0) != 0 || lua_type(L, -1) != LUA_TNUMBER ||
			!std::isfinite(lua_tonumber(L, -1)) || lua_tonumber(L, -1) < 0.0)
		return fail("village service unavailable");
	const double current_time = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!push_core_function(L, "native_guest_bed_service_check"))
		return fail("the inn service is closed");
	lua_pushvalue(L, village);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 6);
	if (lua_pcall(L, 4, 2, 0) != 0)
		return fail("the inn service is closed");
	const bool service_open = lua_toboolean(L, -2) != 0;
	const std::string service_error = lua_type(L, -1) == LUA_TSTRING
											  ? lua_tostring(L, -1)
											  : "the inn service is closed";
	lua_pop(L, 2);
	if (!service_open)
		return fail(service_error.c_str());
	lua_getfield(L, village, "beds");
	if (!lua_istable(L, -1))
		return fail(renew ? "your bed booking is no longer active"
						  : "bed is no longer vacant and usable");
	lua_pushvalue(L, 3);
	lua_gettable(L, -2);
	lua_remove(L, -2);
	const int bed = lua_gettop(L);
	if (!push_core_function(L, "native_guest_bed_checked_standing"))
		return fail(renew ? "your bed booking is no longer active"
						  : "bed is no longer vacant and usable");
	lua_pushvalue(L, village);
	lua_pushvalue(L, bed);
	lua_pushvalue(L, 6);
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_istable(L, -1))
		return fail(renew ? "your bed booking is no longer active"
						  : "bed is no longer vacant and usable");
	const int standing = lua_gettop(L);
	if (!renew) {
		if (!push_core_function(L, "native_guest_bed_remove_expired"))
			return fail("village service unavailable");
		lua_pushvalue(L, village);
		lua_pushnumber(L, current_time);
		lua_pushvalue(L, 9);
		if (lua_pcall(L, 3, 0, 0) != 0)
			lua_pop(L, 1);
	}
	if (!push_core_function(L, renew ? "native_guest_bed_renew_booking"
									 : "native_guest_bed_create_booking"))
		return fail(renew ? "bed renewal could not be saved"
						  : "bed booking could not be saved");
	lua_pushvalue(L, village);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_pushnumber(L, current_time);
	lua_getfield(L, bed, "pos");
	lua_pushvalue(L, standing);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	if (renew) {
		lua_pushvalue(L, 10);
		lua_pushvalue(L, 11);
	} else {
		lua_pushvalue(L, 9);
		lua_pushvalue(L, 10);
	}
	if (lua_pcall(L, 11, 2, 0) != 0) {
		lua_settop(L, original_top);
		return fail(renew ? "bed renewal could not be saved"
						  : "bed booking could not be saved");
	}
	return 2;
}
}
