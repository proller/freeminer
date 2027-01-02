// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

namespace
{
void registerResidentCallback(lua_State *L, const char *name, lua_CFunction callback,
		int context_count, int *context)
{
	for (int i = 0; i < context_count; ++i)
		lua_pushvalue(L, context[i]);
	lua_pushcclosure(L, callback, context_count);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		throw LuaError(
				std::string("native villager callback API is unavailable: ") + name);
	lua_insert(L, -2);
	lua_call(L, 1, 0);
}

void callResidentHelper(
		lua_State *L, lua_CFunction helper, int argument_count, int upvalue_count)
{
	lua_pushcfunction(L, helper);
	for (int i = 1; i <= argument_count; ++i)
		lua_pushvalue(L, i);
	for (int i = 1; i <= upvalue_count; ++i)
		lua_pushvalue(L, lua_upvalueindex(i));
	lua_call(L, argument_count + upvalue_count, 0);
}
} // namespace

int ModApiFmMob::l_native_village_register_entity_callbacks(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Resident API.
	luaL_checktype(L, 2, LUA_TTABLE); // Travel references by object.
	if (!lua_isnil(L, 3) && !lua_isuserdata(L, 3))
		luaL_argerror(L, 3, "worker scheduler context expected");
	lua_newtable(L); // Active residents.
	lua_newtable(L); // Active workers.
	lua_newtable(L); // Worker references by object.

	int rightclick_context[] = {1};
	registerResidentCallback(L, "register_on_native_mob_rightclick",
			l_native_village_resident_rightclick_callback, 1, rightclick_context);
	int punch_context[] = {1};
	registerResidentCallback(L, "register_on_native_mob_punch",
			l_native_village_resident_punch_callback, 1, punch_context);
	int death_context[] = {1};
	registerResidentCallback(L, "register_on_native_mob_death",
			l_native_village_resident_death_callback, 1, death_context);
	int deactivate_context[] = {4, 5, 6, 2, 1, 3};
	registerResidentCallback(L, "register_on_native_mob_deactivate",
			l_native_village_resident_deactivate_callback, 6, deactivate_context);

	lua_pushvalue(L, 4);
	lua_pushcclosure(L, l_native_village_get_active_resident_callback, 1);
	lua_setfield(L, 1, "get_active_resident");
	lua_pushcfunction(L, l_native_village_resident_spawn_rejected);
	lua_setfield(L, 1, "resident_spawn_rejected");
	lua_pushvalue(L, 4);
	lua_pushcclosure(L, l_native_village_retry_resident_spawn_callback, 1);
	lua_setfield(L, 1, "retry_rejected_resident");
	lua_pushvalue(L, 4);
	lua_pushcclosure(L, l_native_village_spawn_resident_callback, 1);
	lua_setfield(L, 1, "spawn_resident");
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_start_resident_travel_callback, 2);
	lua_setfield(L, 1, "start_resident_travel");

	int activate_context[] = {1, 4, 5, 6, 3};
	for (int index : activate_context)
		lua_pushvalue(L, index);
	lua_pushcclosure(L, l_native_village_resident_activate_callback, 5);
	lua_pushvalue(L, 5); // Worker list.
	return 2;
}

int ModApiFmMob::l_native_village_resident_activate_callback(lua_State *L)
{
	callResidentHelper(L, l_native_village_activate_resident, 2, 5);
	return 0;
}

int ModApiFmMob::l_native_village_resident_deactivate_callback(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_deactivate_resident);
	lua_pushvalue(L, 1); // Object.
	lua_pushvalue(L, 2); // Species.
	lua_pushvalue(L, 5); // Native mob data.
	for (int i = 1; i <= 6; ++i)
		lua_pushvalue(L, lua_upvalueindex(i));
	lua_call(L, 9, 0);
	return 0;
}

int ModApiFmMob::l_native_village_resident_rightclick_callback(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_resident_rightclick);
	for (int i = 1; i <= 4; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 5, 1);
	return 1;
}

int ModApiFmMob::l_native_village_resident_punch_callback(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_resident_punch);
	for (int i = 1; i <= 8; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 9, 1);
	return 1;
}

int ModApiFmMob::l_native_village_resident_death_callback(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_resident_death);
	for (int i = 1; i <= 4; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 5, 0);
	return 0;
}

int ModApiFmMob::l_native_village_get_active_resident_callback(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_get_active_resident);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 3, 1);
	return 1;
}

int ModApiFmMob::l_native_village_retry_resident_spawn_callback(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_retry_resident_spawn);
	for (int i = 1; i <= 3; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 4, 2);
	return 2;
}

int ModApiFmMob::l_native_village_spawn_resident_callback(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_spawn_resident);
	for (int i = 1; i <= 3; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 4, 2);
	return 2;
}

int ModApiFmMob::l_native_village_start_resident_travel_callback(lua_State *L)
{
	lua_pushcfunction(L, l_native_village_start_resident_travel);
	for (int i = 1; i <= 4; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_call(L, 6, 2);
	return 2;
}
