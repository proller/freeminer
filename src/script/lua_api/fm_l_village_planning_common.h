#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "common/c_converter.h"
#include "common/c_content.h"
#include "lua_api/l_internal.h"
#include "map.h"
#include "mapnode.h"
#include "nodedef.h"
#include "server/fm_village_planning.h"
#include "server/fm_village_core.h"
#include "serverenvironment.h"

namespace
{
using fm_village_planning::MaterialPlan;
using fm_village_planning::MaterialStep;
using fm_village_planning::PadColumn;
using fm_village_planning::PadPlan;

int invalid_goal_plan(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}

bool read_string(lua_State *L, int table, const char *field, std::string *value)
{
	lua_getfield(L, table, field);
	const bool valid = lua_type(L, -1) == LUA_TSTRING;
	if (valid)
		*value = lua_tostring(L, -1);
	lua_pop(L, 1);
	return valid;
}

int absolute_index(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

double number_field(lua_State *L, int table, const char *field)
{
	lua_getfield(L, absolute_index(L, table), field);
	const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	return value;
}

int push_registry_table(lua_State *L, const char *name)
{
	lua_getfield(L, LUA_REGISTRYINDEX, name);
	if (lua_istable(L, -1))
		return absolute_index(L, -1);
	lua_pop(L, 1);
	lua_newtable(L);
	lua_pushvalue(L, -1);
	lua_setfield(L, LUA_REGISTRYINDEX, name);
	return absolute_index(L, -1);
}

std::string village_scan_key(lua_State *L, int center, int actor, int species)
{
	center = absolute_index(L, center);
	actor = absolute_index(L, actor);
	const char *actor_name = lua_tostring(L, actor);
	std::string key = actor_name ? actor_name : "";
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, center, axis);
		key.push_back(':');
		const char *value = lua_tostring(L, -1);
		if (value)
			key += value;
		lua_pop(L, 1);
	}
	if (species > 0) {
		species = absolute_index(L, species);
		const char *species_name = lua_tostring(L, species);
		key.push_back(':');
		if (species_name)
			key += species_name;
	}
	return key;
}

void push_auto_woodlot_area(lua_State *L, int actor, int base, int length, int tree,
		int sapling, bool planted)
{
	actor = absolute_index(L, actor);
	base = absolute_index(L, base);
	tree = absolute_index(L, tree);
	sapling = absolute_index(L, sapling);
	lua_createtable(L, 0, planted ? 7 : 6);
	lua_pushliteral(L, "woodlot");
	lua_setfield(L, -2, "id");
	lua_pushliteral(L, "wood");
	lua_setfield(L, -2, "kind");
	lua_pushvalue(L, actor);
	lua_setfield(L, -2, "actor");
	lua_pushvalue(L, base);
	lua_setfield(L, -2, "min");
	lua_getfield(L, base, "x");
	const double x = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, base, "y");
	const double y = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, base, "z");
	const double z = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y + length - 1);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
	lua_setfield(L, -2, "max");
	lua_pushvalue(L, tree);
	lua_setfield(L, -2, "item");
	lua_pushvalue(L, sapling);
	lua_setfield(L, -2, "sapling");
	if (planted) {
		lua_pushvalue(L, base);
		lua_setfield(L, -2, "plant_pos");
	}
}

bool natural_ground(const ContentFeatures &definition)
{
	return definition.walkable && definition.liquid_type == LIQUID_NONE &&
		   definition.damage_per_second == 0 &&
		   itemgroup_get(definition.groups, "falling_node") == 0 &&
		   (itemgroup_get(definition.groups, "soil") > 0 ||
				   itemgroup_get(definition.groups, "cracky") > 0 ||
				   itemgroup_get(definition.groups, "crumbly") > 0 ||
				   itemgroup_get(definition.groups, "sand") > 0);
}

bool liquid_near(Map &map, const NodeDefManager *ndef, const v3pos_t &pos)
{
	static constexpr std::array<std::array<pos_t, 2>, 8> offsets{{{{1, 0}}, {{-1, 0}},
			{{0, 1}}, {{0, -1}}, {{1, 1}}, {{1, -1}}, {{-1, 1}}, {{-1, -1}}}};
	const MapNode center = map.getNodeTry(pos);
	if (center.getContent() == CONTENT_IGNORE || ndef->get(center).isLiquid())
		return true;
	for (const auto &offset : offsets) {
		const MapNode neighbor = map.getNodeTry(pos + v3pos_t(offset[0], 0, offset[1]));
		if (neighbor.getContent() == CONTENT_IGNORE || ndef->get(neighbor).isLiquid())
			return true;
	}
	return false;
}

void push_material_plan(lua_State *L, const MaterialPlan &plan)
{
	lua_createtable(L, static_cast<int>(plan.items.size()), 3);
	lua_pushboolean(L, plan.complete);
	lua_setfield(L, -2, "complete");
	lua_pushlstring(L, plan.blocker.data(), plan.blocker.size());
	lua_setfield(L, -2, "blocker");
	lua_createtable(L, static_cast<int>(plan.items.size()), 0);
	for (std::size_t i = 0; i < plan.items.size(); ++i) {
		lua_pushlstring(L, plan.items[i].data(), plan.items[i].size());
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
	lua_setfield(L, -2, "items");
	lua_createtable(L, 0, static_cast<int>(plan.bill.size()));
	for (const auto &[item, count] : plan.bill) {
		lua_pushinteger(L, count);
		lua_setfield(L, -2, item.c_str());
	}
	lua_setfield(L, -2, "bill");
}

void push_pad_plan(lua_State *L, const PadPlan &plan)
{
	lua_createtable(L, 0, 6);
	push_v3pos(L, plan.origin);
	lua_setfield(L, -2, "origin");
	lua_pushinteger(L, plan.grade);
	lua_setfield(L, -2, "grade");
	lua_pushinteger(L, plan.edits);
	lua_setfield(L, -2, "edits");
	lua_pushinteger(L, plan.score);
	lua_setfield(L, -2, "score");
	lua_createtable(L, static_cast<int>(plan.cuts.size()), 0);
	for (std::size_t i = 0; i < plan.cuts.size(); ++i) {
		const auto &cut = plan.cuts[i];
		lua_createtable(L, 0, 2);
		push_v3pos(L, cut.pos);
		lua_setfield(L, -2, "pos");
		lua_createtable(L, 0, 2);
		lua_pushlstring(L, cut.node_name.data(), cut.node_name.size());
		lua_setfield(L, -2, "name");
		lua_pushinteger(L, cut.param2);
		lua_setfield(L, -2, "param2");
		lua_setfield(L, -2, "expected");
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
	lua_setfield(L, -2, "cuts");
	lua_createtable(L, static_cast<int>(plan.fills.size()), 0);
	for (std::size_t i = 0; i < plan.fills.size(); ++i) {
		push_v3pos(L, plan.fills[i]);
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
	lua_setfield(L, -2, "fills");
	lua_createtable(L, static_cast<int>(plan.retained_supports.size()), 0);
	for (std::size_t i = 0; i < plan.retained_supports.size(); ++i) {
		push_v3pos(L, plan.retained_supports[i]);
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
	lua_setfield(L, -2, "retained_supports");
}
} // namespace
