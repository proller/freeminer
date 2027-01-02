// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

namespace
{
int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

void setTracked(lua_State *L, int tracked, int village, int job, int guid)
{
	tracked = absoluteIndex(L, tracked);
	village = absoluteIndex(L, village);
	job = absoluteIndex(L, job);
	guid = absoluteIndex(L, guid);
	lua_newtable(L);
	lua_pushvalue(L, village);
	lua_setfield(L, -2, "village");
	lua_pushvalue(L, job);
	lua_setfield(L, -2, "job");
	lua_pushvalue(L, guid);
	lua_pushvalue(L, -2);
	lua_settable(L, tracked);
	lua_pop(L, 1);
}

bool isTrackedOwned(lua_State *L, int tracked, int guid)
{
	tracked = absoluteIndex(L, tracked);
	guid = absoluteIndex(L, guid);
	if (lua_type(L, guid) != LUA_TSTRING)
		return false;
	const int base = lua_gettop(L);
	lua_pushvalue(L, guid);
	lua_gettable(L, tracked);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	const int entry = lua_gettop(L);
	lua_getfield(L, entry, "village");
	const int village = lua_gettop(L);
	lua_getfield(L, entry, "job");
	const int job = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_harvest_drop_owned");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, village);
	lua_pushvalue(L, job);
	lua_pushvalue(L, guid);
	lua_call(L, 3, 1);
	const bool owned = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	if (!owned) {
		lua_pushvalue(L, guid);
		lua_pushnil(L);
		lua_settable(L, tracked);
	}
	return owned;
}

void pushObjectGuid(lua_State *L, int object)
{
	object = absoluteIndex(L, object);
	if (!lua_istable(L, object) && !lua_isuserdata(L, object)) {
		lua_pushnil(L);
		return;
	}
	lua_getfield(L, object, "get_guid");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return;
	}
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
}
} // namespace

int ModApiFmMob::l_native_village_register_harvest_drop_guard(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (!lua_istable(L, 2) && !lua_isuserdata(L, 2))
		return luaL_argerror(L, 2, "mod storage expected");
	luaL_checkstack(L, 16, "harvest drop guard setup stack");
	lua_newtable(L);
	const int tracked = lua_gettop(L);

	lua_getfield(L, 2, "to_table");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 2);
		lua_call(L, 1, 1);
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "fields");
			if (lua_istable(L, -1)) {
				lua_getglobal(L, "core");
				lua_getfield(L, -1, "native_village_collect_harvest_drops");
				lua_remove(L, -2);
				if (!lua_isfunction(L, -1))
					return luaL_error(L, "native harvest-drop scan API is unavailable");
				const int fields = lua_gettop(L) - 1;
				lua_pushvalue(L, fields);
				lua_pushcfunction(L, l_native_harvest_drop_load_jobs);
				lua_call(L, 2, 1);
				if (lua_istable(L, -1)) {
					const int entries = lua_gettop(L);
					for (std::size_t index = 1, count = lua_objlen(L, entries);
							index <= count; ++index) {
						lua_rawgeti(L, entries, static_cast<lua_Integer>(index));
						if (lua_istable(L, -1)) {
							const int entry = lua_gettop(L);
							lua_getfield(L, entry, "village");
							lua_getfield(L, entry, "job");
							lua_getfield(L, entry, "guid");
							if (lua_type(L, -3) == LUA_TSTRING &&
									(lua_type(L, -2) == LUA_TSTRING ||
											lua_type(L, -2) == LUA_TNUMBER) &&
									lua_type(L, -1) == LUA_TSTRING &&
									lua_objlen(L, -1) > 0)
								setTracked(L, tracked, -3, -2, -1);
							lua_pop(L, 3);
						}
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
				} else {
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	} else
		lua_pop(L, 1);

	lua_pushvalue(L, tracked);
	lua_pushcclosure(L, l_native_harvest_drop_track, 1);
	lua_setfield(L, 1, "_track_harvest_drop");
	lua_pushvalue(L, tracked);
	lua_pushcclosure(L, l_native_harvest_drop_untrack, 1);
	lua_setfield(L, 1, "_untrack_harvest_drop");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_on_mods_loaded");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, tracked);
		lua_pushcclosure(L, l_native_harvest_drop_install_merge_hook, 1);
		lua_call(L, 1, 0);
	} else {
		lua_pop(L, 1);
	}
	return 0;
}

int ModApiFmMob::l_native_harvest_drop_load_jobs(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_fields");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_newtable(L);
	lua_pushliteral(L, "jobs");
	lua_rawseti(L, -2, 1);
	lua_call(L, 2, 1);
	return 1;
}

int ModApiFmMob::l_native_harvest_drop_track(lua_State *L)
{
	if (lua_type(L, 1) == LUA_TSTRING && lua_objlen(L, 1) > 0 &&
			lua_objlen(L, 1) <= 128 && lua_type(L, 2) == LUA_TSTRING &&
			(lua_type(L, 3) == LUA_TSTRING || lua_type(L, 3) == LUA_TNUMBER))
		setTracked(L, lua_upvalueindex(1), 2, 3, 1);
	return 0;
}

int ModApiFmMob::l_native_harvest_drop_untrack(lua_State *L)
{
	if (lua_type(L, 1) == LUA_TSTRING) {
		lua_pushvalue(L, 1);
		lua_pushnil(L);
		lua_settable(L, lua_upvalueindex(1));
	}
	return 0;
}

int ModApiFmMob::l_native_harvest_drop_install_merge_hook(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_entities");
	lua_remove(L, -2);
	if (!lua_istable(L, -1))
		return 0;
	lua_getfield(L, -1, "__builtin:item");
	if (!lua_istable(L, -1))
		return 0;
	const int item = lua_gettop(L);
	lua_getfield(L, item, "try_merge_with");
	if (!lua_isfunction(L, -1))
		return 0;
	lua_pushvalue(L, -1);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushcclosure(L, l_native_harvest_drop_merge, 2);
	lua_setfield(L, item, "try_merge_with");
	return 0;
}

int ModApiFmMob::l_native_harvest_drop_merge(lua_State *L)
{
	luaL_checkstack(L, 20, "harvest drop merge guard stack");
	lua_getfield(L, 1, "object");
	const int own_object = lua_gettop(L);
	pushObjectGuid(L, own_object);
	const int own_guid = lua_gettop(L);
	if (isTrackedOwned(L, lua_upvalueindex(2), own_guid)) {
		lua_pushboolean(L, false);
		return 1;
	}
	pushObjectGuid(L, 3);
	const int other_guid = lua_gettop(L);
	if (isTrackedOwned(L, lua_upvalueindex(2), other_guid)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_pushvalue(L, lua_upvalueindex(1));
	for (int index = 1; index <= 4; ++index)
		lua_pushvalue(L, index);
	lua_call(L, 4, LUA_MULTRET);
	return lua_gettop(L) - base;
}
