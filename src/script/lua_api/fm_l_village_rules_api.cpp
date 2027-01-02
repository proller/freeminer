// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

namespace
{
enum class VillageRulesOperation : lua_Integer
{
	STANDING_CANDIDATES,
	STANDING,
	REACHABLE_CANDIDATE,
	REACHABLE_ORIGIN,
	REACHABLE_STANDING,
	VALIDATE_TEMPLATE_STEP,
	BED_STANDING,
	INSPECT_BED,
	FIND_WORKSITE,
	INSTALL_BED,
};

void copyCoreFunction(lua_State *L, int api, const char *api_name, const char *core_name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, core_name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		luaL_error(L, "native village rule API is unavailable: %s", core_name);
	lua_setfield(L, api, api_name);
}
} // namespace

int ModApiFmMob::l_native_village_rules_api_dispatch(lua_State *L)
{
	if (lua_gettop(L) < 9)
		lua_settop(L, 9);
	const int base = lua_gettop(L);
	const auto operation =
			static_cast<VillageRulesOperation>(lua_tointeger(L, lua_upvalueindex(1)));
	switch (operation) {
	case VillageRulesOperation::STANDING_CANDIDATES:
		lua_pushcfunction(L, l_native_village_standing_candidates);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 5);
		lua_pushboolean(L, false);
		lua_call(L, 6, LUA_MULTRET);
		return lua_gettop(L) - base;
	case VillageRulesOperation::STANDING:
		lua_pushcfunction(L, l_native_village_standing_candidates);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 3);
		lua_pushnil(L);
		lua_pushboolean(L, true);
		lua_call(L, 6, 2);
		if (!lua_istable(L, base + 1))
			return 2;
		lua_rawgeti(L, base + 1, 1);
		if (!lua_isnil(L, -1))
			return 1;
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "no safe standing position");
		return 2;
	case VillageRulesOperation::REACHABLE_CANDIDATE:
		lua_pushcfunction(L, l_native_village_reachable_candidate);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 1);
		lua_pushboolean(L, false);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 4);
		lua_call(L, 5, LUA_MULTRET);
		return lua_gettop(L) - base;
	case VillageRulesOperation::REACHABLE_ORIGIN:
		lua_pushcfunction(L, l_native_village_reachable_candidate);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushboolean(L, true);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 4);
		lua_call(L, 5, LUA_MULTRET);
		return lua_gettop(L) - base;
	case VillageRulesOperation::REACHABLE_STANDING:
		lua_pushcfunction(L, l_native_village_find_reachable_standing);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 5);
		lua_pushvalue(L, 6);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 7);
		lua_pushvalue(L, 8);
		lua_pushvalue(L, 9);
		lua_call(L, 9, LUA_MULTRET);
		return lua_gettop(L) - base;
	case VillageRulesOperation::VALIDATE_TEMPLATE_STEP:
		lua_pushcfunction(L, l_native_village_validate_template_step);
		for (int index = 1; index <= 5; ++index)
			lua_pushvalue(L, index);
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_call(L, 6, LUA_MULTRET);
		return lua_gettop(L) - base;
	case VillageRulesOperation::BED_STANDING:
		lua_pushcfunction(L, l_native_mob_bed_standing);
		lua_pushvalue(L, 1);
		if (lua_toboolean(L, 2))
			lua_pushvalue(L, 2);
		else
			lua_pushliteral(L, "");
		lua_pushvalue(L, 3);
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_call(L, 4, LUA_MULTRET);
		return lua_gettop(L) - base;
	case VillageRulesOperation::INSPECT_BED:
		lua_pushcfunction(L, l_native_village_inspect_bed);
		for (int index = 1; index <= 3; ++index)
			lua_pushvalue(L, index);
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_call(L, 4, LUA_MULTRET);
		return lua_gettop(L) - base;
	case VillageRulesOperation::FIND_WORKSITE:
		lua_pushcfunction(L, l_native_village_find_worksite);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		if (lua_toboolean(L, 3))
			lua_pushvalue(L, 3);
		else
			lua_pushliteral(L, "");
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_call(L, 4, LUA_MULTRET);
		return lua_gettop(L) - base;
	case VillageRulesOperation::INSTALL_BED:
		lua_pushcfunction(L, l_native_village_install_bed);
		for (int index = 1; index <= 3; ++index)
			lua_pushvalue(L, index);
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_call(L, 4, LUA_MULTRET);
		return lua_gettop(L) - base;
	}
	return 0;
}

int ModApiFmMob::l_native_village_register_rules_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	for (const auto &[api_name, core_name] : {
				 std::pair<const char *, const char *>{"is_shallow_standing_water",
						 "native_mob_shallow_standing_water"},
				 {"line_to_node_clear", "native_village_line_to_node_clear"},
				 {"near", "native_village_near"}, {"area_for", "native_village_area_for"},
				 {"in_approved_area", "native_village_in_approved_area"},
				 {"inside_village", "native_village_inside"},
				 {"object_intersects_box", "native_mob_object_intersects_box"},
				 {"place_village_node", "native_village_place_node"}})
		copyCoreFunction(L, 1, api_name, core_name);

	struct Method
	{
		const char *name;
		VillageRulesOperation operation;
	};
	static constexpr Method methods[] = {
			{"find_standing_candidates", VillageRulesOperation::STANDING_CANDIDATES},
			{"find_standing", VillageRulesOperation::STANDING},
			{"find_reachable_candidate", VillageRulesOperation::REACHABLE_CANDIDATE},
			{"find_reachable_origin", VillageRulesOperation::REACHABLE_ORIGIN},
			{"find_reachable_standing", VillageRulesOperation::REACHABLE_STANDING},
			{"validate_template_step", VillageRulesOperation::VALIDATE_TEMPLATE_STEP},
			{"get_bed_standing", VillageRulesOperation::BED_STANDING},
			{"inspect_bed", VillageRulesOperation::INSPECT_BED},
			{"find_worksite", VillageRulesOperation::FIND_WORKSITE},
			{"install_bed", VillageRulesOperation::INSTALL_BED},
	};
	for (const Method &method : methods) {
		lua_pushinteger(L, static_cast<lua_Integer>(method.operation));
		lua_pushvalue(L, 1);
		lua_pushcclosure(L, l_native_village_rules_api_dispatch, 2);
		lua_setfield(L, 1, method.name);
	}
	return 0;
}
