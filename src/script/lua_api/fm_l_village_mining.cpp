// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include "exceptions.h"
#include "gamedef.h"
#include "inventory.h"
#include "itemdef.h"
#include "lua_api/l_object.h"
#include "nodedef.h"
#include "server/fm_mob_sao.h"
#include "server/fm_village_mining.h"
#include "tool.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{

using fm_village_mining::CutBudget;
using fm_village_mining::DigProfile;
using fm_village_mining::ShiftInput;

constexpr std::size_t MAX_STOCK_SLOTS = 32;
constexpr std::size_t MAX_ENCODED_ITEM = 65535;

struct ToolSource
{
	ItemStack stack;
	bool personal = false;
};

int invalid(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}

bool read_boolean(lua_State *L, int table, const char *field, bool fallback,
		bool required, bool *value)
{
	lua_getfield(L, table, field);
	const bool absent = lua_isnil(L, -1);
	const bool valid = !absent && lua_type(L, -1) == LUA_TBOOLEAN;
	if (valid)
		*value = lua_toboolean(L, -1) != 0;
	else if (absent && !required)
		*value = fallback;
	lua_pop(L, 1);
	return valid || (absent && !required);
}

bool read_integer(lua_State *L, int table, const char *field, std::uint64_t minimum,
		std::uint64_t maximum, std::uint64_t *value)
{
	lua_getfield(L, table, field);
	const bool is_number = lua_type(L, -1) == LUA_TNUMBER;
	const double number = is_number ? lua_tonumber(L, -1) : 0.0;
	const bool valid = is_number && std::isfinite(number) &&
					   std::floor(number) == number &&
					   number >= static_cast<double>(minimum) &&
					   number <= static_cast<double>(maximum);
	if (valid)
		*value = static_cast<std::uint64_t>(number);
	lua_pop(L, 1);
	return valid;
}

bool read_name(lua_State *L, int table, const char *field, std::string *value)
{
	lua_getfield(L, table, field);
	std::size_t size = 0;
	const bool valid = lua_type(L, -1) == LUA_TSTRING;
	const char *name = valid ? lua_tolstring(L, -1, &size) : nullptr;
	if (valid && size > 0 && size <= 128)
		value->assign(name, size);
	else
		size = 0;
	lua_pop(L, 1);
	return valid && size > 0;
}

// Dense arrays reject holes and out-of-range keys. Sparse mode is reserved for
// the personal inventory, whose omitted slots have explicit empty semantics.
bool read_array_span(lua_State *L, int table, std::size_t minimum, std::size_t maximum,
		bool sparse, std::size_t *size)
{
	if (!lua_istable(L, table) || maximum > 32)
		return false;
	const int absolute = table < 0 ? lua_gettop(L) + table + 1 : table;
	std::array<bool, 33> present{};
	std::size_t count = 0;
	std::size_t highest = 0;
	lua_pushnil(L);
	while (lua_next(L, absolute) != 0) {
		const double index = lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : -1.0;
		const bool valid = std::isfinite(index) && std::floor(index) == index &&
						   index >= 1.0 && index <= static_cast<double>(maximum);
		if (!valid || present[static_cast<std::size_t>(index)]) {
			lua_pop(L, 2);
			return false;
		}
		const auto position = static_cast<std::size_t>(index);
		present[position] = true;
		++count;
		highest = std::max(highest, position);
		lua_pop(L, 1);
	}
	if ((!sparse && count != highest) || highest < minimum || highest > maximum)
		return false;
	if (!sparse && count < minimum)
		return false;
	*size = sparse ? highest : count;
	return true;
}

bool decode_stack(lua_State *L, int index, IItemDefManager *itemdef, ItemStack *stack)
{
	std::size_t size = 0;
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	const char *encoded = lua_tolstring(L, index, &size);
	if (size > MAX_ENCODED_ITEM)
		return false;
	try {
		stack->deSerialize(std::string(encoded, size), itemdef);
	} catch (const std::exception &) {
		return false;
	}
	return stack->empty() ||
		   (stack->name.size() <= 128 && stack->isKnown(itemdef) && stack->count > 0);
}

bool read_inventory(lua_State *L, IItemDefManager *itemdef,
		std::vector<ItemStack> *inventory, std::uint64_t *empty_slots)
{
	std::size_t size = 0;
	lua_getfield(L, 1, "inventory");
	const int table = lua_gettop(L);
	const bool valid = read_array_span(
			L, table, 0, fm_village_mining::MAX_PERSONAL_SLOTS, true, &size);
	if (!valid) {
		lua_pop(L, 1);
		return false;
	}
	inventory->assign(fm_village_mining::MAX_PERSONAL_SLOTS, ItemStack{});
	*empty_slots = 0;
	for (std::size_t i = 1; i <= fm_village_mining::MAX_PERSONAL_SLOTS; ++i) {
		lua_rawgeti(L, table, static_cast<lua_Integer>(i));
		const bool missing = lua_isnil(L, -1);
		ItemStack stack;
		const bool decoded = missing || decode_stack(L, -1, itemdef, &stack);
		lua_pop(L, 1);
		if (!decoded)
			return false;
		if (missing || stack.empty())
			++*empty_slots;
		else
			(*inventory)[i - 1] = std::move(stack);
	}
	lua_pop(L, 1);
	return true;
}

bool read_stock(lua_State *L, IItemDefManager *itemdef, std::vector<ItemStack> *stock)
{
	std::size_t size = 0;
	lua_getfield(L, 1, "stock");
	const int table = lua_gettop(L);
	if (!read_array_span(L, table, 0, MAX_STOCK_SLOTS, false, &size)) {
		lua_pop(L, 1);
		return false;
	}
	stock->reserve(size);
	for (std::size_t i = 1; i <= size; ++i) {
		lua_rawgeti(L, table, static_cast<lua_Integer>(i));
		ItemStack stack;
		const bool valid = decode_stack(L, -1, itemdef, &stack);
		lua_pop(L, 1);
		if (!valid)
			return false;
		stock->push_back(std::move(stack));
	}
	lua_pop(L, 1);
	return true;
}

bool read_locks(lua_State *L, std::size_t stock_size, std::vector<bool> *locks)
{
	locks->assign(stock_size, false);
	lua_getfield(L, 1, "locks");
	if (!lua_istable(L, -1))
		return false;
	const int table = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, table) != 0) {
		const double index = lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : -1.0;
		const bool valid = std::isfinite(index) && std::floor(index) == index &&
						   index >= 1.0 && index <= static_cast<double>(stock_size) &&
						   lua_type(L, -1) == LUA_TBOOLEAN;
		if (!valid) {
			lua_pop(L, 2);
			return false;
		}
		(*locks)[static_cast<std::size_t>(index) - 1] = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return true;
}

bool read_flags(lua_State *L, ShiftInput *input)
{
	return read_boolean(L, 1, "at_entrance", false, true, &input->at_entrance) &&
		   read_boolean(L, 1, "route_valid", false, true, &input->route_valid) &&
		   read_boolean(
				   L, 1, "return_route_valid", false, true, &input->return_route_valid) &&
		   read_boolean(L, 1, "light_valid", false, true, &input->light_valid) &&
		   read_boolean(L, 1, "transaction_pending", false, false,
				   &input->transaction_pending);
}

bool read_cuts(lua_State *L, IItemDefManager *itemdef, const NodeDefManager *ndef,
		std::vector<CutBudget> *cuts, std::vector<content_t> *node_ids)
{
	std::size_t size = 0;
	lua_getfield(L, 1, "cuts");
	const int table = lua_gettop(L);
	if (!read_array_span(L, table, 1, fm_village_mining::MAX_CUTS, false, &size)) {
		lua_pop(L, 1);
		return false;
	}
	cuts->reserve(size);
	node_ids->reserve(size);
	for (std::size_t i = 1; i <= size; ++i) {
		lua_rawgeti(L, table, static_cast<lua_Integer>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		CutBudget cut;
		std::string node;
		std::uint64_t count = 0;
		const bool fields = read_name(L, -1, "node", &node) &&
							read_name(L, -1, "drop", &cut.drop) &&
							read_integer(L, -1, "count", 1, 99, &count);
		if (!fields) {
			lua_pop(L, 1);
			return false;
		}
		content_t node_id = CONTENT_IGNORE;
		if (!ndef->getId(node, node_id) || !itemdef->isKnown(cut.drop)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pop(L, 1);
		cut.count = count;
		cut.drop = itemdef->getAlias(cut.drop);
		cut.max_stack = itemdef->get(cut.drop).stack_max;
		cuts->push_back(std::move(cut));
		node_ids->push_back(node_id);
	}
	lua_pop(L, 1);
	return true;
}

bool read_provisions(lua_State *L, IItemDefManager *itemdef, ShiftInput *input)
{
	lua_getfield(L, 1, "provisions");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		return true;
	}
	std::size_t size = 0;
	const int table = lua_gettop(L);
	if (!read_array_span(L, table, 0, fm_village_mining::MAX_PROVISIONS, false, &size)) {
		lua_pop(L, 1);
		return false;
	}
	input->provisions.reserve(size);
	for (std::size_t i = 1; i <= size; ++i) {
		lua_rawgeti(L, table, static_cast<lua_Integer>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		fm_village_mining::ProvisionBill bill;
		const bool valid = read_name(L, -1, "item", &bill.item) &&
						   read_integer(L, -1, "required", 0,
								   fm_village_mining::MAX_STACK, &bill.required) &&
						   read_integer(L, -1, "carried", 0, fm_village_mining::MAX_STACK,
								   &bill.carried) &&
						   read_integer(L, -1, "stock", 0, fm_village_mining::MAX_STACK,
								   &bill.stock) &&
						   itemdef->isKnown(bill.item);
		lua_pop(L, 1);
		if (!valid)
			return false;
		bill.item = itemdef->getAlias(bill.item);
		input->provisions.push_back(std::move(bill));
	}
	lua_pop(L, 1);
	return true;
}

void append_tool_source(const ItemStack &stack, IItemDefManager *itemdef, bool personal,
		std::vector<ToolSource> *sources)
{
	if (sources->size() >= fm_village_mining::MAX_TOOLS || stack.empty() ||
			stack.count != 1 || stack.getDefinition(itemdef).type != ITEM_TOOL)
		return;
	sources->push_back({stack, personal});
}

DigProfile make_profile(
		const ItemStack &stack, IItemDefManager *itemdef, const ItemGroupList &groups)
{
	const ToolCapabilities &capabilities = stack.getToolCapabilities(itemdef);
	const DigParams params = getDigParams(groups, &capabilities, stack.wear);
	DigProfile profile;
	if (!params.diggable || !std::isfinite(params.time) || params.time < 0.0f ||
			params.time > 30.0f || params.wear > fm_village_mining::MAX_WEAR)
		return profile;
	profile.diggable = true;
	profile.time = params.time;
	profile.wear = params.wear;
	return profile;
}

void normalize_tools(const std::vector<ToolSource> &sources,
		const std::vector<ItemStack> &inventory, IItemDefManager *itemdef,
		const NodeDefManager *ndef, const std::vector<content_t> &node_ids,
		ShiftInput *input)
{
	std::map<std::string, std::uint64_t> partials;
	for (const auto &drop_cut : input->cuts) {
		if (partials.find(drop_cut.drop) != partials.end())
			continue;
		ItemStack drop(drop_cut.drop, 1, 0, itemdef);
		std::uint64_t capacity = 0;
		for (const auto &slot : inventory) {
			if (slot.empty() || !slot.stacksWith(drop))
				continue;
			capacity = std::min(
					fm_village_mining::MAX_PERSONAL_SLOTS * fm_village_mining::MAX_STACK,
					capacity + slot.freeSpace(itemdef));
		}
		partials.emplace(drop_cut.drop, capacity);
	}
	for (auto &cut : input->cuts)
		cut.partial_capacity = partials.at(cut.drop);

	if (sources.empty()) {
		input->tools.push_back({0, false});
		ItemStack hand("", 0, 0, itemdef);
		for (std::size_t i = 0; i < input->cuts.size(); ++i)
			input->cuts[i].tools.push_back(
					make_profile(hand, itemdef, ndef->get(node_ids[i]).groups));
		return;
	}

	for (const auto &source : sources) {
		const std::uint64_t remaining = fm_village_mining::MAX_WEAR - source.stack.wear;
		input->tools.push_back({remaining, source.personal});
		for (std::size_t i = 0; i < input->cuts.size(); ++i)
			input->cuts[i].tools.push_back(
					make_profile(source.stack, itemdef, ndef->get(node_ids[i]).groups));
	}
}

void push_decision(lua_State *L, const fm_village_mining::Decision &decision)
{
	lua_createtable(L, 0, 4);
	lua_pushlstring(L, decision.action.data(), decision.action.size());
	lua_setfield(L, -2, "action");
	lua_pushlstring(L, decision.reason.data(), decision.reason.size());
	lua_setfield(L, -2, "reason");
	lua_pushinteger(L, static_cast<lua_Integer>(decision.admitted_cuts));
	lua_setfield(L, -2, "admitted_cuts");
	lua_createtable(L, static_cast<int>(decision.deficits.size()), 0);
	for (std::size_t i = 0; i < decision.deficits.size(); ++i) {
		lua_createtable(L, 0, 2);
		lua_pushlstring(
				L, decision.deficits[i].item.data(), decision.deficits[i].item.size());
		lua_setfield(L, -2, "item");
		lua_pushinteger(L, static_cast<lua_Integer>(decision.deficits[i].missing));
		lua_setfield(L, -2, "missing");
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
	lua_setfield(L, -2, "deficits");
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_plan_mine_shift(lua_State *L)
{
	auto **ref = static_cast<ObjectRef **>(luaL_testudata(L, 1, ObjectRef::className));
	auto *mob =
			ref && *ref ? dynamic_cast<FmMobSAO *>(ObjectRef::getobject(*ref)) : nullptr;
	if (!mob || mob->isGone())
		return invalid(L, "object must be a live native mob ObjectRef");
	if (!lua_istable(L, 2)) {
		if (!lua_isnoneornil(L, 2))
			lua_settop(L, 1);
		return invalid(L, "mine shift snapshot must be a table");
	}
	lua_settop(L, 2);
	lua_remove(L, 1);

	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	const NodeDefManager *ndef = gamedef->ndef();
	const ItemStack wielded = mob->getWieldedItem(nullptr, nullptr);
	if (!wielded.empty() && (wielded.name.size() > 128 || !wielded.isKnown(itemdef) ||
									wielded.count == 0))
		return invalid(L, "invalid current wielded item");

	ShiftInput input;
	if (!read_flags(L, &input))
		return invalid(L, "mine shift flags must be booleans and required");
	std::vector<ItemStack> inventory;
	if (!read_inventory(L, itemdef, &inventory, &input.empty_slots))
		return invalid(L, "inventory must contain at most 8 encoded item strings");
	std::vector<ItemStack> stock;
	if (!read_stock(L, itemdef, &stock))
		return invalid(L, "stock must contain at most 32 dense encoded item strings");
	std::vector<bool> locks;
	if (!read_locks(L, stock.size(), &locks))
		return invalid(L, "locks must correspond to stock and contain booleans");
	std::vector<content_t> node_ids;
	if (!read_cuts(L, itemdef, ndef, &input.cuts, &node_ids))
		return invalid(L, "cuts must contain 1 to 8 registered node/drop entries");
	if (!read_provisions(L, itemdef, &input))
		return invalid(L, "invalid provision bill or item identifier");

	std::vector<ToolSource> sources;
	sources.reserve(fm_village_mining::MAX_TOOLS);
	append_tool_source(wielded, itemdef, false, &sources);
	for (const auto &stack : inventory)
		append_tool_source(stack, itemdef, true, &sources);
	if (input.at_entrance)
		for (std::size_t i = 0; i < stock.size(); ++i)
			if (!locks[i])
				append_tool_source(stock[i], itemdef, false, &sources);
	normalize_tools(sources, inventory, itemdef, ndef, node_ids, &input);

	const auto decision = fm_village_mining::plan_shift(input);
	if (!decision)
		return invalid(L, "invalid or out-of-range normalized mine shift budget");
	push_decision(L, *decision);
	return 1;
}
