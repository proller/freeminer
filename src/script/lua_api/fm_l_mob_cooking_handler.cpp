// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <array>
#include <string>
#include <string_view>

namespace
{
constexpr std::array<const char *, 18> cooking_fields = {"actor", "cook_time",
		"delivery_complete", "delivery_job_id", "fuel_item", "fuel_name", "input",
		"input_item", "output", "pending", "phase", "resident", "return_fuel",
		"return_fuel_state", "stock_target", "target", "work_pos", "id"};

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

bool callNative(lua_State *L, const char *name, int arguments, int results)
{
	return callCore(L, name, arguments, results);
}

bool stringField(lua_State *L, int table, const char *field, std::string *value)
{
	lua_getfield(L, table, field);
	const bool is_string = lua_type(L, -1) == LUA_TSTRING;
	if (is_string)
		*value = lua_tostring(L, -1);
	lua_pop(L, 1);
	return is_string;
}

std::string stringFieldOrEmpty(lua_State *L, int table, const char *field)
{
	std::string value;
	stringField(L, table, field, &value);
	return value;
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

int pushCookingFieldList(lua_State *L)
{
	lua_createtable(L, static_cast<int>(cooking_fields.size()), 0);
	const int fields = lua_gettop(L);
	for (std::size_t index = 0; index < cooking_fields.size(); ++index) {
		lua_pushstring(L, cooking_fields[index]);
		lua_rawseti(L, fields, static_cast<lua_Integer>(index + 1));
	}
	return fields;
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

bool outputsEmpty(lua_State *L, int inventory)
{
	lua_pushvalue(L, inventory);
	callNative(L, "native_mob_furnace_outputs_empty", 1, 1);
	const bool empty = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return empty;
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
	if (lua_isnil(L, position)) {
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

bool getInventory(lua_State *L, int site_position, int *inventory)
{
	lua_pushvalue(L, site_position);
	if (!callCore(L, "get_meta", 1, 1))
		return false;
	const int metadata = lua_gettop(L);
	lua_getfield(L, metadata, "get_inventory");
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, metadata);
	lua_call(L, 1, 1);
	*inventory = lua_gettop(L);
	return lua_istable(L, *inventory) || lua_isuserdata(L, *inventory);
}

void pushResult(lua_State *L, const char *result)
{
	lua_pushstring(L, result);
}

bool moveJob(lua_State *L, int api, int village, int job, int object, const char *phase,
		int target)
{
	lua_pushvalue(L, api);
	lua_pushvalue(L, village);
	lua_pushvalue(L, job);
	lua_pushvalue(L, object);
	lua_pushstring(L, phase);
	lua_pushvalue(L, target);
	callNative(L, "native_mob_move_cooking_job", 6, 1);
	const bool moved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return moved;
}

bool storeResidentCarry(lua_State *L, int village_id, int resident_id, const char *carry)
{
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_createtable(L, 0, 1);
	lua_pushstring(L, carry);
	lua_setfield(L, -2, "carried");
	if (!callCore(L, "native_village_store_set_resident_fields", 3, 1))
		return false;
	const bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return stored;
}

bool copyValue(lua_State *L, int api, int value)
{
	lua_getfield(L, api, "_copy");
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	return true;
}

bool fetchJob(lua_State *L, int village_id, int lease)
{
	lua_pushvalue(L, village_id);
	lua_getfield(L, lease, "job_id");
	lua_createtable(L, static_cast<int>(cooking_fields.size()), 0);
	const int fields = lua_gettop(L);
	for (std::size_t index = 0; index < cooking_fields.size(); ++index) {
		lua_pushstring(L, cooking_fields[index]);
		lua_rawseti(L, fields, static_cast<lua_Integer>(index + 1));
	}
	return callCore(L, "native_village_store_job_fields", 3, 1) && lua_istable(L, -1);
}

bool fetchResident(lua_State *L, int village_id, int resident_id)
{
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	return callCore(L, "native_village_store_resident", 2, 1) && lua_istable(L, -1);
}

bool storeFields(lua_State *L, int village_id, int job_id, int fields)
{
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, fields);
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1))
		return false;
	const bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return stored;
}

bool pickStockItem(lua_State *L, int api, int village, int job, int resident_id,
		int lease, int fields, const std::string &name, const char *field,
		std::string *result, int *updated_village, int *updated_job)
{
	lua_pushvalue(L, api);
	lua_pushvalue(L, village);
	lua_pushvalue(L, job);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, lease);
	lua_pushlstring(L, name.data(), name.size());
	lua_pushstring(L, field);
	lua_pushvalue(L, fields);
	callNative(L, "native_mob_pick_cooking_stock_item", 8, 3);
	if (lua_type(L, -3) == LUA_TSTRING)
		*result = lua_tostring(L, -3);
	else
		result->clear();
	*updated_village = lua_istable(L, -2) ? lua_gettop(L) - 1 : 0;
	*updated_job = lua_istable(L, -1) ? lua_gettop(L) : 0;
	return !result->empty();
}

void startFurnaceTimer(lua_State *L, int position)
{
	lua_pushvalue(L, position);
	if (!callCore(L, "get_node_timer", 1, 1))
		return;
	const int timer = lua_gettop(L);
	lua_getfield(L, timer, "start");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, timer);
		lua_pushnumber(L, 1);
		lua_call(L, 2, 0);
	} else {
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
}

bool chooseFuel(lua_State *L, int api, int stacks, int locks, int cook_time,
		std::string *fuel_name)
{
	lua_getfield(L, api, "_choose_default_fuel");
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, stacks);
	lua_pushvalue(L, locks);
	lua_pushnil(L);
	lua_pushvalue(L, cook_time);
	lua_call(L, 4, 3);
	const bool available = !lua_isnil(L, -3) && lua_type(L, -2) == LUA_TSTRING;
	if (available)
		*fuel_name = lua_tostring(L, -2);
	lua_pop(L, 3);
	return available;
}

bool fuelAccepted(lua_State *L, int api, const std::string &fuel, int cook_time)
{
	lua_getfield(L, api, "_choose_default_fuel");
	if (!lua_isfunction(L, -1))
		return false;
	lua_createtable(L, 1, 0);
	lua_pushlstring(L, fuel.data(), fuel.size());
	lua_rawseti(L, -2, 1);
	lua_createtable(L, 0, 0);
	lua_pushnil(L);
	lua_pushvalue(L, cook_time);
	lua_call(L, 4, 3);
	const bool accepted = !lua_isnil(L, -3);
	lua_pop(L, 3);
	return accepted;
}

bool validateRecipe(lua_State *L, int job, const std::string &input)
{
	lua_pushvalue(L, job);
	lua_pushlstring(L, input.data(), input.size());
	callNative(L, "native_mob_validate_cooking_recipe", 2, 1);
	const bool valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return valid;
}

bool prepareLoad(
		lua_State *L, int village, int job, int resident, int inventory, const char *list)
{
	lua_pushvalue(L, village);
	lua_pushvalue(L, job);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, inventory);
	lua_pushstring(L, list);
	callNative(L, "native_mob_furnace_prepare_load", 5, 1);
	const bool prepared = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return prepared;
}

bool finishLoad(lua_State *L, int job, int resident, int inventory, const char *list)
{
	lua_pushvalue(L, job);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, inventory);
	lua_pushstring(L, list);
	callNative(L, "native_mob_furnace_finish_load", 4, 1);
	const bool finished = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return finished;
}

} // namespace

int ModApiFmMob::l_native_mob_queue_default_cooking_recipe(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid cooking recipe request");
		return 2;
	}
	luaL_checkstack(L, 32, "cooking recipe queue stack");
	const int base = lua_gettop(L);
	const int api = 1, village_id = 2, input_name = 3, output_name = 4;
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, input_name);
	lua_pushvalue(L, output_name);
	if (!callApi(L, api, "find_default_cooking_inputs", 3, 2)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "cooking recipe discovery is unavailable");
		return 2;
	}
	const int plan = lua_gettop(L) - 1;
	if (!lua_istable(L, plan))
		return 2;
	lua_pop(L, 1); // discovery reason
	lua_getfield(L, plan, "output");
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "item stack support is unavailable");
		return 2;
	}
	lua_pushvalue(L, -2);
	lua_call(L, 1, 1);
	const int output_stack = lua_gettop(L);
	lua_getfield(L, output_stack, "get_count");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "invalid cooking output stack");
		return 2;
	}
	lua_pushvalue(L, output_stack);
	lua_call(L, 1, 1);
	const bool single_output = lua_isnumber(L, -1) && lua_tointeger(L, -1) == 1;
	lua_pop(L, 1);
	if (!single_output) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "unsupported cooking quantity");
		return 2;
	}
	lua_pushvalue(L, village_id);
	lua_pushliteral(L, "stockpile");
	if (!callCore(L, "native_village_store_field", 2, 1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "village stockpile storage is unavailable");
		return 2;
	}
	const int stockpile = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_createtable(L, 5, 0);
	const int job_fields = lua_gettop(L);
	for (const char *name : {"kind", "phase", "pending", "return_fuel", "id"}) {
		lua_pushstring(L, name);
		lua_rawseti(L, job_fields, lua_objlen(L, job_fields) + 1);
	}
	if (!callCore(L, "native_village_store_jobs", 2, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "village jobs are unavailable");
		return 2;
	}
	const int jobs = lua_gettop(L);
	const std::size_t count = lua_objlen(L, jobs);
	for (std::size_t index = 1; index <= count; ++index) {
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		const int queued = lua_gettop(L);
		if (lua_istable(L, queued)) {
			const std::string kind = stringFieldOrEmpty(L, queued, "kind");
			if (kind == "return_fuel") {
				lua_settop(L, base);
				lua_pushnil(L);
				lua_pushliteral(L, "cooking already queued");
				return 2;
			}
			if (kind == "cook") {
				lua_getfield(L, queued, "phase");
				const bool blocking_phase =
						lua_isnil(L, -1) || lua_type(L, -1) != LUA_TSTRING ||
						std::string_view(lua_tostring(L, -1)) != "to_stock";
				lua_pop(L, 1);
				lua_getfield(L, queued, "pending");
				const bool pending = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				lua_getfield(L, queued, "return_fuel");
				const bool returns_fuel = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (blocking_phase || pending || returns_fuel) {
					lua_settop(L, base);
					lua_pushnil(L);
					lua_pushliteral(L, "cooking already queued");
					return 2;
				}
			}
		}
		lua_settop(L, jobs);
	}
	lua_getfield(L, plan, "site");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "cooking furnace is unavailable");
		return 2;
	}
	const int site = lua_gettop(L);
	lua_getfield(L, site, "actor");
	const int actor = lua_gettop(L);
	lua_pushvalue(L, stockpile);
	lua_pushvalue(L, actor);
	if (!callApi(L, api, "find_standing", 2, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile inaccessible");
		return 2;
	}
	const int stock_target = lua_gettop(L);
	lua_createtable(L, 0, 12);
	const int new_job = lua_gettop(L);
	lua_pushliteral(L, "cook");
	lua_setfield(L, new_job, "kind");
	if (!copyValue(L, api, stock_target)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "cooking target copy failed");
		return 2;
	}
	lua_setfield(L, new_job, "target");
	if (!copyValue(L, api, stock_target)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "cooking target copy failed");
		return 2;
	}
	lua_setfield(L, new_job, "stock_target");
	lua_getfield(L, site, "pos");
	const int site_position = lua_gettop(L);
	if (!copyValue(L, api, site_position)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "cooking position copy failed");
		return 2;
	}
	lua_setfield(L, new_job, "work_pos");
	lua_pushvalue(L, actor);
	lua_setfield(L, new_job, "actor");
	lua_pushliteral(L, "farmer");
	lua_setfield(L, new_job, "role");
	lua_pushinteger(L, 85);
	lua_setfield(L, new_job, "priority");
	lua_pushinteger(L, 1);
	lua_setfield(L, new_job, "reach");
	for (const char *name : {"output", "cook_time", "input_name"}) {
		lua_getfield(L, plan, name);
		lua_setfield(L, new_job, std::string_view(name) == "input_name" ? "input" : name);
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, new_job);
	if (!callCore(L, "native_village_store_append_job", 2, 2)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "village job storage is unavailable");
		return 2;
	}
	return 2;
}

int ModApiFmMob::l_native_mob_register_cooking_job_handler(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "villager API table expected");
	lua_getfield(L, 1, "register_job_handler");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "villager job-handler registration is unavailable");
	lua_pushliteral(L, "cook");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_cooking_job_handler, 1);
	lua_call(L, 2, 0);
	lua_pushvalue(L, 1);
	lua_pushcfunction(L, l_native_mob_register_cooking_return_fuel_handler);
	lua_insert(L, -2);
	lua_call(L, 1, 0);
	const auto installCallback = [L](const char *name, lua_CFunction callback) {
		lua_pushvalue(L, 1);
		lua_pushcclosure(L, callback, 1);
		lua_setfield(L, 1, name);
	};
	installCallback("refresh_cook_standing", l_native_mob_cooking_refresh_callback);
	installCallback(
			"queue_default_cooking_recipe", l_native_mob_cooking_queue_recipe_callback);
	installCallback("queue_default_cooking", l_native_mob_cooking_queue_default_callback);
	installCallback(
			"_on_village_job_completed", l_native_mob_cooking_completion_callback);
	return 0;
}

int ModApiFmMob::l_native_mob_cooking_refresh_callback(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	return l_native_mob_refresh_cook_standing(L);
}

int ModApiFmMob::l_native_mob_cooking_queue_recipe_callback(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	return l_native_mob_queue_default_cooking_recipe(L);
}

int ModApiFmMob::l_native_mob_cooking_queue_default_callback(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	lua_pushliteral(L, "farming:flour");
	lua_pushliteral(L, "farming:bread");
	return l_native_mob_queue_default_cooking_recipe(L);
}

int ModApiFmMob::l_native_mob_cooking_completion_callback(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	return l_native_mob_cooking_job_completed(L);
}

int ModApiFmMob::l_native_mob_cooking_job_handler(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if ((!lua_istable(L, 1) && !lua_isnil(L, 1)) ||
			(!lua_istable(L, 2) && !lua_isuserdata(L, 2)) ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TSTRING ||
			!lua_istable(L, 5)) {
		pushResult(L, "retry");
		return 1;
	}
	luaL_checkstack(L, 64, "native cooking job stack");
	const int base = lua_gettop(L);
	const auto finish = [L, base](const char *result) {
		lua_settop(L, base);
		pushResult(L, result);
		return 1;
	};
	const int object = 2, village_id = 3, resident_id = 4, lease = 5;
	lua_pushvalue(L, village_id);
	lua_pushliteral(L, "stockpile");
	if (!callCore(L, "native_village_store_field", 2, 1))
		return finish("retry");
	lua_createtable(L, 0, 2);
	const int village = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_setfield(L, village, "id");
	lua_pushvalue(L, base + 1);
	lua_setfield(L, village, "stockpile");
	const int pickup_fields = pushCookingFieldList(L);
	if (!fetchJob(L, village_id, lease))
		return finish("retry");
	const int job = lua_gettop(L);
	if (!fetchResident(L, village_id, resident_id))
		return finish("retry");
	const int resident = lua_gettop(L);
	lua_getfield(L, job, "resident");
	const bool assigned =
			!lua_isnil(L, -1) && !(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
	const bool assigned_elsewhere = assigned && !lua_equal(L, -1, resident_id);
	lua_pop(L, 1);
	if (assigned_elsewhere)
		return finish("retry");
	lua_getfield(L, lease, "job_id");
	const int lease_job_id = lua_gettop(L);
	lua_getfield(L, lease, "token");
	const int lease_token = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, lease_job_id);
	lua_pushvalue(L, lease_token);
	if (!callApi(L, api, "has_job_lease", 4, 1) || !lua_toboolean(L, -1))
		return finish("retry");
	lua_pop(L, 1);
	lua_getfield(L, job, "actor");
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_pushvalue(L, -3);
	callApi(L, api, "resolve_transfer", 3, 0);
	if (!fetchJob(L, village_id, lease) || !fetchResident(L, village_id, resident_id))
		return finish("retry");
	const int refreshed_resident = lua_gettop(L);
	const int refreshed_job = refreshed_resident - 1;
	lua_getfield(L, refreshed_resident, "transfer");
	const bool transferring = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (transferring)
		return finish("wait");
	std::string phase = stringFieldOrEmpty(L, refreshed_job, "phase");
	if (phase == "to_stock") {
		lua_getfield(L, refreshed_job, "delivery_complete");
		const bool delivered = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (delivered && stringFieldOrEmpty(L, refreshed_resident, "carried").empty())
			return finish("done");
		lua_getfield(L, refreshed_job, "actor");
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, resident_id);
		lua_pushvalue(L, -3);
		lua_getfield(L, refreshed_job, "id");
		const bool queued = callApi(L, api, "queue_delivery", 4, 1);
		if (queued)
			lua_pop(L, 1);
		return finish("retry");
	}
	lua_pushvalue(L, village_id);
	if (!callApi(L, api, "get_default_furnace", 1, 1) || !lua_istable(L, -1))
		return finish("wait");
	const int site = lua_gettop(L);
	if (!fieldEqual(L, site, "actor", refreshed_job, "actor"))
		return finish("wait");
	lua_getfield(L, site, "pos");
	const int site_position = lua_gettop(L);
	lua_getfield(L, refreshed_job, "work_pos");
	const int work_position = lua_gettop(L);
	if (!positionEqual(L, site_position, work_position))
		return finish("wait");
	int inventory = 0;
	if (!getInventory(L, site_position, &inventory))
		return finish("wait");
	std::string carried = stringFieldOrEmpty(L, refreshed_resident, "carried");
	lua_getfield(L, refreshed_job, "pending");
	const bool has_pending = lua_istable(L, -1);
	const int pending = lua_gettop(L);
	if (has_pending) {
		if (!atFurnace(L, api, object, site))
			return finish("wait");
		const std::string pending_list = stringFieldOrEmpty(L, pending, "list");
		lua_pushvalue(L, village);
		lua_pushvalue(L, refreshed_job);
		lua_pushvalue(L, refreshed_resident);
		lua_pushvalue(L, inventory);
		callNative(L, "native_mob_furnace_recover_pending", 4, 1);
		const std::string recovery =
				lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "conflict";
		lua_pop(L, 1);
		if (recovery == "conflict")
			return finish("wait");
		if (pending_list == "dst") {
			if (recovery == "committed") {
				lua_getfield(L, pending, "expected");
				const int expected = lua_gettop(L);
				lua_getfield(L, expected, "fuel");
				lua_rawgeti(L, -1, 1);
				const bool has_fuel =
						lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) != 0;
				if (has_fuel)
					lua_setfield(L, refreshed_job, "return_fuel");
				else {
					lua_pop(L, 1);
					lua_pushboolean(L, false);
					lua_setfield(L, refreshed_job, "return_fuel");
				}
				lua_pop(L, 1); // fuel list
				if (!copyValue(L, api, expected))
					return finish("wait");
				const int return_state = lua_gettop(L);
				lua_getfield(L, return_state, "dst");
				lua_pushliteral(L, "");
				lua_rawseti(L, -2, 1);
				lua_pop(L, 1);
				lua_pushvalue(L, return_state);
				lua_setfield(L, refreshed_job, "return_fuel_state");
				moveJob(L, api, village, refreshed_job, object, "to_stock", base + 1);
			}
			return finish("wait");
		}
		if (pending_list == "fuel" && recovery == "committed") {
			startFurnaceTimer(L, site_position);
			moveJob(L, api, village, refreshed_job, object, "cooking", [&]() {
				lua_getfield(L, site, "standing");
				return lua_gettop(L);
			}());
		} else if (pending_list == "fuel") {
			lua_getfield(L, site, "standing");
			const int standing = lua_gettop(L);
			moveJob(L, api, village, refreshed_job, object, "to_fuel", standing);
		} else if (recovery == "committed") {
			lua_getfield(L, refreshed_job, "stock_target");
			int target = lua_gettop(L);
			if (!lua_istable(L, target)) {
				lua_pop(L, 1);
				target = base + 1; // village.stockpile
			}
			moveJob(L, api, village, refreshed_job, object, "fuel_pickup", target);
		} else {
			lua_getfield(L, site, "standing");
			const int standing = lua_gettop(L);
			moveJob(L, api, village, refreshed_job, object, "to_input", standing);
		}
		return finish("wait");
	}
	if (phase.empty()) {
		lua_getfield(L, refreshed_job, "resident");
		const bool unassigned =
				lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1));
		lua_pop(L, 1);
		if (unassigned) {
			lua_pushvalue(L, resident_id);
			lua_setfield(L, refreshed_job, "resident");
			lua_createtable(L, 0, 1);
			lua_pushvalue(L, resident_id);
			lua_setfield(L, -2, "resident");
			storeFields(L, village_id, lease_job_id, lua_gettop(L));
			lua_pop(L, 1);
		}
		const std::string input_item = stringFieldOrEmpty(L, refreshed_job, "input_item");
		if (!input_item.empty() && carried == input_item) {
			lua_getfield(L, site, "standing");
			const int standing = lua_gettop(L);
			moveJob(L, api, village, refreshed_job, object, "to_input", standing);
			return finish("wait");
		}
		if (!carried.empty())
			return finish("retry");
		const std::string input = stringFieldOrEmpty(L, refreshed_job, "input");
		if (input.empty())
			return finish("retry");
		std::string result;
		int updated_village = 0, updated_job = 0;
		pickStockItem(L, api, village, refreshed_job, resident_id, lease, pickup_fields,
				input, "input_item", &result, &updated_village, &updated_job);
		if (result == "picked") {
			lua_getfield(L, site, "standing");
			const int standing = lua_gettop(L);
			moveJob(L, api, updated_village, updated_job, object, "to_input", standing);
		}
		return finish(result == "picked" ? "wait" : result.c_str());
	}

	if (phase == "to_input") {
		const std::string input_item = stringFieldOrEmpty(L, refreshed_job, "input_item");
		if (carried != input_item) {
			if (!carried.empty()) {
				lua_pushvalue(L, village_id);
				lua_pushvalue(L, resident_id);
				lua_getfield(L, refreshed_job, "actor");
				const bool queued =
						callApi(L, api, "queue_delivery", 3, 1) && lua_toboolean(L, -1);
				return finish(queued ? "retry" : "wait");
			}
			std::string source, fuel;
			if (inventoryStackString(L, inventory, "src", 1, &source) && source.empty() &&
					inventoryStackString(L, inventory, "fuel", 1, &fuel) &&
					fuel.empty() && outputsEmpty(L, inventory)) {
				lua_getfield(L, refreshed_job, "phase");
				const int old_phase = lua_gettop(L);
				lua_getfield(L, refreshed_job, "input_item");
				const int old_item = lua_gettop(L);
				lua_getfield(L, refreshed_job, "target");
				const int old_target = lua_gettop(L);
				lua_pushnil(L);
				lua_setfield(L, refreshed_job, "phase");
				lua_pushnil(L);
				lua_setfield(L, refreshed_job, "input_item");
				lua_getfield(L, refreshed_job, "stock_target");
				int target = lua_gettop(L);
				if (!lua_istable(L, target)) {
					lua_pop(L, 1);
					target = base + 1;
				}
				if (copyValue(L, api, target)) {
					const int copied = lua_gettop(L);
					lua_pushvalue(L, copied);
					lua_setfield(L, refreshed_job, "target");
					lua_createtable(L, 0, 3);
					const int updates = lua_gettop(L);
					lua_pushboolean(L, false);
					lua_setfield(L, updates, "phase");
					lua_pushboolean(L, false);
					lua_setfield(L, updates, "input_item");
					lua_pushvalue(L, copied);
					lua_setfield(L, updates, "target");
					if (storeFields(L, village_id, lease_job_id, updates))
						return finish("retry");
				}
				lua_pushvalue(L, old_phase);
				lua_setfield(L, refreshed_job, "phase");
				lua_pushvalue(L, old_item);
				lua_setfield(L, refreshed_job, "input_item");
				lua_pushvalue(L, old_target);
				lua_setfield(L, refreshed_job, "target");
			}
			return finish("wait");
		}
		if (!atFurnace(L, api, object, site) ||
				!validateRecipe(L, refreshed_job, carried))
			return finish("wait");
		std::string source, fuel;
		if (!inventoryStackString(L, inventory, "src", 1, &source) || !source.empty() ||
				!inventoryStackString(L, inventory, "fuel", 1, &fuel) || !fuel.empty() ||
				!outputsEmpty(L, inventory))
			return finish("wait");
		if (!prepareLoad(
					L, village, refreshed_job, refreshed_resident, inventory, "src") ||
				!inventoryStackString(L, inventory, "src", 1, &source) ||
				!source.empty() ||
				!finishLoad(L, refreshed_job, refreshed_resident, inventory, "src"))
			return finish("wait");
		storeResidentCarry(L, village_id, resident_id, "");
		lua_getfield(L, refreshed_job, "stock_target");
		int target = lua_gettop(L);
		if (!lua_istable(L, target)) {
			lua_pop(L, 1);
			target = base + 1;
		}
		moveJob(L, api, village, refreshed_job, object, "fuel_pickup", target);
		return finish("wait");
	}

	if (phase == "fuel_pickup") {
		const std::string fuel_item = stringFieldOrEmpty(L, refreshed_job, "fuel_item");
		if (!fuel_item.empty() && carried == fuel_item) {
			lua_getfield(L, site, "standing");
			const int standing = lua_gettop(L);
			moveJob(L, api, village, refreshed_job, object, "to_fuel", standing);
			return finish("wait");
		}
		if (!carried.empty())
			return finish("retry");
		lua_pushvalue(L, village_id);
		lua_getfield(L, refreshed_job, "actor");
		const bool have_stacks =
				callApi(L, api, "get_stockpile", 2, 1) && lua_istable(L, -1);
		if (!have_stacks)
			return finish("retry");
		const int stacks = lua_gettop(L);
		lua_pushvalue(L, village_id);
		lua_getfield(L, refreshed_job, "actor");
		if (!callApi(L, api, "get_stockpile_slot_locks", 2, 1) || !lua_istable(L, -1))
			return finish("retry");
		const int locks = lua_gettop(L);
		lua_getfield(L, refreshed_job, "cook_time");
		const int cook_time = lua_gettop(L);
		std::string fuel_name;
		if (!chooseFuel(L, api, stacks, locks, cook_time, &fuel_name))
			return finish("retry");
		lua_pushlstring(L, fuel_name.data(), fuel_name.size());
		lua_setfield(L, refreshed_job, "fuel_name");
		lua_pushnil(L);
		lua_setfield(L, refreshed_job, "fuel_item");
		lua_createtable(L, 0, 1);
		lua_pushlstring(L, fuel_name.data(), fuel_name.size());
		lua_setfield(L, -2, "fuel_name");
		if (!storeFields(L, village_id, lease_job_id, lua_gettop(L)))
			return finish("retry");
		lua_pop(L, 1);
		std::string result;
		int updated_village = 0, updated_job = 0;
		pickStockItem(L, api, village, refreshed_job, resident_id, lease, pickup_fields,
				fuel_name, "fuel_item", &result, &updated_village, &updated_job);
		if (result == "picked") {
			lua_getfield(L, site, "standing");
			const int standing = lua_gettop(L);
			moveJob(L, api, updated_village, updated_job, object, "to_fuel", standing);
		}
		return finish(result == "picked" ? "wait" : result.c_str());
	}

	if (phase == "to_fuel") {
		const std::string fuel_item = stringFieldOrEmpty(L, refreshed_job, "fuel_item");
		if (carried != fuel_item) {
			if (!carried.empty()) {
				lua_pushvalue(L, village_id);
				lua_pushvalue(L, resident_id);
				lua_getfield(L, refreshed_job, "actor");
				const bool queued =
						callApi(L, api, "queue_delivery", 3, 1) && lua_toboolean(L, -1);
				return finish(queued ? "retry" : "wait");
			}
			std::string source, furnace_fuel;
			if (inventoryStackString(L, inventory, "src", 1, &source) &&
					source == stringFieldOrEmpty(L, refreshed_job, "input_item") &&
					inventoryStackString(L, inventory, "fuel", 1, &furnace_fuel) &&
					furnace_fuel.empty() && outputsEmpty(L, inventory)) {
				lua_getfield(L, refreshed_job, "phase");
				const int old_phase = lua_gettop(L);
				lua_getfield(L, refreshed_job, "fuel_item");
				const int old_fuel = lua_gettop(L);
				lua_getfield(L, refreshed_job, "fuel_name");
				const int old_name = lua_gettop(L);
				lua_getfield(L, refreshed_job, "target");
				const int old_target = lua_gettop(L);
				lua_pushliteral(L, "fuel_pickup");
				lua_setfield(L, refreshed_job, "phase");
				lua_pushnil(L);
				lua_setfield(L, refreshed_job, "fuel_item");
				lua_pushnil(L);
				lua_setfield(L, refreshed_job, "fuel_name");
				lua_getfield(L, refreshed_job, "stock_target");
				int target = lua_gettop(L);
				if (!lua_istable(L, target)) {
					lua_pop(L, 1);
					target = base + 1;
				}
				if (copyValue(L, api, target)) {
					const int copied = lua_gettop(L);
					lua_pushvalue(L, copied);
					lua_setfield(L, refreshed_job, "target");
					lua_createtable(L, 0, 4);
					const int updates = lua_gettop(L);
					lua_pushliteral(L, "fuel_pickup");
					lua_setfield(L, updates, "phase");
					lua_pushboolean(L, false);
					lua_setfield(L, updates, "fuel_item");
					lua_pushboolean(L, false);
					lua_setfield(L, updates, "fuel_name");
					lua_pushvalue(L, copied);
					lua_setfield(L, updates, "target");
					if (storeFields(L, village_id, lease_job_id, updates))
						return finish("retry");
				}
				lua_pushvalue(L, old_phase);
				lua_setfield(L, refreshed_job, "phase");
				lua_pushvalue(L, old_fuel);
				lua_setfield(L, refreshed_job, "fuel_item");
				lua_pushvalue(L, old_name);
				lua_setfield(L, refreshed_job, "fuel_name");
				lua_pushvalue(L, old_target);
				lua_setfield(L, refreshed_job, "target");
			}
			return finish("wait");
		}
		if (!atFurnace(L, api, object, site) ||
				!validateRecipe(L, refreshed_job,
						stringFieldOrEmpty(L, refreshed_job, "input_item")))
			return finish("wait");
		lua_getfield(L, refreshed_job, "cook_time");
		const int cook_time = lua_gettop(L);
		if (!fuelAccepted(L, api, carried, cook_time))
			return finish("wait");
		std::string source, fuel;
		if (!inventoryStackString(L, inventory, "src", 1, &source) ||
				source != stringFieldOrEmpty(L, refreshed_job, "input_item") ||
				!inventoryStackString(L, inventory, "fuel", 1, &fuel) || !fuel.empty() ||
				!outputsEmpty(L, inventory))
			return finish("wait");
		if (!prepareLoad(
					L, village, refreshed_job, refreshed_resident, inventory, "fuel") ||
				!inventoryStackString(L, inventory, "src", 1, &source) ||
				source != stringFieldOrEmpty(L, refreshed_job, "input_item") ||
				!inventoryStackString(L, inventory, "fuel", 1, &fuel) || !fuel.empty() ||
				!finishLoad(L, refreshed_job, refreshed_resident, inventory, "fuel"))
			return finish("wait");
		storeResidentCarry(L, village_id, resident_id, "");
		startFurnaceTimer(L, site_position);
		lua_getfield(L, site, "standing");
		const int standing = lua_gettop(L);
		moveJob(L, api, village, refreshed_job, object, "cooking", standing);
		return finish("wait");
	}

	if (phase == "cooking") {
		std::string source, remaining_fuel;
		const std::string fuel_item = stringFieldOrEmpty(L, refreshed_job, "fuel_item");
		const std::string output = stringFieldOrEmpty(L, refreshed_job, "output");
		if (!atFurnace(L, api, object, site) ||
				!inventoryStackString(L, inventory, "src", 1, &source) ||
				!source.empty() ||
				!inventoryStackString(L, inventory, "fuel", 1, &remaining_fuel) ||
				(!remaining_fuel.empty() && remaining_fuel != fuel_item) ||
				output.empty())
			return finish("wait");
		lua_pushvalue(L, inventory);
		lua_pushlstring(L, output.data(), output.size());
		callNative(L, "native_mob_furnace_single_output", 2, 1);
		const bool has_output = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!has_output)
			return finish("wait");
		lua_pushvalue(L, village);
		lua_pushvalue(L, refreshed_job);
		lua_pushvalue(L, refreshed_resident);
		lua_pushvalue(L, inventory);
		lua_pushvalue(L, resident_id);
		lua_pushlstring(L, output.data(), output.size());
		lua_pushlstring(L, remaining_fuel.data(), remaining_fuel.size());
		callNative(L, "native_mob_furnace_commit_cooked_product", 7, 1);
		const bool committed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!committed)
			return finish("wait");
		moveJob(L, api, village, refreshed_job, object, "to_stock", base + 1);
		return finish("wait");
	}
	return finish("retry");
}
