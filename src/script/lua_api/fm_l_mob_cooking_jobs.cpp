// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <array>
#include <string>
#include <string_view>

namespace
{
constexpr std::array<const char *, 8> return_fuel_fields = {
		"actor", "expected", "id", "item", "pending", "phase", "resident", "work_pos"};

bool pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	return lua_isfunction(L, -1);
}

bool callCore(lua_State *L, const char *name, int arguments, int results)
{
	if (!pushCoreFunction(L, name)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

bool callApi(lua_State *L, int api, const char *name, int arguments, int results)
{
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

void pushResult(lua_State *L, const char *value)
{
	lua_pushstring(L, value);
}

bool positionEqual(lua_State *L, int first, int second)
{
	if (!lua_istable(L, first) || !lua_istable(L, second))
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, first, axis);
		lua_getfield(L, second, axis);
		const bool equal = lua_isnumber(L, -2) && lua_isnumber(L, -1) &&
						   lua_tonumber(L, -2) == lua_tonumber(L, -1);
		lua_pop(L, 2);
		if (!equal)
			return false;
	}
	return true;
}

bool fieldEqual(
		lua_State *L, int first, const char *field, int second, const char *other_field)
{
	lua_getfield(L, first, field);
	lua_getfield(L, second, other_field);
	const bool equal = lua_equal(L, -2, -1) != 0;
	lua_pop(L, 2);
	return equal;
}

int l_cookStandingCandidate(lua_State *L)
{
	const int base = lua_gettop(L);
	const int api = lua_upvalueindex(1);
	const int work = lua_upvalueindex(2);
	const int old = lua_upvalueindex(3);
	if (!lua_istable(L, 1) || positionEqual(L, 1, old)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "");
	if (!callCore(L, "is_protected", 2, 1) || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, work);
	if (!callApi(L, api, "line_to_node_clear", 2, 1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const bool clear = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	lua_pushboolean(L, clear);
	return 1;
}

bool residentCarryEmpty(lua_State *L, int resident)
{
	lua_getfield(L, resident, "carried");
	const bool empty = lua_isnil(L, -1) ||
					   (lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0) ||
					   (lua_isboolean(L, -1) && !lua_toboolean(L, -1));
	lua_pop(L, 1);
	return empty;
}

bool inventoryStackString(
		lua_State *L, int inventory, const char *list, int index, std::string *value)
{
	const int base = lua_gettop(L);
	lua_getfield(L, inventory, "get_stack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, inventory);
	lua_pushstring(L, list);
	lua_pushinteger(L, index);
	lua_call(L, 3, 1);
	lua_getfield(L, -1, "to_string");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, -2);
	lua_call(L, 1, 1);
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return false;
	}
	*value = lua_tostring(L, -1);
	lua_settop(L, base);
	return true;
}

bool furnaceMatches(lua_State *L, int inventory, int expected)
{
	lua_pushvalue(L, inventory);
	lua_pushvalue(L, expected);
	if (!callCore(L, "native_mob_furnace_state_matches", 2, 1))
		return false;
	const bool matches = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return matches;
}

bool atFurnace(lua_State *L, int api, int object, int site)
{
	const int base = lua_gettop(L);
	lua_getfield(L, object, "get_pos");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	const int position = lua_gettop(L);
	if (!lua_istable(L, position)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, site, "pos");
	const int site_position = lua_gettop(L);
	lua_pushvalue(L, position);
	lua_pushvalue(L, site_position);
	lua_pushnumber(L, 2.75);
	const bool has_near = callApi(L, api, "near", 3, 1);
	const bool near = has_near && lua_toboolean(L, -1);
	lua_settop(L, site_position);
	if (!near) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, position);
	lua_pushvalue(L, site_position);
	const bool has_clear = callApi(L, api, "line_to_node_clear", 2, 1);
	const bool clear = has_clear && lua_toboolean(L, -1);
	lua_settop(L, base);
	return clear;
}

bool fetchJob(lua_State *L, int village_id, int lease, int fields)
{
	lua_pushvalue(L, village_id);
	lua_getfield(L, lease, "job_id");
	lua_pushvalue(L, fields);
	return callCore(L, "native_village_store_job_fields", 3, 1);
}

bool fetchResident(lua_State *L, int village_id, int resident_id)
{
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	return callCore(L, "native_village_store_resident", 2, 1);
}

bool setFieldOrFalse(lua_State *L, int job, int updates, const char *field)
{
	lua_getfield(L, job, field);
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
	}
	lua_setfield(L, updates, field);
	return true;
}

void moveToStock(lua_State *L, int api, int village, int job, int object, int village_id)
{
	lua_getfield(L, village, "stockpile");
	const int stockpile = lua_gettop(L);
	if (!lua_istable(L, stockpile)) {
		lua_pop(L, 1);
		return;
	}
	lua_getfield(L, api, "_copy");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		return;
	}
	lua_pushvalue(L, stockpile);
	lua_call(L, 1, 1);
	const int target = lua_gettop(L);
	lua_pushliteral(L, "to_stock");
	lua_setfield(L, job, "phase");
	lua_pushnil(L);
	lua_setfield(L, job, "pending");
	lua_pushvalue(L, target);
	lua_setfield(L, job, "target");

	lua_pushvalue(L, village_id);
	lua_getfield(L, job, "id");
	lua_createtable(L, 0, 8);
	lua_pushliteral(L, "to_stock");
	lua_setfield(L, -2, "phase");
	lua_pushboolean(L, false);
	lua_setfield(L, -2, "pending");
	lua_pushvalue(L, target);
	lua_setfield(L, -2, "target");
	for (const char *field :
			{"return_fuel", "return_fuel_state", "input_item", "fuel_item", "fuel_name"})
		setFieldOrFalse(L, job, lua_gettop(L), field);
	callCore(L, "native_village_store_set_job_fields", 3, 1);
	lua_pop(L, 1);

	lua_pushvalue(L, object);
	lua_pushvalue(L, target);
	lua_pushvalue(L, village_id);
	lua_getfield(L, job, "resident");
	callApi(L, api, "retarget_work", 4, 1);
	lua_settop(L, stockpile - 1);
}
} // namespace

int ModApiFmMob::l_native_mob_refresh_cook_standing(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) ||
			(!lua_istable(L, 3) && !lua_isuserdata(L, 3))) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 32, "cooking standing refresh stack");
	const int base = lua_gettop(L);
	const auto finish = [L, base](bool accepted) {
		lua_settop(L, base);
		lua_pushboolean(L, accepted);
		return 1;
	};
	const int api = 1, travel = 2, object = 3;
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1))
		return finish(false);
	const int travel_job = lua_gettop(L);
	lua_getfield(L, travel_job, "kind");
	const bool is_cook = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "cook";
	lua_pop(L, 1);
	if (!is_cook)
		return finish(false);
	lua_getfield(L, travel, "village");
	const int village_id = lua_gettop(L);
	lua_getfield(L, travel, "resident");
	const int resident_id = lua_gettop(L);
	lua_getfield(L, travel, "token");
	const int token = lua_gettop(L);
	lua_getfield(L, travel_job, "id");
	const int job_id = lua_gettop(L);
	lua_createtable(L, 8, 0);
	const int fields = lua_gettop(L);
	for (const char *name : {"kind", "pending", "work_pos", "resident", "phase", "target",
				 "stock_target", "actor"}) {
		lua_pushstring(L, name);
		lua_rawseti(L, fields, lua_objlen(L, fields) + 1);
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, fields);
	if (!callCore(L, "native_village_store_job_fields", 3, 1) || !lua_istable(L, -1))
		return finish(false);
	const int job = lua_gettop(L);
	lua_getfield(L, job, "pending");
	const bool pending = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, job, "work_pos");
	const int work_position = lua_gettop(L);
	lua_getfield(L, job, "resident");
	const bool assigned = lua_equal(L, -1, resident_id) != 0;
	lua_pop(L, 1);
	if (pending || !lua_istable(L, work_position) || !assigned)
		return finish(false);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, token);
	if (!callApi(L, api, "has_job_lease", 4, 1) || !lua_toboolean(L, -1))
		return finish(false);
	lua_pop(L, 1);
	lua_pushvalue(L, village_id);
	lua_pushliteral(L, "stockpile");
	if (!callCore(L, "native_village_store_field", 2, 1))
		return finish(false);
	const int stockpile = lua_gettop(L);
	lua_pushvalue(L, village_id);
	if (!callApi(L, api, "get_default_furnace", 1, 1) || !lua_istable(L, -1))
		return finish(false);
	const int site = lua_gettop(L);
	lua_getfield(L, site, "pos");
	const int site_position = lua_gettop(L);
	if (!positionEqual(L, site_position, work_position))
		return finish(false);
	lua_getfield(L, object, "get_pos");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	const int origin = lua_gettop(L);
	if (lua_isnil(L, origin) || (lua_isboolean(L, origin) && !lua_toboolean(L, origin)))
		return finish(false);
	lua_getfield(L, job, "phase");
	const bool stock_phase = lua_type(L, -1) == LUA_TSTRING &&
							 (std::string_view(lua_tostring(L, -1)) == "fuel_pickup" ||
									 std::string_view(lua_tostring(L, -1)) == "to_stock");
	const bool supported_phase =
			stock_phase ||
			(lua_type(L, -1) == LUA_TSTRING &&
					(std::string_view(lua_tostring(L, -1)) == "to_input" ||
							std::string_view(lua_tostring(L, -1)) == "to_fuel" ||
							std::string_view(lua_tostring(L, -1)) == "cooking"));
	lua_pop(L, 1);
	if (!supported_phase)
		return finish(false);
	const int work = stock_phase ? stockpile : site_position;
	lua_getfield(L, job, "target");
	const int old_target = lua_gettop(L);
	lua_getfield(L, job, "stock_target");
	const int old_stock_target = lua_gettop(L);
	lua_getfield(L, job, "actor");
	const int actor = lua_gettop(L);
	lua_getfield(L, api, "find_reachable_standing");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, origin);
	lua_pushvalue(L, work);
	lua_pushvalue(L, actor);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushvalue(L, api);
	lua_pushvalue(L, work);
	lua_pushvalue(L, old_target);
	lua_pushcclosure(L, l_cookStandingCandidate, 3);
	lua_pushinteger(L, 1);
	lua_pushinteger(L, 1);
	lua_call(L, 8, 1);
	if (!lua_istable(L, -1))
		return finish(false);
	const int target = lua_gettop(L);
	if (positionEqual(L, target, old_target))
		return finish(false);
	lua_getfield(L, api, "_copy");
	if (!lua_isfunction(L, -1))
		return finish(false);
	lua_pushvalue(L, target);
	lua_call(L, 1, 1);
	const int saved_target = lua_gettop(L);
	lua_createtable(L, 0, stock_phase ? 2 : 1);
	const int updates = lua_gettop(L);
	lua_pushvalue(L, saved_target);
	lua_setfield(L, updates, "target");
	if (stock_phase) {
		lua_getfield(L, api, "_copy");
		if (!lua_isfunction(L, -1))
			return finish(false);
		lua_pushvalue(L, target);
		lua_call(L, 1, 1);
		lua_setfield(L, updates, "stock_target");
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, updates);
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1))
		return finish(false);
	lua_pop(L, 1);
	lua_pushvalue(L, object);
	lua_pushvalue(L, target);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	if (callApi(L, api, "retarget_work", 4, 1) && lua_toboolean(L, -1))
		return finish(true);
	if (lua_gettop(L) > base && lua_isfunction(L, -1))
		lua_pop(L, 1);
	lua_createtable(L, 0, stock_phase ? 2 : 1);
	const int restore = lua_gettop(L);
	if (!lua_isnil(L, old_target)) {
		lua_pushvalue(L, old_target);
		lua_setfield(L, restore, "target");
	}
	if (stock_phase && !lua_isnil(L, old_stock_target)) {
		lua_pushvalue(L, old_stock_target);
		lua_setfield(L, restore, "stock_target");
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, restore);
	callCore(L, "native_village_store_set_job_fields", 3, 1);
	return finish(false);
}

int ModApiFmMob::l_native_mob_register_cooking_return_fuel_handler(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "villager API table expected");
	lua_getfield(L, 1, "register_job_handler");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "villager job-handler registration is unavailable");
	lua_pushliteral(L, "return_fuel");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_return_fuel_job_handler, 1);
	lua_call(L, 2, 0);
	return 0;
}

int ModApiFmMob::l_native_mob_move_cooking_job(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			(!lua_istable(L, 4) && !lua_isuserdata(L, 4)) ||
			lua_type(L, 5) != LUA_TSTRING || !lua_istable(L, 6)) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 20, "cooking job move stack");
	const int api = 1, village = 2, job = 3, object = 4, phase = 5;
	int target = 6;
	if (std::string_view(lua_tostring(L, phase)) == "to_stock") {
		lua_getfield(L, job, "stock_target");
		if (lua_istable(L, -1))
			target = lua_gettop(L);
		else
			lua_pop(L, 1);
	}
	lua_getfield(L, api, "_copy");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, target);
	lua_call(L, 1, 1);
	const int copied_target = lua_gettop(L);
	lua_pushvalue(L, phase);
	lua_setfield(L, job, "phase");
	lua_pushnil(L);
	lua_setfield(L, job, "pending");
	lua_pushvalue(L, copied_target);
	lua_setfield(L, job, "target");
	lua_pushvalue(L, village);
	lua_getfield(L, -1, "id");
	lua_remove(L, -2);
	lua_getfield(L, job, "id");
	lua_createtable(L, 0, 8);
	const int updates = lua_gettop(L);
	lua_pushvalue(L, phase);
	lua_setfield(L, updates, "phase");
	lua_pushboolean(L, false);
	lua_setfield(L, updates, "pending");
	lua_getfield(L, api, "_copy");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, target);
	lua_call(L, 1, 1);
	lua_pushvalue(L, -1);
	lua_setfield(L, updates, "target");
	for (const char *field :
			{"return_fuel", "return_fuel_state", "input_item", "fuel_item", "fuel_name"})
		setFieldOrFalse(L, job, updates, field);
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, object);
	lua_pushvalue(L, target);
	lua_pushvalue(L, 1);
	lua_getfield(L, -1, "id");
	lua_remove(L, -2);
	lua_getfield(L, job, "resident");
	if (!callApi(L, api, "retarget_work", 4, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool retargeted = lua_toboolean(L, -1) != 0;
	lua_pushboolean(L, retargeted);
	return 1;
}

int ModApiFmMob::l_native_mob_return_fuel_job_handler(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (!lua_istable(L, 5) || lua_type(L, 3) != LUA_TSTRING ||
			lua_type(L, 4) != LUA_TSTRING) {
		pushResult(L, "retry");
		return 1;
	}
	luaL_checkstack(L, 40, "native return-fuel job stack");
	const int base = lua_gettop(L);
	const int object = 2, village_id = 3, resident_id = 4, lease = 5;
	lua_pushvalue(L, village_id);
	lua_pushliteral(L, "stockpile");
	if (!callCore(L, "native_village_store_field", 2, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		pushResult(L, "retry");
		return 1;
	}
	lua_createtable(L, 0, 2);
	const int village = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_setfield(L, village, "id");
	lua_pushvalue(L, base + 1);
	lua_setfield(L, village, "stockpile");

	lua_createtable(L, static_cast<int>(return_fuel_fields.size()), 0);
	const int fields = lua_gettop(L);
	for (std::size_t index = 0; index < return_fuel_fields.size(); ++index) {
		lua_pushstring(L, return_fuel_fields[index]);
		lua_rawseti(L, fields, static_cast<lua_Integer>(index + 1));
	}
	if (!fetchJob(L, village_id, lease, fields) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		pushResult(L, "retry");
		return 1;
	}
	const int job = lua_gettop(L);
	if (!fetchResident(L, village_id, resident_id) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		pushResult(L, "retry");
		return 1;
	}
	const int resident = lua_gettop(L);
	lua_getfield(L, job, "resident");
	const bool assigned = lua_equal(L, -1, resident_id) != 0;
	lua_pop(L, 1);
	if (!assigned) {
		lua_settop(L, base);
		pushResult(L, "retry");
		return 1;
	}
	lua_getfield(L, lease, "job_id");
	const int lease_job_id = lua_gettop(L);
	lua_getfield(L, lease, "token");
	const int lease_token = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, lease_job_id);
	lua_pushvalue(L, lease_token);
	if (!callApi(L, api, "has_job_lease", 4, 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		pushResult(L, "retry");
		return 1;
	}
	lua_pop(L, 1);
	lua_getfield(L, job, "actor");
	const int actor = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, actor);
	callApi(L, api, "resolve_transfer", 3, 0);
	if (!fetchJob(L, village_id, lease, fields) || !lua_istable(L, -1) ||
			!fetchResident(L, village_id, resident_id) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		pushResult(L, "retry");
		return 1;
	}
	const int refreshed_resident = lua_gettop(L);
	const int refreshed_job = refreshed_resident - 1;
	lua_getfield(L, refreshed_resident, "transfer");
	const bool transferring = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (transferring) {
		lua_settop(L, base);
		pushResult(L, "wait");
		return 1;
	}
	lua_getfield(L, refreshed_job, "phase");
	const bool to_stock = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "to_stock";
	lua_pop(L, 1);
	if (to_stock) {
		lua_getfield(L, refreshed_resident, "carried");
		lua_getfield(L, refreshed_job, "item");
		const bool has_item = lua_equal(L, -2, -1) != 0;
		lua_pop(L, 2);
		if (!has_item) {
			lua_settop(L, base);
			pushResult(L, "retry");
			return 1;
		}
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, resident_id);
		lua_getfield(L, refreshed_job, "actor");
		if (callApi(L, api, "queue_delivery", 3, 1) && lua_toboolean(L, -1)) {
			lua_settop(L, base);
			pushResult(L, "done");
			return 1;
		}
		lua_pop(L, 1);
		lua_pushvalue(L, village_id);
		lua_pushliteral(L, "deliver");
		lua_pushliteral(L, "resident");
		lua_pushvalue(L, resident_id);
		if (callCore(L, "native_village_store_has_job_field", 4, 1) &&
				lua_toboolean(L, -1)) {
			lua_settop(L, base);
			pushResult(L, "done");
			return 1;
		}
		lua_settop(L, base);
		pushResult(L, "retry");
		return 1;
	}

	lua_pushvalue(L, village_id);
	if (!callApi(L, api, "get_default_furnace", 1, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		pushResult(L, "wait");
		return 1;
	}
	const int site = lua_gettop(L);
	if (!fieldEqual(L, site, "actor", refreshed_job, "actor")) {
		lua_settop(L, base);
		pushResult(L, "wait");
		return 1;
	}
	lua_getfield(L, site, "pos");
	const int site_position = lua_gettop(L);
	lua_getfield(L, refreshed_job, "work_pos");
	const int work_position = lua_gettop(L);
	const bool same_site = positionEqual(L, site_position, work_position);
	lua_pop(L, 2);
	if (!same_site || !atFurnace(L, api, object, site)) {
		lua_settop(L, base);
		pushResult(L, "wait");
		return 1;
	}
	lua_getfield(L, site, "pos");
	const int furnace_position = lua_gettop(L);
	if (!pushCoreFunction(L, "get_meta")) {
		lua_settop(L, base);
		pushResult(L, "wait");
		return 1;
	}
	lua_pushvalue(L, furnace_position);
	lua_call(L, 1, 1);
	const int metadata = lua_gettop(L);
	lua_getfield(L, metadata, "get_inventory");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		pushResult(L, "wait");
		return 1;
	}
	lua_pushvalue(L, metadata);
	lua_call(L, 1, 1);
	const int inventory = lua_gettop(L);
	lua_getfield(L, refreshed_job, "pending");
	const bool has_pending = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (has_pending) {
		lua_pushcfunction(L, l_native_mob_furnace_recover_pending);
		lua_pushvalue(L, village);
		lua_pushvalue(L, refreshed_job);
		lua_pushvalue(L, refreshed_resident);
		lua_pushvalue(L, inventory);
		lua_call(L, 4, 1);
		const bool conflict = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "conflict";
		const bool committed = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "committed";
		lua_pop(L, 1);
		if (conflict) {
			lua_settop(L, base);
			pushResult(L, "wait");
			return 1;
		}
		if (committed)
			moveToStock(L, api, village, refreshed_job, object, village_id);
		lua_settop(L, base);
		pushResult(L, "wait");
		return 1;
	}
	lua_getfield(L, refreshed_job, "item");
	const int item = lua_gettop(L);
	lua_getfield(L, refreshed_job, "expected");
	const int expected = lua_gettop(L);
	std::string fuel_in_furnace;
	if (!residentCarryEmpty(L, refreshed_resident) || !lua_istable(L, expected) ||
			!furnaceMatches(L, inventory, expected) ||
			!inventoryStackString(L, inventory, "fuel", 1, &fuel_in_furnace) ||
			lua_type(L, item) != LUA_TSTRING ||
			fuel_in_furnace != lua_tostring(L, item)) {
		lua_settop(L, base);
		pushResult(L, "wait");
		return 1;
	}
	lua_pushcfunction(L, l_native_mob_furnace_transfer_to_resident);
	lua_pushvalue(L, village);
	lua_pushvalue(L, refreshed_job);
	lua_pushvalue(L, refreshed_resident);
	lua_pushvalue(L, inventory);
	lua_pushvalue(L, resident_id);
	lua_pushliteral(L, "fuel");
	lua_pushvalue(L, item);
	lua_pushvalue(L, expected);
	lua_call(L, 8, 1);
	const bool transferred = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (transferred)
		moveToStock(L, api, village, refreshed_job, object, village_id);
	lua_settop(L, base);
	pushResult(L, "wait");
	return 1;
}
