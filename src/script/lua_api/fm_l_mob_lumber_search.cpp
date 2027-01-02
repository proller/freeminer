// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace
{
bool numberField(lua_State *L, int table, const char *name, lua_Number *value)
{
	lua_getfield(L, table, name);
	const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
	if (valid)
		*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid;
}

bool insideVillage(lua_State *L, int api, int village, int position)
{
	lua_getfield(L, api, "inside_village");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, village);
	lua_pushvalue(L, position);
	lua_call(L, 2, 1);
	const bool inside = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (inside)
		return true;

	lua_Number x = 0;
	lua_Number y = 0;
	lua_Number z = 0;
	if (!numberField(L, position, "x", &x) || !numberField(L, position, "y", &y) ||
			!numberField(L, position, "z", &z))
		return false;
	for (const char *anchor_name : {"meeting", "stockpile"}) {
		lua_getfield(L, village, anchor_name);
		if (lua_istable(L, -1)) {
			const int anchor = lua_gettop(L);
			lua_Number ax = 0;
			lua_Number ay = 0;
			lua_Number az = 0;
			if (numberField(L, anchor, "x", &ax) && numberField(L, anchor, "y", &ay) &&
					numberField(L, anchor, "z", &az)) {
				const lua_Number dx = x - ax;
				const lua_Number dz = z - az;
				if (dx * dx + dz * dz <= 48 * 48 && std::abs(y - ay) <= 12) {
					lua_pop(L, 1);
					return true;
				}
			}
		}
		lua_pop(L, 1);
	}
	return false;
}

int lumberConstructionClear(lua_State *L)
{
	luaL_checkstack(L, 16, "lumber construction clearance stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushboolean(L, true);
		return 1;
	}
	const int minp = 1;
	const int maxp = 2;
	const int api = lua_upvalueindex(1);
	const int projects = lua_upvalueindex(2);
	lua_Number min_x = 0;
	lua_Number min_y = 0;
	lua_Number min_z = 0;
	lua_Number max_x = 0;
	lua_Number max_y = 0;
	lua_Number max_z = 0;
	if (!numberField(L, minp, "x", &min_x) || !numberField(L, minp, "y", &min_y) ||
			!numberField(L, minp, "z", &min_z) || !numberField(L, maxp, "x", &max_x) ||
			!numberField(L, maxp, "y", &max_y) || !numberField(L, maxp, "z", &max_z)) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushnil(L);
	while (lua_next(L, projects)) {
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int project = lua_gettop(L);
		lua_getfield(L, project, "complete");
		const bool complete = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, project, "origin");
		if (complete || !lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pop(L, 1);
			continue;
		}
		const int origin = lua_gettop(L);
		lua_Number origin_x = 0;
		lua_Number origin_y = 0;
		lua_Number origin_z = 0;
		const bool has_origin = numberField(L, origin, "x", &origin_x) &&
								numberField(L, origin, "y", &origin_y) &&
								numberField(L, origin, "z", &origin_z);
		lua_pop(L, 1);
		if (!has_origin) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, api, "get_template_bounds");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, project, "template");
		lua_getfield(L, project, "rotation");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushinteger(L, 0);
		}
		lua_getfield(L, project, "template_definition");
		lua_call(L, 3, 1);
		if (lua_istable(L, -1)) {
			const int bounds = lua_gettop(L);
			lua_Number bound_min_x = 0;
			lua_Number bound_min_y = 0;
			lua_Number bound_min_z = 0;
			lua_Number bound_max_x = 0;
			lua_Number bound_max_y = 0;
			lua_Number bound_max_z = 0;
			const bool valid = numberField(L, bounds, "min_x", &bound_min_x) &&
							   numberField(L, bounds, "min_y", &bound_min_y) &&
							   numberField(L, bounds, "min_z", &bound_min_z) &&
							   numberField(L, bounds, "max_x", &bound_max_x) &&
							   numberField(L, bounds, "max_y", &bound_max_y) &&
							   numberField(L, bounds, "max_z", &bound_max_z);
			if (valid && min_x <= origin_x + bound_max_x + 2 &&
					max_x >= origin_x + bound_min_x - 2 &&
					min_y <= origin_y + bound_max_y &&
					max_y >= origin_y + bound_min_y - 1 &&
					min_z <= origin_z + bound_max_z + 2 &&
					max_z >= origin_z + bound_min_z - 2) {
				lua_pushboolean(L, false);
				return 1;
			}
		}
		lua_pop(L, 1); // Template bounds.
		lua_pop(L, 1); // Project.
	}
	lua_pushboolean(L, true);
	return 1;
}

void pushCopy(lua_State *L, int copy_function, int value)
{
	lua_pushvalue(L, copy_function);
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
}

bool callApi(lua_State *L, int api, const char *name, const int *arguments,
		std::size_t argument_count, int results)
{
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	for (std::size_t index = 0; index < argument_count; ++index)
		lua_pushvalue(L, arguments[index]);
	lua_call(L, static_cast<int>(argument_count), results);
	return true;
}

bool callApi(lua_State *L, int api, const char *name,
		std::initializer_list<int> arguments, int results)
{
	return callApi(L, api, name, arguments.begin(), arguments.size(), results);
}

void logLumberEvent(lua_State *L, const std::string &message)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_getfield(L, -1, "log");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_pushliteral(L, "action");
	lua_pushlstring(L, message.data(), message.size());
	lua_call(L, 2, 0);
}

void setTarget(lua_State *L, int targets, const std::string &name, lua_Number base)
{
	lua_createtable(L, 0, 2);
	lua_pushnumber(L, base);
	lua_setfield(L, -2, "base");
	lua_pushinteger(L, 0);
	lua_setfield(L, -2, "per_resident");
	lua_setfield(L, targets, name.c_str());
}

bool sameNumberField(lua_State *L, int left, int right, const char *name)
{
	lua_Number left_value = 0;
	lua_Number right_value = 0;
	return numberField(L, left, name, &left_value) &&
		   numberField(L, right, name, &right_value) && left_value == right_value;
}

bool areaMatchesColumn(lua_State *L, int area, int candidate)
{
	lua_getfield(L, area, "kind");
	const bool wood = lua_type(L, -1) == LUA_TSTRING &&
					  std::string_view(lua_tostring(L, -1)) == "wood";
	lua_pop(L, 1);
	if (!wood)
		return false;
	lua_getfield(L, area, "min");
	const int area_min = lua_gettop(L);
	lua_getfield(L, area, "max");
	const int area_max = lua_gettop(L);
	lua_getfield(L, candidate, "min");
	const int candidate_min = lua_gettop(L);
	lua_getfield(L, candidate, "max");
	const int candidate_max = lua_gettop(L);
	const bool same_column = lua_istable(L, area_min) && lua_istable(L, area_max) &&
							 lua_istable(L, candidate_min) &&
							 lua_istable(L, candidate_max) &&
							 sameNumberField(L, area_min, candidate_min, "x") &&
							 sameNumberField(L, area_max, candidate_max, "x") &&
							 sameNumberField(L, area_min, candidate_min, "z") &&
							 sameNumberField(L, area_max, candidate_max, "z");
	lua_Number area_min_y = 0;
	lua_Number area_max_y = 0;
	lua_Number candidate_min_y = 0;
	const bool contains_base =
			same_column && numberField(L, area_min, "y", &area_min_y) &&
			numberField(L, area_max, "y", &area_max_y) &&
			numberField(L, candidate_min, "y", &candidate_min_y) &&
			candidate_min_y >= area_min_y && candidate_min_y <= area_max_y;
	lua_pop(L, 4);
	return contains_base;
}

bool boxesOverlap(lua_State *L, int left_min, int left_max, int right_min, int right_max)
{
	lua_Number lmin_x = 0;
	lua_Number lmin_y = 0;
	lua_Number lmin_z = 0;
	lua_Number lmax_x = 0;
	lua_Number lmax_y = 0;
	lua_Number lmax_z = 0;
	lua_Number rmin_x = 0;
	lua_Number rmin_y = 0;
	lua_Number rmin_z = 0;
	lua_Number rmax_x = 0;
	lua_Number rmax_y = 0;
	lua_Number rmax_z = 0;
	if (!numberField(L, left_min, "x", &lmin_x) ||
			!numberField(L, left_min, "y", &lmin_y) ||
			!numberField(L, left_min, "z", &lmin_z) ||
			!numberField(L, left_max, "x", &lmax_x) ||
			!numberField(L, left_max, "y", &lmax_y) ||
			!numberField(L, left_max, "z", &lmax_z) ||
			!numberField(L, right_min, "x", &rmin_x) ||
			!numberField(L, right_min, "y", &rmin_y) ||
			!numberField(L, right_min, "z", &rmin_z) ||
			!numberField(L, right_max, "x", &rmax_x) ||
			!numberField(L, right_max, "y", &rmax_y) ||
			!numberField(L, right_max, "z", &rmax_z))
		return false;
	return lmin_x <= rmax_x && lmax_x >= rmin_x && lmin_y <= rmax_y && lmax_y >= rmin_y &&
		   lmin_z <= rmax_z && lmax_z >= rmin_z;
}

std::string valueString(lua_State *L, int value)
{
	if (lua_type(L, value) == LUA_TSTRING)
		return lua_tostring(L, value);
	if (lua_isnumber(L, value))
		return std::to_string(lua_tonumber(L, value));
	if (lua_isboolean(L, value))
		return lua_toboolean(L, value) ? "true" : "false";
	return "";
}

std::string positionText(lua_State *L, int position)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return "unknown";
	}
	lua_getfield(L, -1, "pos_to_string");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return "unknown";
	}
	lua_pushvalue(L, position);
	lua_call(L, 1, 1);
	const std::string result =
			lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "unknown";
	lua_pop(L, 1);
	return result;
}

void pushAbovePosition(lua_State *L, int position)
{
	lua_Number x = 0;
	lua_Number y = 0;
	lua_Number z = 0;
	numberField(L, position, "x", &x);
	numberField(L, position, "y", &y);
	numberField(L, position, "z", &z);
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y + 1);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

struct MatchSortKey
{
	lua_Integer index = 0;
	lua_Number y = 0;
	lua_Number x = 0;
	lua_Number z = 0;
};

void sortLumberMatches(lua_State *L, int survey)
{
	lua_getfield(L, survey, "matches");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	const int matches = lua_gettop(L);
	std::vector<MatchSortKey> order;
	for (std::size_t index = 1, count = lua_objlen(L, matches); index <= count; ++index) {
		lua_rawgeti(L, matches, static_cast<lua_Integer>(index));
		MatchSortKey key;
		key.index = static_cast<lua_Integer>(index);
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "pos");
			if (lua_istable(L, -1)) {
				numberField(L, -1, "x", &key.x);
				numberField(L, -1, "y", &key.y);
				numberField(L, -1, "z", &key.z);
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		order.push_back(key);
	}
	std::stable_sort(order.begin(), order.end(),
			[](const MatchSortKey &left, const MatchSortKey &right) {
				if (left.y != right.y)
					return left.y > right.y;
				if (left.x != right.x)
					return left.x < right.x;
				return left.z < right.z;
			});
	lua_createtable(L, static_cast<int>(order.size()), 0);
	const int sorted = lua_gettop(L);
	for (std::size_t index = 0; index < order.size(); ++index) {
		lua_rawgeti(L, matches, order[index].index);
		lua_rawseti(L, sorted, static_cast<lua_Integer>(index + 1));
	}
	lua_pushvalue(L, sorted);
	lua_setfield(L, survey, "matches");
	lua_pop(L, 2);
}
} // namespace

int ModApiFmMob::l_native_mob_lumber_auto_candidate(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checkstack(L, 24, "lumber site search stack");
	const int api = 1;
	const int village = 2;
	const int tree = 3;
	lua_getfield(L, village, "projects");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int projects = lua_gettop(L);
	lua_getfield(L, api, "find_auto_woodlot");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, village, "meeting");
	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	lua_pushvalue(L, tree);
	lua_pushboolean(L, true);
	lua_pushvalue(L, api);
	lua_pushvalue(L, projects);
	lua_pushcclosure(L, lumberConstructionClear, 2);
	lua_call(L, 5, 1);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int candidate = lua_gettop(L);
	lua_getfield(L, candidate, "item");
	const bool item_matches = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, tree);
	lua_pop(L, 1);
	lua_getfield(L, candidate, "sapling");
	const bool has_sapling = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	lua_getfield(L, candidate, "min");
	const int minp = lua_gettop(L);
	lua_getfield(L, candidate, "max");
	const int maxp = lua_gettop(L);
	const bool in_range = lua_istable(L, minp) && lua_istable(L, maxp) &&
						  insideVillage(L, api, village, minp) &&
						  insideVillage(L, api, village, maxp);
	if (!item_matches || !has_sapling || !in_range) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, candidate);
	return 1;
}

int ModApiFmMob::l_native_mob_lumber_accept_candidate(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_isfunction(L, 2) || !lua_istable(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING || lua_type(L, 5) != LUA_TSTRING ||
			!lua_istable(L, 6)) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 32, "lumber candidate acceptance stack");
	const int api = 1;
	const int copy = 2;
	const int village = 3;
	const int village_id = 4;
	const int tree = 5;
	const int candidate = 6;
	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = lua_gettop(L);
	lua_getfield(L, candidate, "sapling");
	const int sapling = lua_gettop(L);
	lua_getfield(L, candidate, "plant_pos");
	const int planting_pos = lua_gettop(L);
	if (!lua_isnil(L, planting_pos)) {
		const int args[] = {village_id, actor, sapling};
		if (!callApi(L, api, "find_unreserved_stockpile_slot", args, 3, 1) ||
				!lua_toboolean(L, -1)) {
			if (lua_gettop(L) > planting_pos)
				lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "resource_areas");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int original_areas = lua_gettop(L);
	pushCopy(L, copy, original_areas);
	const int areas = lua_gettop(L);
	for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count; ++index) {
		lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int area = lua_gettop(L);
		if (areaMatchesColumn(L, area, candidate)) {
			lua_getfield(L, area, "min");
			const int area_min = lua_gettop(L);
			lua_getfield(L, area, "max");
			const int area_max = lua_gettop(L);
			lua_getfield(L, candidate, "min");
			const int candidate_min = lua_gettop(L);
			lua_getfield(L, candidate, "max");
			const int candidate_max = lua_gettop(L);
			lua_Number min_y = 0;
			lua_Number max_y = 0;
			lua_Number candidate_min_y = 0;
			lua_Number candidate_max_y = 0;
			const bool valid = numberField(L, area_min, "y", &min_y) &&
							   numberField(L, area_max, "y", &max_y) &&
							   numberField(L, candidate_min, "y", &candidate_min_y) &&
							   numberField(L, candidate_max, "y", &candidate_max_y);
			if (valid) {
				lua_pushnumber(L, std::min(min_y, candidate_min_y));
				lua_setfield(L, area_min, "y");
				lua_pushnumber(L, std::max(max_y, candidate_max_y));
				lua_setfield(L, area_max, "y");
			}
			lua_settop(L, area);
			if (!valid) {
				lua_pushboolean(L, false);
				return 1;
			}
			const int args[] = {village_id, areas};
			const bool saved = callApi(L, api, "set_resource_areas", args, 2, 1) &&
							   lua_toboolean(L, -1);
			if (lua_gettop(L) > area)
				lua_pop(L, 1);
			lua_pushboolean(L, saved);
			return 1;
		}
		lua_pop(L, 1);
	}
	for (std::size_t index = 1, count = lua_objlen(L, original_areas); index <= count;
			++index) {
		lua_rawgeti(L, original_areas, static_cast<lua_Integer>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int area = lua_gettop(L);
		lua_getfield(L, area, "min");
		const int area_min = lua_gettop(L);
		lua_getfield(L, area, "max");
		const int area_max = lua_gettop(L);
		lua_getfield(L, candidate, "min");
		const int candidate_min = lua_gettop(L);
		lua_getfield(L, candidate, "max");
		const int candidate_max = lua_gettop(L);
		const bool overlap =
				lua_istable(L, area_min) && lua_istable(L, area_max) &&
				lua_istable(L, candidate_min) && lua_istable(L, candidate_max) &&
				boxesOverlap(L, candidate_min, candidate_max, area_min, area_max);
		lua_settop(L, area - 1);
		if (overlap) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	int suffix = 1;
	std::string area_id = "auto_woodlot";
	for (;;) {
		lua_pushvalue(L, village);
		lua_pushlstring(L, area_id.data(), area_id.size());
		const int area_lookup_args[] = {lua_gettop(L) - 1, lua_gettop(L)};
		if (!callApi(L, api, "area_for", area_lookup_args, 2, 1)) {
			lua_pop(L, 2);
			break;
		}
		const bool exists = lua_toboolean(L, -1) != 0;
		lua_pop(L, 3);
		if (!exists)
			break;
		++suffix;
		area_id = "auto_woodlot_" + std::to_string(suffix);
	}
	lua_pushlstring(L, area_id.data(), area_id.size());
	const int area_id_value = lua_gettop(L);
	pushCopy(L, copy, candidate);
	const int registered_candidate = lua_gettop(L);
	lua_pushvalue(L, area_id_value);
	lua_setfield(L, registered_candidate, "id");
	lua_pushnil(L);
	lua_setfield(L, registered_candidate, "plant_pos");
	lua_pushvalue(L, registered_candidate);
	lua_rawseti(L, areas, static_cast<lua_Integer>(lua_objlen(L, areas) + 1));
	const int set_area_args[] = {village_id, areas};
	if (!callApi(L, api, "set_resource_areas", set_area_args, 2, 1) ||
			!lua_toboolean(L, -1)) {
		if (lua_gettop(L) > areas)
			lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	lua_getfield(L, village, "stock_targets");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int old_targets = lua_gettop(L);
	pushCopy(L, copy, old_targets);
	const int targets = lua_gettop(L);
	std::size_t tree_length = 0;
	const char *tree_data = lua_tolstring(L, tree, &tree_length);
	setTarget(L, targets, std::string(tree_data, tree_length), 4);
	const int sapling_slot_args[] = {village_id, actor, sapling};
	if (callApi(L, api, "find_unreserved_stockpile_slot", sapling_slot_args, 3, 1)) {
		const bool has_sapling = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (has_sapling) {
			std::size_t sapling_length = 0;
			const char *sapling_data = lua_tolstring(L, sapling, &sapling_length);
			setTarget(L, targets, std::string(sapling_data, sapling_length), 2);
		}
	}
	const int set_target_args[] = {village_id, targets};
	if (!callApi(L, api, "set_stock_targets", set_target_args, 2, 1) ||
			!lua_toboolean(L, -1)) {
		if (lua_gettop(L) > targets)
			lua_pop(L, 1);
		const int rollback_args[] = {village_id, original_areas};
		callApi(L, api, "set_resource_areas", rollback_args, 2, 1);
		if (lua_gettop(L) > targets)
			lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	if (!lua_isnil(L, planting_pos)) {
		lua_getfield(L, village, "residents");
		std::string resident_id;
		if (lua_istable(L, -1)) {
			const int residents = lua_gettop(L);
			lua_pushnil(L);
			while (lua_next(L, residents)) {
				if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
					lua_getfield(L, -1, "role");
					const bool is_lumberjack =
							lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "lumberjack";
					lua_pop(L, 1);
					if (is_lumberjack) {
						const std::string key(lua_tostring(L, -2));
						if (resident_id.empty() || key < resident_id)
							resident_id = key;
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		lua_pushlstring(L, resident_id.data(), resident_id.size());
		const int resident = lua_gettop(L);
		const int queue_args[] = {
				village_id, actor, planting_pos, sapling, area_id_value, resident};
		const bool queue_available = callApi(L, api, "queue_seed_task", queue_args, 6, 2);
		const bool queued = queue_available && !lua_isnil(L, -2);
		if (!queued) {
			const char *reason = queue_available && lua_type(L, -1) == LUA_TSTRING
										 ? lua_tostring(L, -1)
										 : "seed queue unavailable";
			const char *village_text = lua_tostring(L, village_id);
			logLumberEvent(
					L, std::string("[fm_villagers] event=woodlot_plant_wait village=") +
							   (village_text ? village_text : "") + " reason=" + reason);
			if (queue_available)
				lua_pop(L, 2);
			const int rollback_area_args[] = {village_id, original_areas};
			callApi(L, api, "set_resource_areas", rollback_area_args, 2, 1);
			if (lua_gettop(L) > resident)
				lua_pop(L, 1);
			const int rollback_target_args[] = {village_id, old_targets};
			callApi(L, api, "set_stock_targets", rollback_target_args, 2, 1);
			if (lua_gettop(L) > resident)
				lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		const char *village_text = lua_tostring(L, village_id);
		const char *job_text = lua_tostring(L, -2);
		const char *resident_text = lua_tostring(L, resident);
		logLumberEvent(
				L, std::string("[fm_villagers] event=woodlot_plant_queued village=") +
						   (village_text ? village_text : "") +
						   " job=" + (job_text ? job_text : "") + " resident=" +
						   (resident_text ? resident_text : "") + " sapling=" +
						   (lua_tostring(L, sapling) ? lua_tostring(L, sapling) : ""));
		lua_pop(L, 2);
	}
	lua_pushboolean(L, true);
	lua_pushvalue(L, area_id_value);
	return 2;
}

int ModApiFmMob::l_native_mob_lumber_queue_match(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_istable(L, 6) ||
			lua_type(L, 7) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checkstack(L, 20, "lumber survey match queue stack");
	const int api = 1;
	const int village_id = 2;
	const int area = 3;
	const int match = 4;
	const int trunks = 5;
	const int production_tools = 6;
	const int plank = 7;
	lua_getfield(L, match, "name");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int item = lua_gettop(L);
	lua_getfield(L, match, "pos");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		lua_pushnil(L);
		return 1;
	}
	const int position = lua_gettop(L);
	lua_getfield(L, area, "actor");
	const int actor = lua_gettop(L);
	lua_getfield(L, trunks, lua_tostring(L, item));
	const int sapling = lua_gettop(L);
	const int reserve_args[] = {village_id, actor, sapling};
	const bool reserved = callApi(L, api, "reserve_before_harvest", reserve_args, 3, 1) &&
						  lua_toboolean(L, -1) != 0;
	if (lua_gettop(L) > sapling)
		lua_pop(L, 1);
	if (reserved) {
		lua_getfield(L, area, "id");
		const int area_id = lua_gettop(L);
		lua_getfield(L, api, "queue_tree");
		bool queue_available = lua_isfunction(L, -1);
		if (queue_available) {
			lua_pushvalue(L, village_id);
			lua_pushvalue(L, area_id);
			lua_pushvalue(L, position);
			lua_pushboolean(L, true);
			lua_call(L, 4, 2);
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "tree queue unavailable");
		}
		const bool queued = !lua_isnil(L, -2);
		if (!queued) {
			const char *reason =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "unknown";
			logLumberEvent(L, "[fm_villagers] event=lumber_queue_failed village=" +
									  valueString(L, village_id) + " pos=" +
									  positionText(L, position) + " reason=" + reason);
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const int job = lua_gettop(L) - 1;
		lua_getfield(L, production_tools, "connect_lumber_chain");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, village_id);
			lua_pushvalue(L, actor);
			lua_pushvalue(L, item);
			lua_pushvalue(L, plank);
			lua_pushvalue(L, job);
			lua_call(L, 5, 0);
		} else {
			lua_pop(L, 1);
		}
		lua_pushvalue(L, job);
		return 1;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_node_or_nil");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	pushAbovePosition(L, position);
	lua_call(L, 1, 1);
	const int above = lua_gettop(L);
	bool exposed = false;
	if (lua_istable(L, above)) {
		lua_getfield(L, above, "name");
		exposed = lua_type(L, -1) == LUA_TSTRING && !lua_equal(L, -1, item);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	if (!exposed) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, api, "find_standing");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, position);
	lua_pushvalue(L, actor);
	lua_pushinteger(L, 2);
	lua_call(L, 3, 1);
	const int standing = lua_gettop(L);
	if (lua_isnil(L, standing)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, area, "id");
	const int area_id = lua_gettop(L);
	lua_getfield(L, api, "queue_gather");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, area_id);
	lua_pushvalue(L, position);
	lua_pushvalue(L, standing);
	lua_pushvalue(L, item);
	lua_pushboolean(L, true);
	lua_pushvalue(L, item);
	lua_call(L, 7, 1);
	if (lua_isnil(L, -1))
		return 1;
	const int job = lua_gettop(L);
	lua_getfield(L, production_tools, "connect_lumber_chain");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, actor);
		lua_pushvalue(L, item);
		lua_pushvalue(L, plank);
		lua_pushvalue(L, job);
		lua_call(L, 5, 0);
	} else {
		lua_pop(L, 1);
	}
	lua_pushvalue(L, job);
	return 1;
}

int ModApiFmMob::l_native_mob_lumber_area_survey(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_istable(L, 6) ||
			!lua_isnumber(L, 7) || !std::isfinite(lua_tonumber(L, 7))) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checkstack(L, 24, "lumber area survey stack");
	const int api = 1;
	const int village_id = 2;
	const int area = 3;
	const int needed = 4;
	const int state = 5;
	const int timers = 6;
	const lua_Number now = lua_tonumber(L, 7);
	lua_newtable(L);
	const int result = lua_gettop(L);
	std::vector<std::string> names;
	lua_pushnil(L);
	while (lua_next(L, needed)) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_toboolean(L, -1))
			names.emplace_back(lua_tostring(L, -2));
		lua_pop(L, 1);
	}
	std::sort(names.begin(), names.end());
	if (names.empty()) {
		lua_pushboolean(L, true);
		lua_setfield(L, result, "complete");
		lua_pushboolean(L, true);
		lua_setfield(L, result, "empty");
		lua_pushnil(L);
		lua_setfield(L, result, "survey");
		lua_pushvalue(L, result);
		return 1;
	}
	lua_getfield(L, area, "id");
	const int area_id = lua_gettop(L);
	lua_getfield(L, state, "cursor");
	const lua_Number cursor = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	lua_createtable(L, static_cast<int>(names.size()), 0);
	const int name_list = lua_gettop(L);
	for (std::size_t index = 0; index < names.size(); ++index) {
		lua_pushlstring(L, names[index].data(), names[index].size());
		lua_rawseti(L, name_list, static_cast<lua_Integer>(index + 1));
	}
	lua_getfield(L, api, "survey_resource_area");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "survey API unavailable");
	} else {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, area_id);
		lua_pushvalue(L, name_list);
		lua_pushnumber(L, cursor);
		lua_pushinteger(L, 32);
		lua_call(L, 5, 2);
	}
	const int survey = lua_gettop(L) - 1;
	const int survey_error = lua_gettop(L);
	const bool has_survey = lua_istable(L, survey);
	bool complete = false;
	bool empty = true;
	if (has_survey) {
		sortLumberMatches(L, survey);
		lua_getfield(L, survey, "next_cursor");
		complete = lua_isnil(L, -1) || !lua_toboolean(L, -1);
		if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushinteger(L, 0);
		} else {
			lua_Number next_cursor = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
			lua_pop(L, 1);
			lua_pushnumber(L, next_cursor);
		}
		lua_setfield(L, state, "cursor");
		lua_getfield(L, survey, "matches");
		empty = !lua_istable(L, -1) || lua_objlen(L, -1) == 0;
		lua_pop(L, 1);
	}
	lua_pushboolean(L, complete);
	lua_setfield(L, result, "complete");
	lua_pushboolean(L, empty);
	lua_setfield(L, result, "empty");
	lua_pushvalue(L, survey);
	lua_setfield(L, result, "survey");
	lua_pushvalue(L, survey_error);
	lua_setfield(L, result, "error");
	const std::string area_name = valueString(L, area_id);
	const std::string log_key = valueString(L, village_id) + ":" + area_name;
	lua_getfield(L, timers, log_key.c_str());
	const lua_Number next_log = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	if (now >= next_log) {
		lua_pushnumber(L, now + 60);
		lua_setfield(L, timers, log_key.c_str());
		std::string error = "nil";
		if (lua_type(L, survey_error) == LUA_TSTRING || lua_isnumber(L, survey_error))
			error = valueString(L, survey_error);
		else if (lua_isboolean(L, survey_error))
			error = lua_toboolean(L, survey_error) ? "true" : "false";
		std::string message = "[fm_villagers] event=lumber_survey village=" +
							  valueString(L, village_id) + " area=" + area_name +
							  " matches=";
		if (!has_survey) {
			message += "nil";
		} else {
			lua_getfield(L, survey, "matches");
			message += std::to_string(lua_istable(L, -1) ? lua_objlen(L, -1) : 0);
			lua_pop(L, 1);
		}
		message += " cursor=" + std::to_string(cursor) + " error=" + error;
		logLumberEvent(L, message);
	}
	lua_pushvalue(L, result);
	return 1;
}
