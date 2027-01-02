// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <string>
#include <string_view>

namespace
{
bool shortageIsUnmetTrunk(lua_State *L, int entry, int trunks, int unmet_stock)
{
	lua_getfield(L, entry, "name");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		return false;
	}
	std::size_t length = 0;
	const char *name_data = lua_tolstring(L, -1, &length);
	const std::string name(name_data, length);
	lua_getfield(L, trunks, name.c_str());
	const bool is_trunk = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_pop(L, 1);
	if (!is_trunk)
		return false;

	lua_getfield(L, entry, "pending_transfers");
	const bool settled = lua_isnil(L, -1) ||
						 (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) ||
						 (lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 0);
	lua_pop(L, 1);
	if (!settled)
		return false;

	lua_pushvalue(L, unmet_stock);
	lua_pushvalue(L, entry);
	lua_call(L, 1, 1);
	const bool unmet = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
	lua_pop(L, 1);
	return unmet;
}

bool shortageIsUnmetItem(
		lua_State *L, int entry, const std::string &name, int unmet_stock)
{
	lua_getfield(L, entry, "name");
	const bool matches =
			lua_type(L, -1) == LUA_TSTRING && std::string(lua_tostring(L, -1)) == name;
	lua_pop(L, 1);
	if (!matches)
		return false;
	lua_getfield(L, entry, "pending_transfers");
	const bool settled = lua_isnil(L, -1) ||
						 (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) ||
						 (lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 0);
	lua_pop(L, 1);
	if (!settled)
		return false;
	lua_pushvalue(L, unmet_stock);
	lua_pushvalue(L, entry);
	lua_call(L, 1, 1);
	const bool unmet = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
	lua_pop(L, 1);
	return unmet;
}
} // namespace

int ModApiFmMob::l_native_mob_lumber_demand_context(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || lua_type(L, 6) != LUA_TFUNCTION) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checkstack(L, 16, "lumber demand context stack");
	const int village = 1;
	const int shortages = 2;
	const int bills = 3;
	const int trunks = 4;
	const int trees_for_planks = 5;
	const int unmet_stock = 6;
	lua_newtable(L);
	const int context = lua_gettop(L);
	lua_newtable(L);
	const int needed = lua_gettop(L);
	for (std::size_t index = 1, count = lua_objlen(L, shortages); index <= count;
			++index) {
		lua_rawgeti(L, shortages, static_cast<lua_Integer>(index));
		if (lua_istable(L, -1) && shortageIsUnmetTrunk(L, -1, trunks, unmet_stock)) {
			lua_getfield(L, -1, "name");
			lua_pushboolean(L, true);
			lua_settable(L, needed);
		}
		lua_pop(L, 1);
	}

	lua_getfield(L, village, "resource_areas");
	bool has_wood_area = false;
	if (lua_istable(L, -1)) {
		const int areas = lua_gettop(L);
		for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count;
				++index) {
			lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "kind");
				has_wood_area = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "wood";
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
			if (has_wood_area)
				break;
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, village, "building_wood");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "default:wood");
	}
	const int plank = lua_gettop(L);
	lua_pushvalue(L, plank);
	lua_gettable(L, trees_for_planks);
	const int tree = lua_gettop(L);
	bool lumber_needed = false;
	if (lua_type(L, tree) == LUA_TSTRING) {
		lua_pushvalue(L, tree);
		lua_gettable(L, needed);
		lumber_needed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	for (std::size_t index = 1; !lumber_needed && index <= lua_objlen(L, bills);
			++index) {
		lua_rawgeti(L, bills, static_cast<lua_Integer>(index));
		if (lua_istable(L, -1)) {
			lua_pushvalue(L, plank);
			lua_gettable(L, -2);
			lumber_needed = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	for (std::size_t index = 1; !lumber_needed && index <= lua_objlen(L, shortages);
			++index) {
		lua_rawgeti(L, shortages, static_cast<lua_Integer>(index));
		if (lua_istable(L, -1))
			lumber_needed =
					shortageIsUnmetItem(L, -1, lua_tostring(L, plank), unmet_stock);
		lua_pop(L, 1);
	}

	lua_newtable(L);
	const int survey_needed = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, needed)) {
		lua_pushvalue(L, -2);
		lua_pushvalue(L, -2);
		lua_settable(L, survey_needed);
		lua_pop(L, 1);
	}
	if (lumber_needed && lua_type(L, tree) == LUA_TSTRING) {
		lua_pushvalue(L, tree);
		lua_pushboolean(L, true);
		lua_settable(L, survey_needed);
	}
	lua_pushboolean(L, has_wood_area);
	lua_setfield(L, context, "has_wood_area");
	lua_pushboolean(L, lumber_needed);
	lua_setfield(L, context, "lumber_needed");
	lua_pushvalue(L, plank);
	lua_setfield(L, context, "plank");
	if (lua_type(L, tree) == LUA_TSTRING)
		lua_pushvalue(L, tree);
	else
		lua_pushnil(L);
	lua_setfield(L, context, "tree");
	lua_pushvalue(L, needed);
	lua_setfield(L, context, "needed");
	lua_pushvalue(L, survey_needed);
	lua_setfield(L, context, "survey_needed");
	lua_pushvalue(L, context);
	return 1;
}
