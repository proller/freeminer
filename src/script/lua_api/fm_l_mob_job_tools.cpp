// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "gamedef.h"
#include "exceptions.h"
#include "inventory.h"
#include "itemdef.h"
#include "lua_api/l_object.h"
#include "nodedef.h"
#include "server/fm_mob_sao.h"
#include "tool.h"

int ModApiFmMob::l_native_mob_sword_rank(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	ItemStack stack;
	try {
		stack.deSerialize(lua_tostring(L, 1), itemdef);
	} catch (const SerializationError &) {
		lua_pushnil(L);
		return 1;
	}
	if (stack.empty()) {
		lua_pushnil(L);
		return 1;
	}
	const ItemDefinition &definition = stack.getDefinition(itemdef);
	if (definition.type != ITEM_TOOL || itemgroup_get(definition.groups, "sword") <= 0) {
		lua_pushnil(L);
		return 1;
	}
	const ToolCapabilities &capabilities = stack.getToolCapabilities(itemdef);
	const auto fleshy = capabilities.damageGroups.find("fleshy");
	const float damage =
			fleshy == capabilities.damageGroups.end() ? 0.0f : fleshy->second;
	const float interval = capabilities.full_punch_interval;
	if (!std::isfinite(damage) || damage <= 0.0f || !std::isfinite(interval) ||
			interval <= 0.0f) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushnumber(L, damage);
	lua_pushnumber(L, interval);
	lua_pushlstring(L, stack.name.data(), stack.name.size());
	return 3;
}

int ModApiFmMob::l_native_mob_worker_dig_tool(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone() || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const std::string node_name = lua_tostring(L, 2);
	const lua_Integer inventory_limit = luaL_checkinteger(L, 4);
	if (inventory_limit < 0 || inventory_limit > 128) {
		lua_pushnil(L);
		return 1;
	}
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	const NodeDefManager *ndef = gamedef->ndef();
	content_t node_id;
	if (!ndef->getId(node_name, node_id)) {
		lua_pushnil(L);
		return 1;
	}
	const ItemGroupList &groups = ndef->get(node_id).groups;

	auto dig_time = [&](const ItemStack &tool) -> std::optional<float> {
		const ToolCapabilities &capabilities = tool.getToolCapabilities(itemdef);
		const DigParams params = getDigParams(groups, &capabilities, tool.wear);
		if (!params.diggable || !std::isfinite(params.time) || params.time < 0.0f ||
				params.time > 30.0f)
			return std::nullopt;
		return params.time;
	};
	auto is_tool = [&](const ItemStack &stack) {
		return stack.getDefinition(itemdef).type == ITEM_TOOL;
	};

	ItemStack current = mob->getWieldedItem(nullptr, nullptr);
	std::optional<float> best_time;
	std::string best_source;
	std::size_t best_index = 0;
	std::string best_item;
	if (is_tool(current)) {
		best_time = dig_time(current);
		if (best_time)
			best_source = "wield";
	}

	bool empty_inventory_slot = false;
	for (lua_Integer i = 1; i <= inventory_limit; ++i) {
		lua_rawgeti(L, 3, static_cast<int>(i));
		if (lua_isnil(L, -1)) {
			empty_inventory_slot = true;
			lua_pop(L, 1);
			continue;
		}
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const std::string encoded = lua_tostring(L, -1);
		lua_pop(L, 1);
		ItemStack stack;
		try {
			stack.deSerialize(encoded, itemdef);
		} catch (const SerializationError &) {
			lua_pushnil(L);
			return 1;
		}
		if (stack.empty()) {
			empty_inventory_slot = true;
			continue;
		}
		if (!is_tool(stack) || stack.count != 1)
			continue;
		const auto candidate_time = dig_time(stack);
		if (candidate_time && (!best_time || *candidate_time < *best_time)) {
			best_time = candidate_time;
			best_source = "inventory";
			best_index = static_cast<std::size_t>(i);
			best_item = stack.getItemString();
		}
	}

	ItemStack hand("", 0, 0, itemdef);
	if (current.empty() || empty_inventory_slot) {
		const auto hand_time = dig_time(hand);
		if (hand_time && (!best_time || *hand_time < *best_time)) {
			best_time = hand_time;
			best_source = "hand";
			best_index = 0;
			best_item.clear();
		}
	}

	lua_createtable(L, 0, 5);
	lua_pushboolean(L, best_time.has_value());
	lua_setfield(L, -2, "available");
	if (best_time) {
		lua_pushnumber(L, *best_time);
		lua_setfield(L, -2, "time");
		lua_pushlstring(L, best_source.data(), best_source.size());
		lua_setfield(L, -2, "source");
		if (best_source == "inventory") {
			lua_pushinteger(L, static_cast<lua_Integer>(best_index));
			lua_setfield(L, -2, "index");
			lua_pushlstring(L, best_item.data(), best_item.size());
			lua_setfield(L, -2, "item");
		}
	}
	return 1;
}

int ModApiFmMob::l_native_mob_stockpile_dig_tool(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	if (!lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const std::string node_name = lua_tostring(L, 1);
	const std::string required_group =
			lua_type(L, 4) == LUA_TSTRING ? lua_tostring(L, 4) : std::string();
	const bool faster_than_hand = lua_toboolean(L, 5);
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	const NodeDefManager *ndef = gamedef->ndef();
	content_t node_id;
	if (!ndef->getId(node_name, node_id)) {
		lua_pushnil(L);
		return 1;
	}
	const ItemGroupList &groups = ndef->get(node_id).groups;
	std::optional<float> hand_time;
	if (faster_than_hand) {
		ItemStack hand("", 0, 0, itemdef);
		const ToolCapabilities &capabilities = hand.getToolCapabilities(itemdef);
		const DigParams params = getDigParams(groups, &capabilities, hand.wear);
		if (params.diggable && std::isfinite(params.time) && params.time >= 0.0f &&
				params.time <= 30.0f)
			hand_time = params.time;
	}
	std::optional<float> best_time;
	std::string best_name;
	for (lua_Integer i = 1;; ++i) {
		lua_rawgeti(L, 2, static_cast<int>(i));
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const std::string encoded = lua_tostring(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, 3, static_cast<int>(i));
		const bool locked = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (locked)
			continue;

		ItemStack stack;
		try {
			stack.deSerialize(encoded, itemdef);
		} catch (const SerializationError &) {
			lua_pushnil(L);
			return 1;
		}
		if (stack.empty() || (!required_group.empty() && stack.count != 1) ||
				stack.getDefinition(itemdef).type != ITEM_TOOL ||
				(!required_group.empty() &&
						itemgroup_get(stack.getDefinition(itemdef).groups,
								required_group) <= 0))
			continue;
		const ToolCapabilities &capabilities = stack.getToolCapabilities(itemdef);
		const DigParams params = getDigParams(groups, &capabilities, stack.wear);
		if (!params.diggable || !std::isfinite(params.time) || params.time < 0.0f ||
				params.time > 30.0f)
			continue;
		if (hand_time && params.time >= *hand_time)
			continue;
		const std::string &name = stack.name;
		if (!best_time || params.time < *best_time ||
				(params.time == *best_time && name < best_name)) {
			best_time = params.time;
			best_name = name;
		}
	}

	lua_createtable(L, 0, 3);
	lua_pushboolean(L, best_time.has_value());
	lua_setfield(L, -2, "available");
	if (best_time) {
		lua_pushlstring(L, best_name.data(), best_name.size());
		lua_setfield(L, -2, "name");
		lua_pushnumber(L, *best_time);
		lua_setfield(L, -2, "time");
	}
	return 1;
}

int ModApiFmMob::l_native_mob_stable_mining_support(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	content_t node_id;
	const NodeDefManager *ndef = getGameDef(L)->ndef();
	if (!ndef->getId(lua_tostring(L, 1), node_id)) {
		lua_pushnil(L);
		return 1;
	}
	const ContentFeatures &features = ndef->get(node_id);
	const bool safe = features.walkable && features.damage_per_second == 0 &&
					  features.liquid_type == LIQUID_NONE &&
					  itemgroup_get(features.groups, "falling_node") <= 0 &&
					  itemgroup_get(features.groups, "water") <= 0 &&
					  itemgroup_get(features.groups, "lava") <= 0;
	lua_pushboolean(L, safe);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_inventory_counts(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (!lua_isnoneornil(L, 4) && !lua_istable(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	if (!lua_isnoneornil(L, 5) && !lua_istable(L, 5)) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t inventory_count = lua_objlen(L, 1);
	const std::size_t requested_count = lua_objlen(L, 2);
	const lua_Integer slot_limit = luaL_optinteger(L, 3, 0);
	const lua_Integer first_batch_step = luaL_optinteger(L, 6, 1);
	const std::size_t batch_step_count = lua_istable(L, 5) ? lua_objlen(L, 5) : 0;
	if (inventory_count > 128 || requested_count > 512 || slot_limit < 0 ||
			slot_limit > 128 || first_batch_step < 1 || batch_step_count > 4096) {
		lua_pushnil(L);
		return 1;
	}
	IItemDefManager *itemdef = getGameDef(L)->idef();
	std::unordered_map<std::string, std::uint32_t> counts;
	counts.reserve(inventory_count);
	std::unordered_set<std::string> excluded;
	if (lua_istable(L, 4)) {
		lua_pushnil(L);
		while (lua_next(L, 4) != 0) {
			if (lua_toboolean(L, -1)) {
				if (lua_type(L, -2) != LUA_TSTRING || excluded.size() >= 512) {
					lua_pop(L, 2);
					lua_pushnil(L);
					return 1;
				}
				excluded.emplace(lua_tostring(L, -2));
			}
			lua_pop(L, 1);
		}
	}
	for (lua_Integer i = first_batch_step;
			i <= static_cast<lua_Integer>(batch_step_count); ++i) {
		lua_rawgeti(L, 5, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		lua_getfield(L, -1, "item");
		if (lua_type(L, -1) == LUA_TSTRING) {
			size_t length = 0;
			const char *item = lua_tolstring(L, -1, &length);
			if (!item || (excluded.size() >= 512 &&
								 !excluded.count(std::string(item, length)))) {
				lua_pop(L, 2);
				lua_pushnil(L);
				return 1;
			}
			excluded.emplace(item, length);
		}
		lua_pop(L, 2);
	}
	std::uint32_t deliverable_count = 0;
	std::uint32_t eligible_deliverable_count = 0;
	lua_Integer deliverable_index = 0;
	std::string deliverable_item;
	bool has_free_slot = inventory_count < static_cast<std::size_t>(slot_limit);
	for (std::size_t i = 1; i <= inventory_count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		ItemStack stack;
		try {
			stack.deSerialize(lua_tostring(L, -1), itemdef);
		} catch (const SerializationError &) {
			stack.clear();
		}
		lua_pop(L, 1);
		if (i <= static_cast<std::size_t>(slot_limit) && stack.empty())
			has_free_slot = true;
		if (!stack.empty()) {
			counts[stack.name] += stack.count;
			if (stack.getDefinition(itemdef).type != ITEM_TOOL) {
				++deliverable_count;
				if (!excluded.count(stack.name)) {
					++eligible_deliverable_count;
					if (deliverable_index == 0) {
						deliverable_index = static_cast<lua_Integer>(i);
						deliverable_item = stack.getItemString();
					}
				}
			}
		}
	}
	lua_createtable(L, 0, static_cast<int>(requested_count));
	const int result = lua_gettop(L);
	lua_pushinteger(L, deliverable_count);
	lua_setfield(L, result, "deliverable_count");
	lua_pushboolean(L, slot_limit > 0 && has_free_slot);
	lua_setfield(L, result, "has_free_slot");
	lua_pushinteger(L, eligible_deliverable_count);
	lua_setfield(L, result, "eligible_deliverable_count");
	lua_pushinteger(L, deliverable_index);
	lua_setfield(L, result, "deliverable_index");
	lua_pushlstring(L, deliverable_item.data(), deliverable_item.size());
	lua_setfield(L, result, "deliverable_item");
	for (std::size_t i = 1; i <= requested_count; ++i) {
		lua_rawgeti(L, 2, static_cast<int>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const std::string name = lua_tostring(L, -1);
		lua_pop(L, 1);
		auto found = counts.find(name);
		lua_pushinteger(L, found == counts.end() ? 0 : found->second);
		lua_setfield(L, result, name.c_str());
	}
	return 1;
}

int ModApiFmMob::l_native_mob_resident_inventory_can_store(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const lua_Number requested = luaL_checknumber(L, 3);
	const lua_Integer slot_limit = luaL_checkinteger(L, 4);
	if (!std::isfinite(requested) || slot_limit < 0 || slot_limit > 128) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t inventory_count = lua_objlen(L, 1);
	if (inventory_count > 128) {
		lua_pushnil(L);
		return 1;
	}
	const auto needed = static_cast<std::uint64_t>(
			std::clamp(std::floor(requested), 1.0, 1000000000.0));
	IItemDefManager *itemdef = getGameDef(L)->idef();
	ItemStack target(lua_tostring(L, 2), 1, 0, itemdef);
	const std::uint64_t stack_max = target.getStackMax(itemdef);
	if (target.empty() || stack_max == 0) {
		lua_pushnil(L);
		return 1;
	}
	std::uint64_t capacity = 0;
	const auto slots = static_cast<std::size_t>(slot_limit);
	for (std::size_t i = 1; i <= slots; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			capacity += stack_max;
		} else if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		} else {
			ItemStack stack;
			try {
				stack.deSerialize(lua_tostring(L, -1), itemdef);
			} catch (const SerializationError &) {
				stack.clear();
			}
			lua_pop(L, 1);
			if (stack.empty()) {
				capacity += stack_max;
			} else if (stack.name == target.name && stack.count < stack_max) {
				capacity += stack_max - stack.count;
			}
		}
		if (capacity >= needed) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_inventory_take_plan(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const lua_Integer requested = luaL_checkinteger(L, 3);
	if (requested < 1 || requested > 65535) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t inventory_count = lua_objlen(L, 1);
	if (inventory_count > 128) {
		lua_pushnil(L);
		return 1;
	}
	IItemDefManager *itemdef = getGameDef(L)->idef();
	const std::string name = lua_tostring(L, 2);
	for (std::size_t i = 1; i <= inventory_count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		ItemStack stack;
		try {
			stack.deSerialize(lua_tostring(L, -1), itemdef);
		} catch (const SerializationError &) {
			stack.clear();
		}
		lua_pop(L, 1);
		if (stack.name != name || stack.count < requested)
			continue;
		ItemStack taken = stack.takeItem(static_cast<u32>(requested));
		const std::string remaining = stack.getItemString();
		const std::string extracted = taken.getItemString();
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, static_cast<lua_Integer>(i));
		lua_setfield(L, -2, "index");
		lua_pushlstring(L, remaining.data(), remaining.size());
		lua_setfield(L, -2, "remaining");
		lua_pushlstring(L, extracted.data(), extracted.size());
		lua_setfield(L, -2, "taken");
		return 1;
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_inventory_stow_plan(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const lua_Integer slot_limit = luaL_checkinteger(L, 3);
	const bool append_only = lua_toboolean(L, 4);
	const std::size_t inventory_count = lua_objlen(L, 1);
	if (slot_limit < 0 || slot_limit > 128 || inventory_count > 128) {
		lua_pushnil(L);
		return 1;
	}
	IItemDefManager *itemdef = getGameDef(L)->idef();
	ItemStack remainder;
	try {
		remainder.deSerialize(lua_tostring(L, 2), itemdef);
	} catch (const SerializationError &) {
		lua_pushnil(L);
		return 1;
	}
	if (remainder.empty()) {
		lua_pushnil(L);
		return 1;
	}
	std::vector<std::pair<std::size_t, std::string>> changes;
	const std::size_t slots = static_cast<std::size_t>(slot_limit);
	std::vector<ItemStack> contents(slots);
	for (std::size_t i = 1; i <= std::min(inventory_count, slots); ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		try {
			contents[i - 1].deSerialize(lua_tostring(L, -1), itemdef);
		} catch (const SerializationError &) {
			contents[i - 1].clear();
		}
		lua_pop(L, 1);
	}
	for (std::size_t i = 0; i < slots && !remainder.empty(); ++i) {
		ItemStack &stack = contents[i];
		if (stack.name == remainder.name && !stack.empty()) {
			remainder = stack.addItem(remainder, itemdef);
			changes.emplace_back(i + 1, stack.getItemString());
		}
	}
	if (!remainder.empty()) {
		if (append_only) {
			if (inventory_count < slots) {
				ItemStack stored = remainder.takeItem(remainder.count);
				changes.emplace_back(inventory_count + 1, stored.getItemString());
			}
		} else {
			for (std::size_t i = 0; i < slots; ++i) {
				ItemStack &stack = contents[i];
				if (stack.empty()) {
					ItemStack stored = remainder.takeItem(remainder.count);
					changes.emplace_back(i + 1, stored.getItemString());
					break;
				}
			}
		}
	}
	if (!remainder.empty()) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_createtable(L, static_cast<int>(changes.size()), 0);
	for (std::size_t i = 0; i < changes.size(); ++i) {
		lua_createtable(L, 0, 2);
		lua_pushinteger(L, static_cast<lua_Integer>(changes[i].first));
		lua_setfield(L, -2, "index");
		lua_pushlstring(L, changes[i].second.data(), changes[i].second.size());
		lua_setfield(L, -2, "stack");
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	return 1;
}

int ModApiFmMob::l_native_mob_tool_inventory_summary(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checktype(L, 4, LUA_TSTRING);
	const bool require_single = lua_toboolean(L, 5);
	const bool faster_than_hand = lua_toboolean(L, 6);
	const lua_Number max_time = luaL_checknumber(L, 7);
	const std::size_t stock_count = lua_objlen(L, 1);
	const std::size_t owned_count = lua_objlen(L, 2);
	if (stock_count > 10000 || owned_count > 10000 || !std::isfinite(max_time) ||
			max_time < 0.0) {
		lua_pushnil(L);
		return 1;
	}
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	const NodeDefManager *ndef = gamedef->ndef();
	content_t node_id;
	if (!ndef->getId(lua_tostring(L, 3), node_id)) {
		lua_pushnil(L);
		return 1;
	}
	const ItemGroupList &node_groups = ndef->get(node_id).groups;
	const std::string group = lua_tostring(L, 4);
	std::optional<float> hand_time;
	if (faster_than_hand) {
		ItemStack hand("", 0, 0, itemdef);
		const auto &capabilities = hand.getToolCapabilities(itemdef);
		const DigParams params = getDigParams(node_groups, &capabilities, hand.wear);
		if (params.diggable && std::isfinite(params.time) && params.time >= 0.0f)
			hand_time = params.time;
	}
	std::unordered_map<std::string, std::uint32_t> stock_counts;
	stock_counts.reserve(stock_count);
	std::optional<float> best_time;
	auto scan = [&](int table, std::size_t count, bool is_stock) {
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, table, static_cast<int>(i));
			if (lua_type(L, -1) != LUA_TSTRING) {
				lua_pop(L, 1);
				return false;
			}
			ItemStack stack;
			try {
				stack.deSerialize(lua_tostring(L, -1), itemdef);
			} catch (const SerializationError &) {
				stack.clear();
			}
			lua_pop(L, 1);
			if (stack.empty())
				continue;
			if (is_stock)
				stock_counts[stack.name] += stack.count;
			const ItemDefinition &definition = stack.getDefinition(itemdef);
			if (definition.type != ITEM_TOOL || (require_single && stack.count != 1) ||
					itemgroup_get(definition.groups, group) <= 0)
				continue;
			const ToolCapabilities &capabilities = stack.getToolCapabilities(itemdef);
			const DigParams params = getDigParams(node_groups, &capabilities, stack.wear);
			if (!params.diggable || !std::isfinite(params.time) || params.time < 0.0f ||
					(max_time > 0.0 && params.time > max_time) ||
					(hand_time && params.time >= *hand_time))
				continue;
			if (!best_time || params.time < *best_time)
				best_time = params.time;
		}
		return true;
	};
	if (!scan(1, stock_count, true) || !scan(2, owned_count, false)) {
		lua_pushnil(L);
		return 1;
	}
	auto push_counts = [&](const std::unordered_map<std::string, std::uint32_t> &counts) {
		lua_createtable(L, 0, static_cast<int>(counts.size()));
		for (const auto &[name, count] : counts) {
			lua_pushinteger(L, count);
			lua_setfield(L, -2, name.c_str());
		}
	};
	lua_createtable(L, 0, 2);
	const int result = lua_gettop(L);
	push_counts(stock_counts);
	lua_setfield(L, result, "stock_counts");
	if (best_time) {
		lua_pushnumber(L, *best_time);
		lua_setfield(L, result, "best_time");
	}
	return 1;
}

int ModApiFmMob::l_native_mob_tool_dig_profiles(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	const lua_Number max_time = luaL_checknumber(L, 4);
	const bool require_single = lua_toboolean(L, 5);
	const bool faster_than_hand = lua_toboolean(L, 6);
	const std::size_t count = lua_objlen(L, 1);
	if (count > 4096 || !std::isfinite(max_time) || max_time < 0.0) {
		lua_pushnil(L);
		return 1;
	}
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	const NodeDefManager *ndef = gamedef->ndef();
	content_t node_id;
	if (!ndef->getId(lua_tostring(L, 2), node_id)) {
		lua_pushnil(L);
		return 1;
	}
	const ItemGroupList &node_groups = ndef->get(node_id).groups;
	const std::string group = lua_tostring(L, 3);
	std::optional<float> hand_time;
	if (faster_than_hand) {
		ItemStack hand("", 0, 0, itemdef);
		const auto &capabilities = hand.getToolCapabilities(itemdef);
		const DigParams params = getDigParams(node_groups, &capabilities, hand.wear);
		if (params.diggable && std::isfinite(params.time) && params.time >= 0.0f)
			hand_time = params.time;
	}
	struct Profile
	{
		std::string name;
		float time;
	};
	std::vector<Profile> profiles;
	profiles.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const std::string name = lua_tostring(L, -1);
		lua_pop(L, 1);
		ItemStack stack(name, 1, 0, itemdef);
		const ItemDefinition &definition = stack.getDefinition(itemdef);
		if (stack.empty() || definition.type != ITEM_TOOL ||
				itemgroup_get(definition.groups, group) <= 0 ||
				(require_single && stack.count != 1))
			continue;
		const ToolCapabilities &capabilities = stack.getToolCapabilities(itemdef);
		const DigParams params = getDigParams(node_groups, &capabilities, stack.wear);
		if (!params.diggable || !std::isfinite(params.time) || params.time < 0.0f ||
				(max_time > 0.0 && params.time > max_time) ||
				(hand_time && params.time >= *hand_time))
			continue;
		profiles.push_back({name, params.time});
	}
	std::sort(profiles.begin(), profiles.end(),
			[](const Profile &left, const Profile &right) {
				if (left.time != right.time)
					return left.time > right.time;
				return left.name < right.name;
			});
	lua_createtable(L, static_cast<int>(profiles.size()), 0);
	for (std::size_t i = 0; i < profiles.size(); ++i) {
		lua_createtable(L, 0, 2);
		lua_pushlstring(L, profiles[i].name.data(), profiles[i].name.size());
		lua_setfield(L, -2, "name");
		lua_pushnumber(L, profiles[i].time);
		lua_setfield(L, -2, "time");
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	return 1;
}
