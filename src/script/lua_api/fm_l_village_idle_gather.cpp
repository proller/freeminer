// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string_view>

namespace
{
bool readCoordinate(lua_State *L, int table, const char *field, lua_Number *value)
{
	lua_getfield(L, table, field);
	const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
	if (valid)
		*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid;
}

bool readPosition(lua_State *L, int table, lua_Number *x, lua_Number *y, lua_Number *z)
{
	table = table > 0 || table <= LUA_REGISTRYINDEX ? table : lua_gettop(L) + table + 1;
	return lua_istable(L, table) && readCoordinate(L, table, "x", x) &&
		   readCoordinate(L, table, "y", y) && readCoordinate(L, table, "z", z);
}

void pushError(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
}
} // namespace

int ModApiFmVillagePlanning::l_native_village_idle_gather_reserve_area(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TTABLE || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TTABLE || lua_type(L, 4) != LUA_TTABLE) {
		pushError(L, "invalid idle gather area request");
		return 2;
	}
	const int api = 1;
	const int village_id = 2;
	const int village = 3;
	const int work = 4;
	lua_Number work_x = 0;
	lua_Number work_y = 0;
	lua_Number work_z = 0;
	if (!readPosition(L, work, &work_x, &work_y, &work_z)) {
		pushError(L, "invalid idle gather position");
		return 2;
	}

	lua_getfield(L, village, "resource_areas");
	const int resource_areas = lua_gettop(L);
	if (!lua_isnil(L, resource_areas) && !lua_istable(L, resource_areas)) {
		pushError(L, "invalid resource areas");
		return 2;
	}
	const std::size_t area_count =
			lua_istable(L, resource_areas) ? lua_objlen(L, resource_areas) : 0;
	lua_getfield(L, api, "MAX_RESOURCE_AREAS");
	const lua_Number configured_limit = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 32;
	lua_pop(L, 1);
	const lua_Number area_limit = std::isfinite(configured_limit) && configured_limit >= 0
										  ? configured_limit
										  : 32;
	bool found_idle_area = false;
	for (std::size_t index = 1; index <= area_count; ++index) {
		lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "id");
			found_idle_area = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "idle_gather";
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (found_idle_area)
			break;
	}
	if (!found_idle_area && static_cast<lua_Number>(area_count) >= area_limit) {
		pushError(L, "resource area limit reached");
		return 2;
	}

	lua_Number min_x = work_x - 2;
	lua_Number min_y = work_y - 1;
	lua_Number min_z = work_z - 2;
	lua_Number max_x = work_x + 2;
	lua_Number max_y = work_y + 2;
	lua_Number max_z = work_z + 2;
	lua_getfield(L, village, "jobs");
	const int jobs = lua_gettop(L);
	if (lua_istable(L, jobs)) {
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int job = lua_gettop(L);
			lua_getfield(L, job, "kind");
			const bool gather = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "gather";
			lua_pop(L, 1);
			lua_getfield(L, job, "area_id");
			const bool idle_area = lua_type(L, -1) == LUA_TSTRING &&
								   std::string_view(lua_tostring(L, -1)) == "idle_gather";
			lua_pop(L, 1);
			if (gather && idle_area) {
				lua_getfield(L, job, "work_pos");
				lua_Number x = 0;
				lua_Number y = 0;
				lua_Number z = 0;
				if (readPosition(L, -1, &x, &y, &z)) {
					min_x = std::min(min_x, x - 2);
					min_y = std::min(min_y, y - 2);
					min_z = std::min(min_z, z - 2);
					max_x = std::max(max_x, x + 2);
					max_y = std::max(max_y, y + 2);
					max_z = std::max(max_z, z + 2);
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	if (max_x - min_x + 1 > 32 || max_y - min_y + 1 > 32 || max_z - min_z + 1 > 32) {
		pushError(L, "idle forage sites are too far apart");
		return 2;
	}

	lua_getfield(L, village, "setup_actor");
	const int setup_actor = lua_gettop(L);
	const bool actor_valid = lua_isstring(L, -1);
	lua_createtable(L, 0, 5);
	const int next_area = lua_gettop(L);
	lua_pushliteral(L, "idle_gather");
	lua_setfield(L, next_area, "id");
	lua_pushliteral(L, "wild_food");
	lua_setfield(L, next_area, "kind");
	if (actor_valid)
		lua_pushvalue(L, setup_actor);
	else
		lua_pushliteral(L, "");
	lua_setfield(L, next_area, "actor");
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, min_x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, min_y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, min_z);
	lua_setfield(L, -2, "z");
	lua_setfield(L, next_area, "min");
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, max_x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, max_y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, max_z);
	lua_setfield(L, -2, "z");
	lua_setfield(L, next_area, "max");
	lua_createtable(L, static_cast<int>(area_count + 1), 0);
	const int replacement = lua_gettop(L);
	std::size_t replacement_count = 0;
	for (std::size_t index = 1; index <= area_count; ++index) {
		lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
		bool keep = true;
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "id");
			keep = lua_type(L, -1) != LUA_TSTRING ||
				   std::string_view(lua_tostring(L, -1)) != "idle_gather";
			lua_pop(L, 1);
		}
		if (keep) {
			lua_getfield(L, api, "_copy");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, -2);
				lua_call(L, 1, 1);
				lua_remove(L, -2);
			} else {
				lua_pop(L, 1);
			}
			lua_rawseti(L, replacement, static_cast<lua_Integer>(++replacement_count));
		} else {
			lua_pop(L, 1);
		}
	}
	lua_pushvalue(L, next_area);
	lua_rawseti(L, replacement, static_cast<lua_Integer>(++replacement_count));
	if (static_cast<lua_Number>(replacement_count) > area_limit) {
		pushError(L, "resource area limit reached");
		return 2;
	}
	lua_getfield(L, api, "set_resource_areas");
	if (!lua_isfunction(L, -1)) {
		pushError(L, "could not register idle forage site");
		return 2;
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, replacement);
	lua_call(L, 2, 1);
	const bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stored) {
		pushError(L, "could not register idle forage site");
		return 2;
	}
	lua_pushvalue(L, next_area);
	return 1;
}
