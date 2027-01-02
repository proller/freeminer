// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <string>
#include <string_view>
#include <unordered_set>

namespace
{
std::unordered_set<std::string> REJECTED_RESIDENT_SPAWNS;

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

std::string resident_key(lua_State *L, int village_index, int resident_index)
{
	std::size_t village_length = 0;
	std::size_t resident_length = 0;
	const char *village = lua_tolstring(L, village_index, &village_length);
	const char *resident = lua_tolstring(L, resident_index, &resident_length);
	std::string key(village, village_length);
	key += ':';
	key.append(resident, resident_length);
	return key;
}

bool valid_id(lua_State *L, int index)
{
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	std::size_t length = 0;
	const char *id = lua_tolstring(L, index, &length);
	if (length == 0 || length > 64)
		return false;
	for (std::size_t i = 0; i < length; ++i) {
		const char c = id[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
					(c >= '0' && c <= '9') || c == '_' || c == '-'))
			return false;
	}
	return true;
}

bool resident_is_active(lua_State *L, int active_residents, const std::string &key)
{
	lua_pushlstring(L, key.data(), key.size());
	lua_gettable(L, active_residents);
	const bool active = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return active;
}

void push_position(lua_State *L, const double position[3])
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, position[0]);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, position[1]);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, position[2]);
	lua_setfield(L, -2, "z");
}

void push_resident_fields(lua_State *L, bool rejected)
{
	lua_createtable(L, 0, rejected ? 2 : 1);
	lua_pushboolean(L, !rejected);
	lua_setfield(L, -2, "spawned");
	if (rejected) {
		lua_pushliteral(L, "rejected");
		lua_setfield(L, -2, "spawn_outcome");
	}
}

int fail(lua_State *L, const std::string &message)
{
	lua_pushnil(L);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}
} // namespace

int ModApiFmMob::l_native_village_spawn_resident(lua_State *L)
{
	luaL_checkstack(L, 24, "native resident spawn transaction stack");
	if (!valid_id(L, 1) || !valid_id(L, 2) || !lua_istable(L, 3) || !lua_istable(L, 4))
		return fail(L, "invalid resident spawn request");
	const std::string key = resident_key(L, 1, 2);
	double position[3] = {};
	const char *axes[] = {"x", "y", "z"};
	for (int axis = 0; axis < 3; ++axis) {
		lua_getfield(L, 3, axes[axis]);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
						   std::isfinite(lua_tonumber(L, -1)) &&
						   std::abs(lua_tonumber(L, -1)) <= 300000.0;
		if (valid)
			position[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return fail(L, "invalid spawn position");
	}
	if (!push_core_function(L, "native_village_store_resident"))
		return fail(L, "unknown resident");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return fail(L, "unknown resident");
	}
	const int resident = lua_gettop(L);
	if (!lua_istable(L, resident))
		return fail(L, "unknown resident");
	lua_getfield(L, resident, "spawned");
	const bool spawned = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	const bool active = resident_is_active(L, 4, key);
	if (spawned || active)
		return fail(L, "resident already spawned");
	if (!push_core_function(L, "native_village_store_set_resident_fields"))
		return fail(L, "could not save resident spawn intent");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	push_resident_fields(L, false);
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		if (!lua_isnone(L, -1))
			lua_pop(L, 1);
		return fail(L, "could not save resident spawn intent");
	}
	lua_pop(L, 1);
	if (push_core_function(L, "native_village_store_clear_resident_fields")) {
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "spawn_outcome");
		lua_rawseti(L, -2, 1);
		if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1))
			lua_pop(L, 1);
		else
			lua_pop(L, 1);
	}
	if (!push_core_function(L, "add_native_mob"))
		return fail(L, "spawn outcome uncertain: native mob insertion unavailable");
	push_position(L, position);
	lua_pushliteral(L, "freeminer_villagers:villager");
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, 1);
	lua_setfield(L, -2, "village_id");
	lua_pushvalue(L, 2);
	lua_setfield(L, -2, "resident_id");
	if (lua_pcall(L, 3, 2, 0) != 0) {
		std::string reason = "unknown error";
		if (lua_type(L, -1) == LUA_TSTRING)
			reason = lua_tostring(L, -1);
		lua_pop(L, 1);
		return fail(L, "spawn outcome uncertain: " + reason);
	}
	if (lua_toboolean(L, -2)) {
		lua_pop(L, 1);
		REJECTED_RESIDENT_SPAWNS.erase(key);
		return 1;
	}
	std::string spawn_failure = "unknown reason";
	if (lua_type(L, -1) == LUA_TSTRING)
		spawn_failure = lua_tostring(L, -1);
	lua_pop(L, 2);
	REJECTED_RESIDENT_SPAWNS.insert(key);
	if (!push_core_function(L, "native_village_store_set_resident_fields"))
		return fail(L, "spawn rejected; retry outcome could not be persisted");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	push_resident_fields(L, true);
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		if (!lua_isnone(L, -1))
			lua_pop(L, 1);
		return fail(L, "spawn rejected; retry outcome could not be persisted");
	}
	lua_pop(L, 1);
	return fail(L, "spawn rejected: " + spawn_failure);
}

int ModApiFmMob::l_native_village_resident_spawn_rejected(lua_State *L)
{
	if (!valid_id(L, 1) || !valid_id(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (lua_istable(L, 3)) {
		lua_getfield(L, 3, "spawn_outcome");
		const bool persisted_rejection =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == "rejected";
		lua_pop(L, 1);
		if (persisted_rejection) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, REJECTED_RESIDENT_SPAWNS.find(resident_key(L, 1, 2)) !=
							   REJECTED_RESIDENT_SPAWNS.end());
	return 1;
}

int ModApiFmMob::l_native_village_get_active_resident(lua_State *L)
{
	if (!lua_istable(L, 1) || !valid_id(L, 2) || !valid_id(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const std::string key = resident_key(L, 2, 3);
	lua_pushlstring(L, key.data(), key.size());
	lua_gettable(L, 1);
	return 1;
}

int ModApiFmMob::l_native_village_start_resident_travel(lua_State *L)
{
	luaL_checkstack(L, 16, "native resident travel start stack");
	if (!valid_id(L, 1) || !valid_id(L, 2) || !lua_istable(L, 5) || !lua_istable(L, 6)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid resident travel request");
		return 2;
	}
	const std::string key = resident_key(L, 1, 2);
	if (!resident_is_active(L, 5, key)) {
		lua_pushnil(L);
		lua_pushliteral(L, "resident is not active");
		return 2;
	}
	lua_pushlstring(L, key.data(), key.size());
	lua_gettable(L, 5);
	const int object = lua_gettop(L);
	lua_getfield(L, 6, "start_travel");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "resident travel adapter is unavailable");
		return 2;
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, object);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	const int base = lua_gettop(L) - 6;
	if (lua_pcall(L, 5, LUA_MULTRET, 0) != 0) {
		lua_pushnil(L);
		lua_insert(L, -2);
		return 2;
	}
	return lua_gettop(L) - base;
}

int ModApiFmMob::l_native_village_retry_resident_spawn(lua_State *L)
{
	luaL_checkstack(L, 24, "native resident spawn retry stack");
	if (!valid_id(L, 1) || !valid_id(L, 2) || !lua_istable(L, 3) || !lua_istable(L, 4))
		return fail(L, "invalid resident spawn retry");
	const std::string key = resident_key(L, 1, 2);
	if (!push_core_function(L, "native_village_store_resident"))
		return fail(L, "unknown resident");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return fail(L, "unknown resident");
	}
	const int resident = lua_gettop(L);
	if (!lua_istable(L, resident))
		return fail(L, "unknown resident");
	const bool active = resident_is_active(L, 4, key);
	if (active)
		return fail(L, "resident already active");
	lua_getfield(L, resident, "spawn_outcome");
	const bool persisted_rejection = lua_type(L, -1) == LUA_TSTRING &&
									 std::string_view(lua_tostring(L, -1)) == "rejected";
	lua_pop(L, 1);
	if (!persisted_rejection &&
			REJECTED_RESIDENT_SPAWNS.find(key) == REJECTED_RESIDENT_SPAWNS.end())
		return fail(L, "resident spawn is not confirmed rejected");
	if (!push_core_function(L, "native_village_store_set_resident_fields"))
		return fail(L, "could not persist rejected spawn retry");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	push_resident_fields(L, true);
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		if (!lua_isnone(L, -1))
			lua_pop(L, 1);
		return fail(L, "could not persist rejected spawn retry");
	}
	lua_pop(L, 1);
	REJECTED_RESIDENT_SPAWNS.erase(key);
	lua_pushcfunction(L, l_native_village_spawn_resident);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	if (lua_pcall(L, 4, 2, 0) != 0) {
		std::string reason = "unknown error";
		if (lua_type(L, -1) == LUA_TSTRING)
			reason = lua_tostring(L, -1);
		lua_pop(L, 1);
		return fail(L, "spawn outcome uncertain: " + reason);
	}
	return 2;
}
