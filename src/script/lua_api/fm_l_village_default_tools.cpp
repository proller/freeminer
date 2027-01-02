// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <string>
#include <utility>

namespace
{
using namespace FmVillageLua;

using Counts = std::initializer_list<std::pair<const char *, double>>;

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

int forwardCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments)
{
	const int base = lua_gettop(L);
	if (!tryCallCore(L, name, arguments, LUA_MULTRET)) {
		lua_pushnil(L);
		return 1;
	}
	return lua_gettop(L) - base;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

void pushCounts(lua_State *L, Counts counts)
{
	lua_createtable(L, 0, static_cast<int>(counts.size()));
	for (const auto &entry : counts)
		setNumberField(L, -1, entry.first, entry.second);
}

void pushRestockRecipes(lua_State *L)
{
	lua_createtable(L, 0, 0);
	const int recipes = absoluteIndex(L, -1);
	auto setOne = [&](const char *item, Counts counts) {
		pushCounts(L, counts);
		lua_setfield(L, recipes, item);
	};
	auto setList = [&](const char *item, std::initializer_list<Counts> list) {
		lua_createtable(L, static_cast<int>(list.size()), 0);
		const int arr = absoluteIndex(L, -1);
		int index = 1;
		for (const Counts &counts : list) {
			pushCounts(L, counts);
			lua_rawseti(L, arr, index++);
		}
		lua_setfield(L, recipes, item);
	};
	setOne("wool:white", {{"farming:cotton", 4}});
	setOne("default:axe_wood", {{"default:wood", 3}, {"default:stick", 2}});
	setList("farming:hoe_wood",
			{{{"default:wood", 2}, {"default:stick", 2}},
					{{"default:junglewood", 2}, {"default:stick", 2}},
					{{"default:pine_wood", 2}, {"default:stick", 2}},
					{{"default:acacia_wood", 2}, {"default:stick", 2}},
					{{"default:aspen_wood", 2}, {"default:stick", 2}}});
	setList("doors:door_wood",
			{{{"default:wood", 6}}, {{"default:junglewood", 6}},
					{{"default:pine_wood", 6}}, {{"default:acacia_wood", 6}},
					{{"default:aspen_wood", 6}}});
	setList("default:stick",
			{{{"default:wood", 1}}, {{"default:junglewood", 1}},
					{{"default:pine_wood", 1}}, {{"default:acacia_wood", 1}},
					{{"default:aspen_wood", 1}}});
	setOne("default:torch", {{"default:coal_lump", 1}, {"default:stick", 1}});
	setOne("stairs:stair_cobble", {{"default:cobble", 6}});
	setOne("default:bronze_ingot",
			{{"default:copper_ingot", 8}, {"default:tin_ingot", 1}});
	setOne("default:steel_ingot", {{"default:iron_lump", 1}});
	setOne("default:copper_ingot", {{"default:copper_lump", 1}});
	setOne("default:tin_ingot", {{"default:tin_lump", 1}});
	setOne("default:gold_ingot", {{"default:gold_lump", 1}});
}

void pushFurnaceOutputs(lua_State *L)
{
	lua_createtable(L, 0, 4);
	const int outputs = absoluteIndex(L, -1);
	for (const char *name : {"default:steel_ingot", "default:copper_ingot",
				 "default:tin_ingot", "default:gold_ingot"}) {
		lua_pushboolean(L, 1);
		lua_setfield(L, outputs, name);
	}
}

void pushHoeTiers(lua_State *L)
{
	lua_createtable(L, 3, 0);
	const int tiers = absoluteIndex(L, -1);
	const char *names[3] = {"farming:hoe_wood", "farming:hoe_stone", "farming:hoe_steel"};
	int index = 1;
	for (const char *name : names) {
		lua_pushstring(L, name);
		lua_rawseti(L, tiers, index++);
	}
}

void pushHoeTierByName(lua_State *L)
{
	lua_createtable(L, 0, 3);
	const int map = absoluteIndex(L, -1);
	const char *names[3] = {"farming:hoe_wood", "farming:hoe_stone", "farming:hoe_steel"};
	int index = 1;
	for (const char *name : names)
		setNumberField(L, map, name, index++);
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn,
		std::initializer_list<int> upvalues)
{
	for (int value : upvalues)
		lua_pushvalue(L, value);
	lua_pushcclosure(L, fn, static_cast<int>(upvalues.size()));
	lua_setfield(L, api, name);
}

int isFarmingHoe(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	if (!hasCoreFunction(L, "native_mob_is_farming_hoe")) {
		lua_pushboolean(L, 0);
		return 1;
	}
	callCoreResults(L, "native_mob_is_farming_hoe", {1}, 1);
	const bool exact_true = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
	lua_pushboolean(L, exact_true ? 1 : 0);
	return 1;
}

int bestStockpileHoe(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int tier_by_name = lua_upvalueindex(2);
	const int tier_count = lua_upvalueindex(3);
	const int village_id = 1;
	const int actor = 2;
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 1);
	const int stock = absoluteIndex(L, -1);
	if (!lua_toboolean(L, stock)) {
		lua_pushnil(L);
		return 1;
	}
	callApiResults(L, api, "get_stockpile_slot_locks", {village_id, actor}, 1);
	const int locks = absoluteIndex(L, -1);
	if (!lua_toboolean(L, locks)) {
		lua_pushnil(L);
		return 1;
	}
	callCoreResults(L, "native_mob_best_stockpile_hoe",
			{stock, locks, tier_by_name, tier_count}, 1);
	return 1;
}

int nextHoeUpgrade(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int hoe_tiers = lua_upvalueindex(2);
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	return forwardCoreResults(L, "native_mob_next_hoe_upgrade", {api, 1, hoe_tiers});
}

int swordRank(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	if (lua_toboolean(L, 1))
		lua_pushvalue(L, 1);
	else
		lua_pushliteral(L, "");
	const int value = absoluteIndex(L, -1);
	return forwardCoreResults(L, "native_mob_sword_rank", {value});
}

int nextSwordUpgrade(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	return forwardCoreResults(L, "native_mob_next_sword_upgrade", {api, 1});
}

int bestStockpileSword(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int village_id = 1;
	const int actor = 2;
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 1);
	const int stock = absoluteIndex(L, -1);
	if (!lua_toboolean(L, stock)) {
		lua_pushnil(L);
		return 1;
	}
	callApiResults(L, api, "get_stockpile_slot_locks", {village_id, actor}, 1);
	const int locks = absoluteIndex(L, -1);
	if (!lua_toboolean(L, locks)) {
		lua_pushnil(L);
		return 1;
	}
	return forwardCoreResults(L, "native_mob_best_stockpile_sword", {stock, locks});
}

int planGuardWeapon(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	return forwardCoreResults(L, "native_mob_plan_guard_weapon", {api, 1});
}

int connectLumberChain(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	return forwardCoreResults(L, "native_mob_connect_lumber_chain", {api, 1, 2, 3, 4, 5});
}

int ensureLumberTool(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int trunks = lua_upvalueindex(2);
	const int village = 1;
	const int gather = 2;
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	lua_getfield(L, village, "id");
	const int village_id = absoluteIndex(L, -1);
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absoluteIndex(L, -1);
	lua_getfield(L, gather, "expected");
	if (lua_toboolean(L, -1) && lua_istable(L, -1))
		lua_getfield(L, -1, "name");
	else
		lua_pushnil(L);
	const int tree = absoluteIndex(L, -1);
	bool have_sapling = false;
	if (lua_toboolean(L, tree)) {
		lua_pushvalue(L, tree);
		lua_gettable(L, trunks);
		have_sapling = lua_toboolean(L, -1) != 0;
	} else {
		lua_pushnil(L);
	}
	if (!have_sapling || truthyField(L, gather, "harvest_phase"))
		return 0;
	lua_getfield(L, village, "residents");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int residents = absoluteIndex(L, -1);
	callCoreResults(
			L, "native_mob_lumber_worker_scan", {api, village_id, gather, residents}, 1);
	const int scan = absoluteIndex(L, -1);
	if (!lua_toboolean(L, scan))
		return 0;
	if (truthyField(L, scan, "gather_in_progress")) {
		lua_getfield(L, gather, "id");
		return 1;
	}
	lua_getfield(L, village, "jobs");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int jobs = absoluteIndex(L, -1);
	callCoreResults(
			L, "native_mob_lumber_job_selection", {api, village_id, actor, jobs}, 1);
	const int selected = absoluteIndex(L, -1);
	if (!lua_toboolean(L, selected))
		return 0;
	callCoreResults(
			L, "native_mob_lumber_continue", {api, village, gather, scan, selected}, 1);
	return 1;
}

} // namespace

int ModApiFmMob::l_native_village_register_default_tools_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (lua_gettop(L) < 4)
		lua_settop(L, 4);
	const int api = 1;
	const int trunks = 2;
	const int trees_for_planks = 3;
	pushRestockRecipes(L);
	const int restock = absoluteIndex(L, -1);
	pushFurnaceOutputs(L);
	const int furnace = absoluteIndex(L, -1);
	if (hasCoreFunction(L, "native_mob_register_tool_recipe_api")) {
		callCoreResults(L, "native_mob_register_tool_recipe_api",
				{api, trees_for_planks, restock, furnace}, 0);
	}
	pushHoeTierByName(L);
	const int hoes_by_name = absoluteIndex(L, -1);
	pushHoeTiers(L);
	const int hoe_tiers = absoluteIndex(L, -1);
	lua_pushnumber(L, 3);
	const int hoe_count = absoluteIndex(L, -1);

	setClosureField(L, api, "is_farming_hoe", isFarmingHoe, {});
	setClosureField(L, api, "best_stockpile_hoe", bestStockpileHoe,
			{api, hoes_by_name, hoe_count});
	setClosureField(L, api, "next_hoe_upgrade", nextHoeUpgrade, {api, hoe_tiers});
	lua_pushcfunction(L, swordRank);
	lua_setfield(L, api, "sword_rank");
	setClosureField(L, api, "next_sword_upgrade", nextSwordUpgrade, {api});
	setClosureField(L, api, "best_stockpile_sword", bestStockpileSword, {api});
	setClosureField(L, api, "plan_guard_weapon", planGuardWeapon, {api});

	lua_createtable(L, 0, 4);
	const int result = absoluteIndex(L, -1);
	lua_pushvalue(L, api);
	lua_pushcclosure(L, connectLumberChain, 1);
	lua_setfield(L, result, "connect_lumber_chain");
	lua_pushvalue(L, api);
	lua_pushvalue(L, trunks);
	lua_pushcclosure(L, ensureLumberTool, 2);
	lua_setfield(L, result, "ensure_lumber_tool");
	lua_pushvalue(L, furnace);
	lua_setfield(L, result, "furnace_outputs");
	lua_getfield(L, api, "tool_recipe_options");
	lua_setfield(L, result, "recipes_for_output");
	lua_pushvalue(L, result);
	return 1;
}
