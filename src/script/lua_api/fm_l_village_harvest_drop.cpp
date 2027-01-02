// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace
{
constexpr lua_Integer FM_HARVEST_DROP_SCAN_LIMIT = 4096;

bool fieldEqualsString(lua_State *L, int table, const char *name, const char *expected)
{
	lua_getfield(L, table, name);
	const bool matches = lua_type(L, -1) == LUA_TSTRING &&
						 std::strcmp(lua_tostring(L, -1), expected) == 0;
	lua_pop(L, 1);
	return matches;
}

bool fieldEqualsValue(lua_State *L, int table, const char *name, int value_index)
{
	lua_getfield(L, table, name);
	const bool matches = lua_rawequal(L, -1, value_index);
	lua_pop(L, 1);
	return matches;
}
} // namespace

int ModApiFmMob::l_native_village_harvest_drop_owned(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool has_job_id =
			!lua_isnoneornil(L, 3) &&
			(lua_type(L, 3) == LUA_TSTRING || lua_type(L, 3) == LUA_TNUMBER);
	const lua_Integer count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, 1)), FM_HARVEST_DROP_SCAN_LIMIT);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 1, index);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = lua_gettop(L);
		const bool owned = fieldEqualsString(L, job, "kind", "gather") &&
						   fieldEqualsString(L, job, "harvest_phase", "harvested") &&
						   fieldEqualsValue(L, job, "source_guid", 2) &&
						   (!has_job_id || fieldEqualsValue(L, job, "id", 3));
		lua_pop(L, 1);
		if (owned) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_village_collect_harvest_drops(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_isfunction(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	lua_newtable(L);
	const int result = lua_gettop(L);
	int result_index = 1;
	lua_pushnil(L);
	while (lua_next(L, 1) != 0) {
		const int key_index = lua_gettop(L) - 1;
		if (lua_type(L, key_index) == LUA_TSTRING) {
			std::size_t key_length = 0;
			const char *key = lua_tolstring(L, key_index, &key_length);
			const std::string prefix("village:");
			if (key_length > prefix.size() &&
					std::string(key, prefix.size()) == prefix) {
				const std::string village(key + prefix.size(),
						key_length - prefix.size());
				lua_pushvalue(L, 2);
				lua_pushlstring(L, village.data(), village.size());
				if (lua_pcall(L, 1, 1, 0) == 0 && lua_istable(L, -1)) {
					lua_getfield(L, -1, "jobs");
					if (lua_istable(L, -1)) {
						const lua_Integer count = std::min<lua_Integer>(
								static_cast<lua_Integer>(lua_objlen(L, -1)), 4096);
						for (lua_Integer index = 1; index <= count; ++index) {
							lua_rawgeti(L, -1, index);
							if (lua_istable(L, -1)) {
								const int job = lua_gettop(L);
								lua_getfield(L, job, "kind");
								const bool gather = lua_type(L, -1) == LUA_TSTRING &&
										std::strcmp(lua_tostring(L, -1), "gather") == 0;
								lua_pop(L, 1);
								lua_getfield(L, job, "harvest_phase");
								const bool harvested = lua_type(L, -1) == LUA_TSTRING &&
										std::strcmp(lua_tostring(L, -1), "harvested") == 0;
								lua_pop(L, 1);
								lua_getfield(L, job, "source_guid");
								const bool has_guid = lua_type(L, -1) == LUA_TSTRING;
								std::size_t guid_length = 0;
								const char *guid = has_guid
										? lua_tolstring(L, -1, &guid_length)
										: nullptr;
								const bool valid_guid = has_guid && guid_length > 0 &&
										guid_length <= 128;
								lua_getfield(L, job, "id");
								if (gather && harvested && valid_guid &&
										(lua_type(L, -1) == LUA_TSTRING ||
												lua_type(L, -1) == LUA_TNUMBER)) {
									lua_newtable(L);
									const int entry = lua_gettop(L);
									lua_pushlstring(L, village.data(), village.size());
									lua_setfield(L, entry, "village");
									lua_pushvalue(L, -2);
									lua_setfield(L, entry, "job");
									lua_pushlstring(L, guid, guid_length);
									lua_setfield(L, entry, "guid");
									lua_rawseti(L, result, result_index++);
								}
								lua_pop(L, 1);
							}
							lua_pop(L, 1);
						}
					}
					lua_pop(L, 1);
				}
			}
		}
		lua_settop(L, key_index);
	}
	lua_pushvalue(L, result);
	return 1;
}
