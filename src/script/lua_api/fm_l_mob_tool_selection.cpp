// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "exceptions.h"
#include "gamedef.h"
#include "inventory.h"
#include "itemdef.h"
#include "itemgroup.h"
#include "nodedef.h"
#include "tool.h"

namespace
{
bool registeredItem(lua_State *L, int registered_items, const std::string &name)
{
	lua_getfield(L, registered_items, name.c_str());
	const bool registered = lua_istable(L, -1);
	lua_pop(L, 1);
	return registered;
}

bool decodeStack(lua_State *L, int value, IItemDefManager *itemdef, ItemStack *stack)
{
	if (value < 0 && value > LUA_REGISTRYINDEX)
		value = lua_gettop(L) + value + 1;
	if (lua_type(L, value) != LUA_TSTRING) {
		if (lua_type(L, value) != LUA_TTABLE && lua_type(L, value) != LUA_TUSERDATA)
			return false;
		lua_getfield(L, value, "to_string");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			lua_getfield(L, value, "get_name");
			if (!lua_isfunction(L, -1)) {
				lua_pop(L, 1);
				return false;
			}
			lua_pushvalue(L, value);
			lua_call(L, 1, 1);
		} else {
			lua_pushvalue(L, value);
			lua_call(L, 1, 1);
		}
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return false;
		}
		const std::string encoded = lua_tostring(L, -1);
		lua_pop(L, 1);
		try {
			stack->deSerialize(encoded, itemdef);
		} catch (const SerializationError &) {
			return false;
		}
		return true;
	}
	try {
		stack->deSerialize(lua_tostring(L, value), itemdef);
	} catch (const SerializationError &) {
		return false;
	}
	return true;
}

bool isFarmingHoe(lua_State *L, int value, IItemDefManager *itemdef)
{
	ItemStack stack;
	if (!decodeStack(L, value, itemdef, &stack) || stack.empty())
		return false;
	const ItemDefinition &definition = stack.getDefinition(itemdef);
	if (definition.type != ITEM_TOOL || itemgroup_get(definition.groups, "hoe") <= 0)
		return false;
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	lua_getfield(L, -1, stack.name.c_str());
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, "on_use");
	const bool usable = lua_isfunction(L, -1);
	lua_pop(L, 2);
	return usable;
}

bool slotLocked(lua_State *L, int locks, std::size_t index)
{
	lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
	const bool locked = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return locked;
}

std::optional<std::pair<float, float>> swordRank(
		const ItemStack &stack, IItemDefManager *itemdef)
{
	if (stack.empty())
		return std::nullopt;
	const ItemDefinition &definition = stack.getDefinition(itemdef);
	if (definition.type != ITEM_TOOL || itemgroup_get(definition.groups, "sword") <= 0)
		return std::nullopt;
	const ToolCapabilities &capabilities = stack.getToolCapabilities(itemdef);
	const auto fleshy = capabilities.damageGroups.find("fleshy");
	const float damage =
			fleshy == capabilities.damageGroups.end() ? 0.0f : fleshy->second;
	const float interval = capabilities.full_punch_interval;
	if (!std::isfinite(damage) || damage <= 0.0f || !std::isfinite(interval) ||
			interval <= 0.0f)
		return std::nullopt;
	return std::make_pair(damage, interval);
}

std::optional<float> axeDigTime(
		const ItemStack &stack, IItemDefManager *itemdef, const NodeDefManager *ndef)
{
	if (stack.empty() || stack.count != 1)
		return std::nullopt;
	const ItemDefinition &definition = stack.getDefinition(itemdef);
	if (definition.type != ITEM_TOOL || itemgroup_get(definition.groups, "axe") <= 0)
		return std::nullopt;
	content_t tree_id;
	if (!ndef->getId("default:tree", tree_id))
		return std::nullopt;
	const ToolCapabilities &capabilities = stack.getToolCapabilities(itemdef);
	const DigParams params =
			getDigParams(ndef->get(tree_id).groups, &capabilities, stack.wear);
	if (!params.diggable || !std::isfinite(params.time) || params.time < 0.0f ||
			params.time > 30.0f)
		return std::nullopt;
	return params.time;
}

int loadVillageView(lua_State *L, int api, int village_id)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_fields");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_createtable(L, 3, 0);
		for (int index = 0; index < 3; ++index) {
			const char *field = index == 0	 ? "setup_actor"
								: index == 1 ? "residents"
											 : "building_wood";
			lua_pushstring(L, field);
			lua_rawseti(L, -2, index + 1);
		}
		lua_call(L, 2, 1);
		if (lua_istable(L, -1))
			return lua_gettop(L);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, api, "_load");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_pushvalue(L, village_id);
	lua_call(L, 1, 1);
	if (lua_istable(L, -1))
		return lua_gettop(L);
	lua_pop(L, 1);
	return 0;
}

void observeHoe(lua_State *L, int value, IItemDefManager *itemdef, int tiers,
		lua_Integer tier_count, lua_Integer *best_tier)
{
	ItemStack stack;
	if (!decodeStack(L, value, itemdef, &stack) || !isFarmingHoe(L, value, itemdef))
		return;
	lua_getfield(L, tiers, stack.name.c_str());
	const lua_Integer tier = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : tier_count;
	lua_pop(L, 1);
	*best_tier = std::max(*best_tier, tier);
}

bool pushWieldedItem(lua_State *L, int api, int village_id, int resident_id)
{
	lua_getfield(L, api, "get_active_resident");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1) && !lua_isuserdata(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int object = lua_gettop(L);
	lua_getfield(L, object, "get_wielded_item");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		return false;
	}
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	lua_remove(L, object);
	return true;
}

void observeSword(
		lua_State *L, int value, IItemDefManager *itemdef, float *damage, float *interval)
{
	ItemStack stack;
	if (!decodeStack(L, value, itemdef, &stack))
		return;
	const auto rank = swordRank(stack, itemdef);
	if (rank && (rank->first > *damage ||
						(rank->first == *damage && rank->second < *interval))) {
		*damage = rank->first;
		*interval = rank->second;
	}
}

bool canSourceIngredient(
		lua_State *L, int api, int village_id, int village, const std::string &name)
{
	lua_getfield(L, api, "can_source_tool_ingredient");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushlstring(L, name.data(), name.size());
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, village);
	lua_call(L, 3, 1);
	const bool sourceable = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return sourceable;
}

struct SwordCandidate
{
	std::string name;
	float damage = 0.0f;
	float interval = 0.0f;
	int recipe_ref = LUA_NOREF;
};
} // namespace

int ModApiFmMob::l_native_mob_is_farming_hoe(lua_State *L)
{
	auto *gamedef = getGameDef(L);
	lua_pushboolean(L, isFarmingHoe(L, 1, gamedef->idef()));
	return 1;
}

int ModApiFmMob::l_native_mob_best_stockpile_hoe(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t count = lua_objlen(L, 1);
	const lua_Integer tier_count = luaL_checkinteger(L, 4);
	if (count > 10000 || tier_count < 0 || tier_count > 32) {
		lua_pushnil(L);
		return 1;
	}
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	std::string best_name;
	lua_Integer best_tier = 0;
	for (std::size_t index = 1; index <= count; ++index) {
		if (slotLocked(L, 2, index))
			continue;
		lua_rawgeti(L, 1, static_cast<lua_Integer>(index));
		const int value = lua_gettop(L);
		ItemStack stack;
		const bool decoded = decodeStack(L, value, itemdef, &stack);
		const bool farming_hoe = decoded && isFarmingHoe(L, value, itemdef);
		lua_pop(L, 1);
		if (!farming_hoe)
			continue;
		lua_getfield(L, 3, stack.name.c_str());
		const lua_Integer tier =
				lua_isnumber(L, -1) ? lua_tointeger(L, -1) : tier_count + 1;
		lua_pop(L, 1);
		if (best_name.empty() || tier > best_tier ||
				(tier == best_tier && stack.name < best_name)) {
			best_name = stack.name;
			best_tier = tier;
		}
	}
	if (best_name.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, best_name.data(), best_name.size());
	return 1;
}

int ModApiFmMob::l_native_mob_best_stockpile_sword(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t count = lua_objlen(L, 1);
	if (count > 10000) {
		lua_pushnil(L);
		return 1;
	}
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	std::string best_name;
	std::optional<std::pair<float, float>> best_rank;
	for (std::size_t index = 1; index <= count; ++index) {
		if (slotLocked(L, 2, index))
			continue;
		lua_rawgeti(L, 1, static_cast<lua_Integer>(index));
		const int value = lua_gettop(L);
		ItemStack stack;
		const bool decoded = decodeStack(L, value, itemdef, &stack);
		lua_pop(L, 1);
		if (!decoded)
			continue;
		const auto rank = swordRank(stack, itemdef);
		if (rank && (!best_rank || rank->first > best_rank->first ||
							(rank->first == best_rank->first &&
									rank->second < best_rank->second))) {
			best_name = stack.name;
			best_rank = rank;
		}
	}
	if (!best_rank) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, best_name.data(), best_name.size());
	lua_pushnumber(L, best_rank->first);
	lua_pushnumber(L, best_rank->second);
	return 3;
}

int ModApiFmMob::l_native_mob_best_stockpile_axe(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t count = lua_objlen(L, 1);
	if (count > 10000) {
		lua_pushnil(L);
		return 1;
	}
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	const NodeDefManager *ndef = gamedef->ndef();
	std::string best_name;
	std::optional<float> best_time;
	for (std::size_t index = 1; index <= count; ++index) {
		if (slotLocked(L, 2, index))
			continue;
		lua_rawgeti(L, 1, static_cast<lua_Integer>(index));
		ItemStack stack;
		const bool decoded = decodeStack(L, -1, itemdef, &stack);
		lua_pop(L, 1);
		if (!decoded)
			continue;
		const auto time = axeDigTime(stack, itemdef, ndef);
		if (time && (!best_time || *time < *best_time ||
							(*time == *best_time && stack.name < best_name))) {
			best_name = stack.name;
			best_time = time;
		}
	}
	if (!best_time) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, best_name.data(), best_name.size());
	lua_pushnumber(L, *best_time);
	return 2;
}

int ModApiFmMob::l_native_mob_next_hoe_upgrade(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TTABLE || lua_type(L, 2) != LUA_TSTRING ||
			!lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	const int api = 1;
	const int village_id = 2;
	const int tiers = 3;
	const std::size_t tier_count = lua_objlen(L, tiers);
	if (tier_count > 32) {
		lua_pushnil(L);
		return 1;
	}
	const int village = loadVillageView(L, api, village_id);
	if (!village) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, api, "tool_recipe_options");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_pop(L, 1);
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	lua_Integer best_tier = 0;

	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = lua_gettop(L);
	lua_getfield(L, api, "get_stockpile");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, actor);
		lua_call(L, 2, 1);
		if (lua_istable(L, -1)) {
			const int stock = lua_gettop(L);
			for (std::size_t index = 1, count = lua_objlen(L, stock); index <= count;
					++index) {
				lua_rawgeti(L, stock, static_cast<lua_Integer>(index));
				observeHoe(L, -1, itemdef, tiers, static_cast<lua_Integer>(tier_count),
						&best_tier);
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	} else {
		lua_pop(L, 1);
	}
	lua_pop(L, 1); // actor

	lua_getfield(L, village, "residents");
	if (lua_istable(L, -1)) {
		const int residents = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, residents)) {
			const int resident_id = lua_gettop(L) - 1;
			const int resident = lua_gettop(L);
			if (lua_istable(L, resident)) {
				lua_getfield(L, resident, "carried");
				observeHoe(L, -1, itemdef, tiers, static_cast<lua_Integer>(tier_count),
						&best_tier);
				lua_pop(L, 1);
				lua_getfield(L, resident, "inventory");
				if (lua_istable(L, -1)) {
					const int inventory = lua_gettop(L);
					for (std::size_t index = 1, count = lua_objlen(L, inventory);
							index <= count; ++index) {
						lua_rawgeti(L, inventory, static_cast<lua_Integer>(index));
						observeHoe(L, -1, itemdef, tiers,
								static_cast<lua_Integer>(tier_count), &best_tier);
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
				if (pushWieldedItem(L, api, village_id, resident_id)) {
					observeHoe(L, -1, itemdef, tiers,
							static_cast<lua_Integer>(tier_count), &best_tier);
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1); // residents

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	const int registered_items = lua_gettop(L);
	for (std::size_t index =
					static_cast<std::size_t>(std::max<lua_Integer>(0, best_tier));
			index < tier_count; ++index) {
		lua_rawgeti(L, tiers, static_cast<lua_Integer>(index + 1));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			continue;
		}
		const std::string name = lua_tostring(L, -1);
		lua_pop(L, 1);
		if (!registeredItem(L, registered_items, name))
			continue;
		lua_getfield(L, api, "tool_recipe_options");
		lua_pushlstring(L, name.data(), name.size());
		lua_pushvalue(L, village);
		lua_call(L, 2, 1);
		if (lua_istable(L, -1)) {
			const int recipes = lua_gettop(L);
			lua_pushlstring(L, name.data(), name.size());
			lua_rawgeti(L, recipes, 1);
			return 2;
		}
		lua_pop(L, 1);
	}
	lua_settop(L, base);
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_next_sword_upgrade(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TTABLE || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	const int api = 1;
	const int village_id = 2;
	const int village = loadVillageView(L, api, village_id);
	if (!village) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, api, "tool_recipe_options");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_pop(L, 1);
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	lua_Integer guards = 0;
	float best_damage = 0.0f;
	float best_interval = std::numeric_limits<float>::max();

	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = lua_gettop(L);
	lua_getfield(L, api, "get_stockpile");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, actor);
		lua_call(L, 2, 1);
		if (lua_istable(L, -1)) {
			const int stock = lua_gettop(L);
			for (std::size_t index = 1, count = lua_objlen(L, stock); index <= count;
					++index) {
				lua_rawgeti(L, stock, static_cast<lua_Integer>(index));
				observeSword(L, -1, itemdef, &best_damage, &best_interval);
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	} else {
		lua_pop(L, 1);
	}
	lua_pop(L, 1); // actor

	std::unordered_map<std::string, std::uint64_t> available;
	lua_getfield(L, api, "get_stockpile");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_getfield(L, village, "setup_actor");
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushliteral(L, "");
		}
		lua_call(L, 2, 1);
		if (lua_istable(L, -1)) {
			const int stock = lua_gettop(L);
			for (std::size_t index = 1, count = lua_objlen(L, stock); index <= count;
					++index) {
				lua_rawgeti(L, stock, static_cast<lua_Integer>(index));
				ItemStack stack;
				if (decodeStack(L, -1, itemdef, &stack) && !stack.empty())
					available[stack.name] += static_cast<std::uint64_t>(stack.count);
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}

	lua_getfield(L, village, "residents");
	if (lua_istable(L, -1)) {
		const int residents = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, residents)) {
			const int resident_id = lua_gettop(L) - 1;
			const int resident = lua_gettop(L);
			if (lua_istable(L, resident)) {
				lua_getfield(L, resident, "role");
				if (lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "guard")
					++guards;
				lua_pop(L, 1);
				lua_getfield(L, resident, "carried");
				observeSword(L, -1, itemdef, &best_damage, &best_interval);
				lua_pop(L, 1);
				lua_getfield(L, resident, "inventory");
				if (lua_istable(L, -1)) {
					const int inventory = lua_gettop(L);
					for (std::size_t index = 1, count = lua_objlen(L, inventory);
							index <= count; ++index) {
						lua_rawgeti(L, inventory, static_cast<lua_Integer>(index));
						observeSword(L, -1, itemdef, &best_damage, &best_interval);
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
				if (pushWieldedItem(L, api, village_id, resident_id)) {
					observeSword(L, -1, itemdef, &best_damage, &best_interval);
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1); // residents
	if (guards == 0) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	const int registered_items = lua_gettop(L);
	std::vector<SwordCandidate> candidates;
	lua_pushnil(L);
	while (lua_next(L, registered_items)) {
		if (lua_type(L, -2) == LUA_TSTRING) {
			const std::string name = lua_tostring(L, -2);
			ItemStack stack(name, 1, 0, itemdef);
			const auto rank = swordRank(stack, itemdef);
			if (rank) {
				lua_getfield(L, api, "tool_recipe_options");
				lua_pushlstring(L, name.data(), name.size());
				lua_pushvalue(L, village);
				lua_call(L, 2, 1);
				if (lua_istable(L, -1)) {
					const int recipes = lua_gettop(L);
					for (std::size_t recipe_index = 1,
									 recipe_count = lua_objlen(L, recipes);
							recipe_index <= recipe_count; ++recipe_index) {
						lua_rawgeti(L, recipes, static_cast<lua_Integer>(recipe_index));
						if (!lua_istable(L, -1)) {
							lua_pop(L, 1);
							continue;
						}
						const int inputs = lua_gettop(L);
						bool viable = true;
						lua_pushnil(L);
						while (viable && lua_next(L, inputs)) {
							if (lua_type(L, -2) != LUA_TSTRING || !lua_isnumber(L, -1) ||
									!std::isfinite(lua_tonumber(L, -1))) {
								viable = false;
							} else {
								const std::string ingredient = lua_tostring(L, -2);
								const lua_Number quantity = lua_tonumber(L, -1);
								const auto stock = available.find(ingredient);
								const bool enough = stock != available.end() &&
													static_cast<lua_Number>(
															stock->second) >= quantity;
								if (!enough && !canSourceIngredient(L, api, village_id,
													   village, ingredient))
									viable = false;
							}
							lua_pop(L, 1);
						}
						if (!viable)
							lua_pop(L, 1); // key left by lua_next
						if (viable) {
							lua_pushvalue(L, inputs);
							candidates.push_back({name, rank->first, rank->second,
									luaL_ref(L, LUA_REGISTRYINDEX)});
							lua_pop(L, 1); // inputs
							break;
						}
						lua_pop(L, 1); // inputs
					}
					lua_pop(L, 1); // recipes
				} else {
					lua_pop(L, 1); // no recipe list
				}
			}
		}
		lua_pop(L, 1); // registered item value
	}
	std::sort(candidates.begin(), candidates.end(),
			[](const SwordCandidate &left, const SwordCandidate &right) {
				if (left.damage != right.damage)
					return left.damage < right.damage;
				if (left.interval != right.interval)
					return left.interval > right.interval;
				return left.name < right.name;
			});
	const auto candidate = std::find_if(candidates.begin(), candidates.end(),
			[best_damage, best_interval](const SwordCandidate &item) {
				return item.damage > best_damage ||
					   (item.damage == best_damage && item.interval < best_interval);
			});
	if (candidate == candidates.end()) {
		for (const SwordCandidate &item : candidates)
			luaL_unref(L, LUA_REGISTRYINDEX, item.recipe_ref);
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, candidate->name.data(), candidate->name.size());
	lua_rawgeti(L, LUA_REGISTRYINDEX, candidate->recipe_ref);
	lua_pushinteger(L, guards);
	for (const SwordCandidate &item : candidates)
		luaL_unref(L, LUA_REGISTRYINDEX, item.recipe_ref);
	return 3;
}

int ModApiFmMob::l_native_mob_plan_guard_weapon(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TTABLE || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	const int api = 1;
	const int village_id = 2;
	const int village = loadVillageView(L, api, village_id);
	if (!village) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = lua_gettop(L);
	std::string stock_name;
	std::optional<std::pair<float, float>> stock_rank;
	lua_getfield(L, api, "get_stockpile");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, actor);
		lua_call(L, 2, 1);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	const int stock = lua_gettop(L);
	lua_getfield(L, api, "get_stockpile_slot_locks");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, actor);
		lua_call(L, 2, 1);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	const int locks = lua_gettop(L);
	if (lua_istable(L, stock) && lua_istable(L, locks)) {
		auto *gamedef = getGameDef(L);
		IItemDefManager *itemdef = gamedef->idef();
		std::size_t count = lua_objlen(L, stock);
		if (count > 10000)
			count = 0;
		for (std::size_t index = 1; index <= count; ++index) {
			if (slotLocked(L, locks, index))
				continue;
			lua_rawgeti(L, stock, static_cast<lua_Integer>(index));
			ItemStack stack;
			if (decodeStack(L, -1, itemdef, &stack)) {
				const auto rank = swordRank(stack, itemdef);
				if (rank && (!stock_rank || rank->first > stock_rank->first ||
									(rank->first == stock_rank->first &&
											rank->second < stock_rank->second))) {
					stock_name = stack.name;
					stock_rank = rank;
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 2); // locks and stock

	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	const int residents = lua_gettop(L);
	std::vector<std::string> resident_ids;
	lua_pushnil(L);
	while (lua_next(L, residents)) {
		if (lua_type(L, -2) == LUA_TSTRING)
			resident_ids.emplace_back(lua_tostring(L, -2));
		lua_pop(L, 1);
	}
	std::sort(resident_ids.begin(), resident_ids.end());
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	for (const std::string &resident_id : resident_ids) {
		lua_getfield(L, residents, resident_id.c_str());
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int resident = lua_gettop(L);
		lua_getfield(L, resident, "transfer");
		const bool transferring = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, resident, "carried");
		const bool carrying = !lua_isnil(L, -1) && lua_toboolean(L, -1) &&
							  !(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
		lua_pop(L, 1);
		if (transferring || carrying) {
			lua_pop(L, 1);
			continue;
		}

		lua_pushlstring(L, resident_id.data(), resident_id.size());
		const int resident_key = lua_gettop(L);
		std::string held_name;
		std::optional<std::pair<float, float>> held_rank;
		if (!pushWieldedItem(L, api, village_id, resident_key)) {
			lua_pop(L, 2); // resident key and resident
			continue;
		}
		ItemStack held;
		if (decodeStack(L, -1, itemdef, &held)) {
			held_rank = swordRank(held, itemdef);
			if (held_rank)
				held_name = held.name;
		}
		lua_pop(L, 1);
		std::string owned_name = held_name;
		std::optional<std::pair<float, float>> owned_rank = held_rank;
		lua_getfield(L, resident, "inventory");
		if (lua_istable(L, -1)) {
			const int inventory = lua_gettop(L);
			for (std::size_t index = 1, count = lua_objlen(L, inventory); index <= count;
					++index) {
				lua_rawgeti(L, inventory, static_cast<lua_Integer>(index));
				ItemStack candidate;
				if (decodeStack(L, -1, itemdef, &candidate)) {
					const auto rank = swordRank(candidate, itemdef);
					if (rank && (!owned_rank || rank->first > owned_rank->first ||
										(rank->first == owned_rank->first &&
												rank->second < owned_rank->second))) {
						owned_name = candidate.name;
						owned_rank = rank;
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1); // inventory
		std::string selected_name = owned_name;
		std::optional<std::pair<float, float>> selected_rank = owned_rank;
		if (stock_rank && (!selected_rank || stock_rank->first > selected_rank->first ||
								  (stock_rank->first == selected_rank->first &&
										  stock_rank->second < selected_rank->second))) {
			selected_name = stock_name;
			selected_rank = stock_rank;
		}
		const bool needs_upgrade =
				selected_rank &&
				(!held_rank || selected_rank->first > held_rank->first ||
						(selected_rank->first == held_rank->first &&
								selected_rank->second < held_rank->second));
		lua_pop(L, 1); // resident key
		lua_pop(L, 1); // resident
		if (!needs_upgrade)
			continue;

		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_has_job_field");
		lua_remove(L, -2);
		bool queued = false;
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, village_id);
			lua_pushliteral(L, "fetch_tool");
			lua_pushliteral(L, "resident");
			lua_pushlstring(L, resident_id.data(), resident_id.size());
			lua_call(L, 4, 1);
			queued = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		if (queued)
			continue;
		lua_getfield(L, api, "queue_tool_pickup");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return 0;
		}
		const int call_base = lua_gettop(L) - 1;
		lua_pushvalue(L, village_id);
		lua_pushlstring(L, resident_id.data(), resident_id.size());
		lua_pushvalue(L, actor);
		lua_pushlstring(L, selected_name.data(), selected_name.size());
		lua_call(L, 4, LUA_MULTRET);
		return lua_gettop(L) - call_base;
	}
	lua_settop(L, base);
	return 0;
}
