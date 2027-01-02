// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "itemgroup.h"

namespace
{
bool registeredItem(lua_State *L, int registered_items, const std::string &name)
{
	lua_getfield(L, registered_items, name.c_str());
	const bool exists = !lua_isnil(L, -1);
	lua_pop(L, 1);
	return exists;
}

bool hasItemGroup(lua_State *L, const std::string &name, const std::string &group)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_item_group");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushlstring(L, name.data(), name.size());
	lua_pushlstring(L, group.data(), group.size());
	lua_call(L, 2, 1);
	const bool matches = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
	lua_pop(L, 1);
	return matches;
}

bool hasProcessingRecipe(lua_State *L, int api, int inputs, const std::string &output)
{
	lua_getfield(L, api, "find_processing_recipe");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, inputs);
	lua_pushlstring(L, output.data(), output.size());
	lua_pushinteger(L, 1);
	lua_call(L, 3, 1);
	const bool exists = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return exists;
}

bool hasReplacements(lua_State *L, int recipe)
{
	lua_getfield(L, recipe, "replacements");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int replacements = lua_gettop(L);
	lua_pushnil(L);
	const bool nonempty = lua_next(L, replacements) != 0;
	if (nonempty)
		lua_pop(L, 2);
	lua_pop(L, 1);
	return nonempty;
}

bool groupCandidate(lua_State *L, int registered_items, const std::string &group,
		const std::string &building_wood, std::string *matched)
{
	std::vector<std::string> candidates;
	if (group == "stick") {
		candidates = {"default:stick"};
	} else if (group == "stone") {
		candidates = {"default:cobble", "default:stone", "default:stonebrick"};
	} else if (group == "wood") {
		candidates = {building_wood, "default:wood", "default:junglewood",
				"default:pine_wood", "default:acacia_wood", "default:aspen_wood"};
	} else {
		return false;
	}
	for (const std::string &candidate : candidates) {
		if (registeredItem(L, registered_items, candidate) &&
				hasItemGroup(L, candidate, group)) {
			*matched = candidate;
			return true;
		}
	}
	return false;
}

void pushSingleInputRecipe(lua_State *L, const std::string &input)
{
	lua_createtable(L, 1, 0);
	lua_createtable(L, 0, 1);
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, input.c_str());
	lua_rawseti(L, -2, 1);
}
} // namespace

int ModApiFmMob::l_native_mob_register_tool_recipe_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushcclosure(L, l_native_mob_tool_recipe_options, 3);
	lua_setfield(L, 1, "tool_recipe_options");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 4);
	lua_pushcclosure(L, l_native_mob_tool_ingredient_source, 2);
	lua_setfield(L, 1, "can_source_tool_ingredient");
	return 0;
}

int ModApiFmMob::l_native_mob_tool_ingredient_source(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string name = lua_tostring(L, 1);
	for (const char *common : {"default:wood", "default:junglewood", "default:pine_wood",
				 "default:acacia_wood", "default:aspen_wood", "default:stick",
				 "default:cobble", "default:stone"}) {
		if (name == common) {
			lua_pushboolean(L, true);
			return 1;
		}
	}

	lua_getfield(L, lua_upvalueindex(1), "gallery_ore_drops");
	if (lua_istable(L, -1)) {
		const int drops = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, drops)) {
			const bool matches = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 1);
			lua_pop(L, 1);
			if (matches) {
				lua_pop(L, 1);
				lua_pushboolean(L, true);
				return 1;
			}
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, lua_upvalueindex(2), name.c_str());
	const bool furnace_output = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (furnace_output) {
		if (lua_isnil(L, 2)) {
			lua_pushboolean(L, false);
			return 1;
		}
		lua_getfield(L, lua_upvalueindex(1), "get_default_furnace");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushvalue(L, 2);
		lua_call(L, 1, 1);
		const bool has_furnace = !lua_isnil(L, -1);
		lua_pop(L, 1);
		const std::size_t suffix = name.rfind("_ingot");
		if (!has_furnace || suffix == std::string::npos || suffix + 6 != name.size()) {
			lua_pushboolean(L, false);
			return 1;
		}
		const std::string lump = name.substr(0, suffix) + "_lump";
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_items");
		lua_remove(L, -2);
		const int registered_items = lua_gettop(L);
		const bool exists = registeredItem(L, registered_items, lump);
		lua_pop(L, 1);
		lua_pushboolean(L, exists);
		return 1;
	}

	const int base = lua_gettop(L);
	int village = 3;
	if (!lua_istable(L, village)) {
		village = 0;
		if (!lua_isnil(L, 2)) {
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_village_store_fields");
			lua_remove(L, -2);
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, 2);
				lua_createtable(L, 1, 0);
				lua_pushliteral(L, "building_wood");
				lua_rawseti(L, -2, 1);
				lua_call(L, 2, 1);
				if (lua_istable(L, -1))
					village = lua_gettop(L);
				else
					lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		}
		if (!village) {
			lua_getfield(L, lua_upvalueindex(1), "_load");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, 2);
				lua_call(L, 1, 1);
				if (lua_istable(L, -1))
					village = lua_gettop(L);
				else
					lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		}
		if (!village) {
			lua_newtable(L);
			village = lua_gettop(L);
		}
	}
	lua_getfield(L, lua_upvalueindex(1), "tool_recipe_options");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, village);
	lua_call(L, 2, 1);
	const bool sourceable = !lua_isnil(L, -1) && lua_toboolean(L, -1);
	lua_settop(L, base);
	lua_pushboolean(L, sourceable);
	return 1;
}

int ModApiFmMob::l_native_mob_tool_recipe_options(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	const std::string output = lua_tostring(L, 1);
	const int village = lua_istable(L, 2) ? 2 : 0;
	const int api = lua_upvalueindex(1);
	const int trees_for_planks = lua_upvalueindex(2);
	const int restock_recipes = lua_upvalueindex(3);

	if (output == "beds:bed_bottom") {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_items");
		lua_remove(L, -2);
		const int registered_items = lua_gettop(L);
		if (registeredItem(L, registered_items, "wool:white")) {
			std::string wood = "default:wood";
			if (village) {
				lua_getfield(L, village, "building_wood");
				if (lua_type(L, -1) == LUA_TSTRING)
					wood = lua_tostring(L, -1);
				lua_pop(L, 1);
			}
			lua_createtable(L, 1, 0);
			lua_createtable(L, 0, 2);
			lua_pushinteger(L, 3);
			lua_setfield(L, -2, "wool:white");
			lua_pushinteger(L, 3);
			lua_setfield(L, -2, wood.c_str());
			lua_rawseti(L, -2, 1);
			return 1;
		}
		lua_pop(L, 1);
	}

	lua_getfield(L, restock_recipes, output.c_str());
	if (lua_istable(L, -1))
		return 1;
	lua_pop(L, 1);

	lua_getfield(L, trees_for_planks, output.c_str());
	if (lua_type(L, -1) == LUA_TSTRING) {
		const std::string tree = lua_tostring(L, -1);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_items");
		lua_remove(L, -2);
		const int registered_items = lua_gettop(L);
		const int tree_value = lua_gettop(L) - 1;
		if (registeredItem(L, registered_items, tree) &&
				hasProcessingRecipe(L, api, tree_value, output)) {
			lua_pop(L, 2); // registered items and tree
			pushSingleInputRecipe(L, tree);
			return 1;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_getfield(L, -2, "get_all_craft_recipes");
	lua_remove(L, -3);
	const int registered_items = lua_gettop(L) - 1;
	const int get_recipes = lua_gettop(L);
	if (!registeredItem(L, registered_items, output) || !lua_isfunction(L, get_recipes)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, output.data(), output.size());
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1) || lua_objlen(L, -1) > 64) {
		lua_pushnil(L);
		return 1;
	}
	const int recipes = lua_gettop(L);
	std::string building_wood = "default:wood";
	if (village) {
		lua_getfield(L, village, "building_wood");
		if (lua_type(L, -1) == LUA_TSTRING)
			building_wood = lua_tostring(L, -1);
		lua_pop(L, 1);
	}
	lua_createtable(L, 0, 8);
	const int options = lua_gettop(L);
	lua_Integer option_count = 0;
	for (std::size_t recipe_index = 1, recipe_count = lua_objlen(L, recipes);
			recipe_index <= recipe_count; ++recipe_index) {
		lua_rawgeti(L, recipes, static_cast<lua_Integer>(recipe_index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int recipe = lua_gettop(L);
		lua_getfield(L, recipe, "method");
		const bool normal = lua_isnil(L, -1) ||
							(lua_type(L, -1) == LUA_TSTRING &&
									std::string_view(lua_tostring(L, -1)) == "normal");
		lua_pop(L, 1);
		lua_getfield(L, recipe, "items");
		const int items = lua_gettop(L);
		if (!normal || !lua_istable(L, items) || hasReplacements(L, recipe) ||
				lua_objlen(L, items) > 20) {
			lua_pop(L, 2);
			continue;
		}
		lua_newtable(L);
		const int inputs = lua_gettop(L);
		bool valid = true;
		lua_Integer input_count = 0;
		for (std::size_t item_index = 1, count = lua_objlen(L, items);
				item_index <= count; ++item_index) {
			lua_rawgeti(L, items, static_cast<lua_Integer>(item_index));
			if (lua_type(L, -1) != LUA_TSTRING) {
				valid = false;
				lua_pop(L, 1);
				break;
			}
			const std::string item = lua_tostring(L, -1);
			lua_pop(L, 1);
			if (item.empty())
				continue;
			std::string matched;
			if (item.rfind("group:", 0) == 0) {
				const std::string group = item.substr(6);
				if (!groupCandidate(
							L, registered_items, group, building_wood, &matched)) {
					valid = false;
					break;
				}
			} else if (registeredItem(L, registered_items, item)) {
				matched = item;
			} else {
				valid = false;
				break;
			}
			lua_getfield(L, inputs, matched.c_str());
			const lua_Integer quantity = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
			lua_pop(L, 1);
			lua_pushinteger(L, quantity + 1);
			lua_setfield(L, inputs, matched.c_str());
			++input_count;
		}
		if (valid && input_count > 0 && hasProcessingRecipe(L, api, inputs, output)) {
			lua_pushvalue(L, inputs);
			lua_rawseti(L, options, ++option_count);
		}
		lua_pop(L, 3); // inputs, items, recipe
	}
	if (option_count == 0) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, options);
	return 1;
}
