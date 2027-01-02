// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace
{
int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

void pushNativeFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		luaL_error(L, "native resident transfer API %s is unavailable", name);
}

std::vector<int> pinArguments(lua_State *L, std::initializer_list<int> arguments)
{
	std::vector<int> pinned;
	pinned.reserve(arguments.size());
	for (int argument : arguments)
		pinned.push_back(absoluteIndex(L, argument));
	return pinned;
}

void pushArguments(lua_State *L, const std::vector<int> &arguments)
{
	for (int argument : arguments)
		lua_pushvalue(L, argument);
}

bool callCore(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	const std::vector<int> pinned = pinArguments(L, arguments);
	pushNativeFunction(L, name);
	pushArguments(L, pinned);
	lua_call(L, static_cast<int>(pinned.size()), results);
	return true;
}

bool callApi(lua_State *L, int api, const char *name,
		std::initializer_list<int> arguments, int results)
{
	api = absoluteIndex(L, api);
	const std::vector<int> pinned = pinArguments(L, arguments);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	pushArguments(L, pinned);
	lua_call(L, static_cast<int>(pinned.size()), results);
	return true;
}

bool callObjectMethod(lua_State *L, int object, const char *name, int results)
{
	object = absoluteIndex(L, object);
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	lua_call(L, 1, results);
	return true;
}

bool callObjectMethodWithArgument(
		lua_State *L, int object, const char *name, int argument, int results)
{
	object = absoluteIndex(L, object);
	argument = absoluteIndex(L, argument);
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	lua_pushvalue(L, argument);
	lua_call(L, 2, results);
	return true;
}

bool callObjectMethodWithTwoArguments(
		lua_State *L, int object, const char *name, int first, int second, int results)
{
	object = absoluteIndex(L, object);
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	lua_pushvalue(L, first);
	lua_pushvalue(L, second);
	lua_call(L, 3, results);
	return true;
}

bool callObjectMethodWithThreeArguments(lua_State *L, int object, const char *name,
		int first, int second, int third, int results)
{
	object = absoluteIndex(L, object);
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	third = absoluteIndex(L, third);
	lua_getfield(L, object, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	lua_pushvalue(L, first);
	lua_pushvalue(L, second);
	lua_pushvalue(L, third);
	lua_call(L, 4, results);
	return true;
}

int queueFailure(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}

bool validToolName(lua_State *L, int index)
{
	if (lua_type(L, index) != LUA_TSTRING || lua_objlen(L, index) > 128)
		return false;
	std::size_t length = 0;
	const char *name = lua_tolstring(L, index, &length);
	const char *colon = static_cast<const char *>(std::memchr(name, ':', length));
	if (!colon || colon == name || colon == name + length - 1 ||
			std::memchr(
					colon + 1, ':', static_cast<std::size_t>(name + length - colon - 1)))
		return false;
	for (const char *cursor = name; cursor < name + length; ++cursor) {
		if (cursor == colon)
			continue;
		const unsigned char character = static_cast<unsigned char>(*cursor);
		if (!std::isalnum(character) && character != '_' && character != '-')
			return false;
	}
	return true;
}

bool itemStackIsEmpty(lua_State *L, int item)
{
	item = absoluteIndex(L, item);
	lua_getfield(L, item, "is_empty");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return true;
	}
	lua_pushvalue(L, item);
	lua_call(L, 1, 1);
	const bool empty = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return empty;
}

bool itemStackNameEquals(lua_State *L, int value, int name)
{
	value = absoluteIndex(L, value);
	name = absoluteIndex(L, name);
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	const int item = absoluteIndex(L, -1);
	lua_getfield(L, item, "get_name");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		return false;
	}
	lua_pushvalue(L, item);
	lua_call(L, 1, 1);
	const bool equal = lua_type(L, -1) == LUA_TSTRING &&
					   lua_type(L, name) == LUA_TSTRING && lua_rawequal(L, -1, name);
	lua_pop(L, 2);
	return equal;
}

bool pushStockpileStanding(lua_State *L, int api, int stockpile, int actor)
{
	if (!callApi(L, api, "find_stockpile_standing", {stockpile, actor}, 1) ||
			!lua_istable(L, -1))
		return false;
	return true;
}

void pushPositionCopy(lua_State *L, int position)
{
	position = absoluteIndex(L, position);
	lua_createtable(L, 0, 3);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		lua_setfield(L, -2, axis);
	}
}

void setJobPositionFields(lua_State *L, int job, int standing)
{
	job = absoluteIndex(L, job);
	standing = absoluteIndex(L, standing);
	pushPositionCopy(L, standing);
	lua_setfield(L, job, "target");
	pushPositionCopy(L, standing);
	lua_setfield(L, job, "stock_target");
}

int returnSeedFailure(lua_State *L, int base)
{
	lua_settop(L, base);
	lua_pushboolean(L, false);
	return 1;
}

std::string fieldString(lua_State *L, int table, const char *name)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	std::size_t length = 0;
	const char *value = lua_tolstring(L, -1, &length);
	std::string result = value ? std::string(value, length) : std::string();
	lua_pop(L, 1);
	return result;
}

int itemStackNameAndCount(lua_State *L, int value, std::string *name, int *count)
{
	value = absoluteIndex(L, value);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "ItemStack constructor is unavailable");
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	const int stack = absoluteIndex(L, -1);
	lua_getfield(L, stack, "get_name");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "ItemStack.get_name is unavailable");
	lua_pushvalue(L, stack);
	lua_call(L, 1, 1);
	if (lua_type(L, -1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *value_name = lua_tolstring(L, -1, &length);
		*name = std::string(value_name, length);
	}
	lua_pop(L, 1);
	lua_getfield(L, stack, "get_count");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "ItemStack.get_count is unavailable");
	lua_pushvalue(L, stack);
	lua_call(L, 1, 1);
	*count = static_cast<int>(lua_tonumber(L, -1));
	lua_pop(L, 2);
	return 0;
}

bool itemSeedName(const std::string &name)
{
	const std::size_t colon = name.find(':');
	if (colon == std::string::npos || colon == 0 || colon + 6 >= name.size() ||
			name.compare(colon + 1, 5, "seed_") != 0)
		return false;
	for (std::size_t i = 0; i < name.size(); ++i) {
		if (i == colon)
			continue;
		const unsigned char character = static_cast<unsigned char>(name[i]);
		if (!std::isalnum(character) && character != '_' && character != '-')
			return false;
	}
	return true;
}

int l_native_village_return_unplanted_seed(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 4) != LUA_TSTRING ||
			lua_objlen(L, 4) > 64)
		return returnSeedFailure(L, base);
	const int api = lua_upvalueindex(1);
	if (!callCore(L, "native_village_store_resident", {1, 2}, 1) || !lua_istable(L, -1))
		return returnSeedFailure(L, base);
	const int resident = absoluteIndex(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool has_transfer = !lua_isnil(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	if (has_transfer || lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) == 0)
		return returnSeedFailure(L, base);
	const int carried = absoluteIndex(L, -1);
	if (!callApi(L, api, "has_job_lease", {1, 2, 3, 5}, 1) || !lua_toboolean(L, -1))
		return returnSeedFailure(L, base);
	lua_pop(L, 1);
	lua_createtable(L, 11, 0);
	const int requested_fields = absoluteIndex(L, -1);
	for (int i = 0; i < 11; ++i) {
		static const char *fields[] = {"kind", "actor", "resident", "plant_phase",
				"returning_seed", "seed_before", "sapling", "seed_name", "expected",
				"work_pos", "return_delivery_id"};
		lua_pushstring(L, fields[i]);
		lua_rawseti(L, requested_fields, i + 1);
	}
	callCore(L, "native_village_store_job_fields", {1, 3, requested_fields}, 1);
	if (!lua_istable(L, -1))
		return returnSeedFailure(L, base);
	const int job = absoluteIndex(L, -1);
	const std::string kind = fieldString(L, job, "kind");
	// Actor and resident fields are compared by Lua value identity to avoid
	// coercing malformed job data into a valid owner.
	lua_getfield(L, job, "actor");
	const bool same_actor = lua_rawequal(L, -1, 4);
	lua_pop(L, 1);
	lua_getfield(L, job, "resident");
	const bool same_resident = lua_isnil(L, -1) || lua_rawequal(L, -1, 2);
	lua_pop(L, 1);
	lua_getfield(L, job, "plant_phase");
	const bool planting_started = !lua_isnil(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, job, "returning_seed");
	const bool already_returning = !lua_isnil(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	if ((kind != "replant" && kind != "plant_crop" && kind != "plant_wheat") ||
			!same_actor || !same_resident || planting_started || already_returning)
		return returnSeedFailure(L, base);
	const std::string expected_seed = kind == "replant" ? fieldString(L, job, "sapling")
									  : kind == "plant_crop"
											  ? fieldString(L, job, "seed_name")
											  : "farming:seed_wheat";
	if (kind == "replant" &&
			fieldString(L, job, "seed_before") != std::string(lua_tostring(L, carried)))
		return returnSeedFailure(L, base);
	std::string carried_name;
	int carried_count = 0;
	itemStackNameAndCount(L, carried, &carried_name, &carried_count);
	if (expected_seed.empty() || carried_name != expected_seed || carried_count != 1)
		return returnSeedFailure(L, base);
	lua_getfield(L, job, "expected");
	if (!lua_istable(L, -1))
		return returnSeedFailure(L, base);
	const int expected = absoluteIndex(L, -1);
	lua_getfield(L, job, "work_pos");
	if (!lua_istable(L, -1))
		return returnSeedFailure(L, base);
	const int work_pos = absoluteIndex(L, -1);
	if (!callApi(L, api, "is_safe_node_position", {work_pos}, 1) || !lua_toboolean(L, -1))
		return returnSeedFailure(L, base);
	lua_pop(L, 1);
	callCore(L, "get_node_or_nil", {work_pos}, 1);
	if (!lua_istable(L, -1))
		return returnSeedFailure(L, base);
	const int work_node = absoluteIndex(L, -1);
	if (fieldString(L, work_node, "name") != fieldString(L, expected, "name"))
		return returnSeedFailure(L, base);
	lua_getfield(L, work_node, "param2");
	const int work_param2 =
			lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : 0;
	lua_pop(L, 1);
	lua_getfield(L, expected, "param2");
	const int expected_param2 =
			lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : 0;
	lua_pop(L, 1);
	if (work_param2 != expected_param2)
		return returnSeedFailure(L, base);
	lua_getfield(L, work_pos, "y");
	if (!lua_isnumber(L, -1))
		return returnSeedFailure(L, base);
	const lua_Number work_y = lua_tonumber(L, -1);
	lua_pop(L, 1);
	const bool seed_item =
			kind == "replant" && itemSeedName(fieldString(L, job, "sapling"));
	lua_createtable(L, 0, 3);
	const int crop_pos = absoluteIndex(L, -1);
	for (const char *axis : {"x", "z"}) {
		lua_getfield(L, work_pos, axis);
		lua_setfield(L, crop_pos, axis);
	}
	lua_pushnumber(L, work_y + (seed_item ? 1 : 0));
	lua_setfield(L, crop_pos, "y");
	if (!callApi(L, api, "is_safe_node_position", {crop_pos}, 1) || !lua_toboolean(L, -1))
		return returnSeedFailure(L, base);
	lua_pop(L, 1);
	callCore(L, "get_node_or_nil", {crop_pos}, 1);
	if (!lua_istable(L, -1) || fieldString(L, -1, "name") != "air")
		return returnSeedFailure(L, base);
	lua_createtable(L, 6, 0);
	const int job_fields = absoluteIndex(L, -1);
	for (int i = 0; i < 6; ++i) {
		static const char *fields[] = {
				"kind", "resident", "actor", "returning_seed_job", "target", "id"};
		lua_pushstring(L, fields[i]);
		lua_rawseti(L, job_fields, i + 1);
	}
	callCore(L, "native_village_store_jobs", {1, job_fields}, 1);
	const int jobs = absoluteIndex(L, -1);
	int delivery = 0;
	if (lua_istable(L, jobs)) {
		lua_pushnil(L);
		while (lua_next(L, jobs) != 0) {
			const int candidate = absoluteIndex(L, -1);
			if (lua_istable(L, candidate) &&
					fieldString(L, candidate, "kind") == "deliver") {
				lua_getfield(L, candidate, "resident");
				const bool same_owner = lua_rawequal(L, -1, 2);
				lua_pop(L, 1);
				lua_getfield(L, candidate, "actor");
				const bool same_stock_actor = lua_rawequal(L, -1, 4);
				lua_pop(L, 1);
				lua_getfield(L, candidate, "returning_seed_job");
				const bool compatible_source = lua_isnil(L, -1) || lua_rawequal(L, -1, 3);
				lua_pop(L, 1);
				if (same_owner && same_stock_actor && compatible_source) {
					lua_createtable(L, 0, 2);
					const int selected = absoluteIndex(L, -1);
					lua_getfield(L, candidate, "id");
					lua_setfield(L, selected, "id");
					lua_getfield(L, candidate, "target");
					lua_setfield(L, selected, "target");
					lua_remove(L, -2);
					lua_remove(L, -2);
					delivery = absoluteIndex(L, -1);
					break;
				}
			}
			lua_pop(L, 1);
		}
	}
	if (delivery == 0) {
		lua_pushliteral(L, "stockpile");
		callCore(L, "native_village_store_field", {1, -1}, 1);
		lua_remove(L, -2);
		if (!lua_istable(L, -1))
			return returnSeedFailure(L, base);
		const int stockpile = absoluteIndex(L, -1);
		if (!pushStockpileStanding(L, api, stockpile, 4))
			return returnSeedFailure(L, base);
		const int standing = absoluteIndex(L, -1);
		lua_createtable(L, 0, 7);
		const int delivery_job = absoluteIndex(L, -1);
		lua_pushliteral(L, "deliver");
		lua_setfield(L, delivery_job, "kind");
		pushPositionCopy(L, standing);
		lua_setfield(L, delivery_job, "target");
		lua_pushinteger(L, 60);
		lua_setfield(L, delivery_job, "priority");
		lua_getfield(L, resident, "role");
		lua_setfield(L, delivery_job, "role");
		lua_pushvalue(L, 2);
		lua_setfield(L, delivery_job, "resident");
		lua_pushvalue(L, 4);
		lua_setfield(L, delivery_job, "actor");
		lua_pushinteger(L, 1);
		lua_setfield(L, delivery_job, "reach");
		callCore(L, "native_village_store_append_job", {1, delivery_job}, 2);
		if (lua_isnil(L, -2))
			return returnSeedFailure(L, base);
		lua_createtable(L, 0, 2);
		const int selected = absoluteIndex(L, -1);
		lua_pushvalue(L, -3);
		lua_setfield(L, selected, "id");
		lua_getfield(L, delivery_job, "target");
		lua_setfield(L, selected, "target");
		delivery = selected;
	}
	lua_getfield(L, delivery, "id");
	const int delivery_id = absoluteIndex(L, -1);
	lua_getfield(L, delivery, "target");
	if (!lua_istable(L, -1))
		return returnSeedFailure(L, base);
	const int delivery_target = absoluteIndex(L, -1);
	lua_createtable(L, 0, 5);
	const int return_fields = absoluteIndex(L, -1);
	lua_pushvalue(L, 2);
	lua_setfield(L, return_fields, "resident");
	lua_pushboolean(L, true);
	lua_setfield(L, return_fields, "returning_seed");
	lua_pushvalue(L, carried);
	lua_setfield(L, return_fields, "return_item");
	lua_pushvalue(L, delivery_id);
	lua_setfield(L, return_fields, "return_delivery_id");
	pushPositionCopy(L, delivery_target);
	lua_setfield(L, return_fields, "return_target");
	callCore(L, "native_village_store_set_job_fields", {1, 3, return_fields}, 1);
	if (!lua_toboolean(L, -1))
		return returnSeedFailure(L, base);
	lua_pop(L, 1);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, 3);
	lua_setfield(L, -2, "returning_seed_job");
	callCore(L, "native_village_store_set_job_fields", {1, delivery_id, -1}, 1);
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}

int l_native_village_deposit_carried(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 4) != LUA_TNUMBER ||
			lua_type(L, 5) != LUA_TSTRING)
		return queueFailure(L, "invalid delivery");
	const int api = lua_upvalueindex(1);
	lua_createtable(L, 0, 5);
	const int requested_fields = absoluteIndex(L, -1);
	int field_index = 1;
	for (const char *name :
			{"jobs", "next_transfer", "perimeter_loops", "residents", "stockpile"}) {
		lua_pushstring(L, name);
		lua_rawseti(L, requested_fields, field_index++);
	}
	callCore(L, "native_village_store_fields", {1, requested_fields}, 1);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "unknown village");
	}
	const int village = absoluteIndex(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "unknown resident");
	}
	const int residents = absoluteIndex(L, -1);
	lua_pushvalue(L, 2);
	lua_gettable(L, residents);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "unknown resident");
	}
	const int resident = absoluteIndex(L, -1);
	const int jobs = [&]() {
		lua_getfield(L, village, "jobs");
		return absoluteIndex(L, -1);
	}();
	lua_newtable(L);
	const int receipt_holder = absoluteIndex(L, -1);
	for (int index = 1; index <= static_cast<int>(lua_objlen(L, jobs)); ++index) {
		lua_rawgeti(L, jobs, index);
		const int job = absoluteIndex(L, -1);
		lua_getfield(L, job, "id");
		const bool is_delivery = lua_rawequal(L, -1, 3);
		lua_pop(L, 1);
		if (is_delivery) {
			lua_getfield(L, job, "kind");
			const bool delivery = lua_type(L, -1) == LUA_TSTRING &&
								  std::string_view(lua_tostring(L, -1)) == "deliver";
			lua_pop(L, 1);
			if (delivery) {
				lua_getfield(L, job, "perimeter_retirement_receipt");
				if (lua_toboolean(L, -1))
					lua_setfield(L, receipt_holder, "receipt");
				else
					lua_pop(L, 1);
			}
		}
		lua_getfield(L, job, "kind");
		const bool planting = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "plant_wheat";
		lua_pop(L, 1);
		if (planting) {
			lua_getfield(L, job, "plant_phase");
			const bool prepared = lua_type(L, -1) == LUA_TSTRING &&
								  std::string_view(lua_tostring(L, -1)) == "prepared";
			lua_pop(L, 1);
			lua_getfield(L, job, "resident");
			const bool same_resident = lua_rawequal(L, -1, 2);
			lua_pop(L, 1);
			if (prepared && same_resident) {
				lua_settop(L, base);
				return queueFailure(L, "planting requires reconciliation");
			}
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, receipt_holder, "receipt");
	const int retirement_receipt = absoluteIndex(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool has_transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_transfer) {
		lua_settop(L, base);
		return queueFailure(L, "unreconciled transfer");
	}
	lua_getfield(L, resident, "carried");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int carried = absoluteIndex(L, -1);
	if (lua_type(L, carried) != LUA_TSTRING || lua_objlen(L, carried) == 0) {
		lua_settop(L, base);
		return queueFailure(L, "nothing carried");
	}
	if (!callApi(L, api, "has_job_lease", {1, 2, 3, 4}, 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "lease not held");
	}
	lua_pop(L, 1);
	if (!callApi(L, api, "get_active_resident", {1, 2}, 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "resident is not active");
	}
	const int object = absoluteIndex(L, -1);
	if (!callObjectMethod(L, object, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "resident is not active");
	}
	const int position = absoluteIndex(L, -1);
	lua_getfield(L, village, "stockpile");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "stockpile out of reach");
	}
	const int chest = absoluteIndex(L, -1);
	if (!callApi(L, api, "stockpile_target_in_range", {chest, position}, 1) ||
			!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "stockpile out of reach");
	}
	lua_pop(L, 1);
	if (!callApi(L, api, "get_stockpile", {1, 5}, 2) || !lua_istable(L, -2)) {
		const char *message = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1)
															 : "stockpile unavailable";
		std::string error(message);
		lua_settop(L, base);
		return queueFailure(L, error.c_str());
	}
	const int stacks = absoluteIndex(L, -2);
	if (!callApi(L, api, "get_stockpile_slot_locks", {1, 5}, 2) || !lua_istable(L, -2)) {
		const char *message = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1)
															 : "stockpile unavailable";
		std::string error(message);
		lua_settop(L, base);
		return queueFailure(L, error.c_str());
	}
	const int locks = absoluteIndex(L, -2);
	int destination_index = 0;
	int after = 0;
	const int stack_count = static_cast<int>(lua_objlen(L, stacks));
	for (int index = 1; index <= stack_count; ++index) {
		lua_rawgeti(L, locks, index);
		const bool locked = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (locked)
			continue;
		lua_rawgeti(L, stacks, index);
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			continue;
		}
		const int before = absoluteIndex(L, -1);
		lua_getglobal(L, "ItemStack");
		lua_pushvalue(L, before);
		lua_call(L, 1, 1);
		const int destination = absoluteIndex(L, -1);
		lua_getglobal(L, "ItemStack");
		lua_pushvalue(L, carried);
		lua_call(L, 1, 1);
		const int carried_stack = absoluteIndex(L, -1);
		if (!callObjectMethodWithArgument(
					L, destination, "item_fits", carried_stack, 1) ||
				!lua_toboolean(L, -1)) {
			lua_settop(L, before - 1);
			continue;
		}
		lua_pop(L, 1);
		lua_getglobal(L, "ItemStack");
		lua_pushvalue(L, carried);
		lua_call(L, 1, 1);
		const int addition = absoluteIndex(L, -1);
		if (!callObjectMethodWithArgument(L, destination, "add_item", addition, 1) ||
				lua_isnil(L, -1)) {
			lua_settop(L, before - 1);
			continue;
		}
		const int remainder = absoluteIndex(L, -1);
		if (!itemStackIsEmpty(L, remainder)) {
			lua_settop(L, before - 1);
			continue;
		}
		if (!callObjectMethod(L, destination, "to_string", 1) ||
				lua_type(L, -1) != LUA_TSTRING) {
			lua_settop(L, before - 1);
			continue;
		}
		destination_index = index;
		after = absoluteIndex(L, -1);
		break;
	}
	if (destination_index == 0) {
		lua_settop(L, base);
		return queueFailure(L, "stockpile full");
	}
	lua_getfield(L, village, "next_transfer");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 1);
	}
	const lua_Number sequence = lua_tonumber(L, -1);
	if (!std::isfinite(sequence) || std::floor(sequence) != sequence || sequence < 1 ||
			sequence > 2147483647) {
		lua_settop(L, base);
		return queueFailure(L, "transfer id limit reached");
	}
	const int sequence_index = absoluteIndex(L, -1);
	lua_pushnumber(L, sequence + 1);
	lua_setfield(L, village, "next_transfer");
	lua_createtable(L, 0, 9);
	const int transfer = absoluteIndex(L, -1);
	lua_pushvalue(L, sequence_index);
	lua_setfield(L, transfer, "id");
	lua_pushvalue(L, 3);
	lua_setfield(L, transfer, "job_id");
	lua_pushliteral(L, "prepared");
	lua_setfield(L, transfer, "phase");
	lua_pushinteger(L, destination_index);
	lua_setfield(L, transfer, "index");
	lua_rawgeti(L, stacks, destination_index);
	lua_setfield(L, transfer, "before");
	lua_pushvalue(L, after);
	lua_setfield(L, transfer, "after");
	lua_pushvalue(L, carried);
	lua_setfield(L, transfer, "carried_before");
	lua_pushliteral(L, "");
	lua_setfield(L, transfer, "carried_after");
	if (retirement_receipt && !lua_isnil(L, retirement_receipt)) {
		lua_pushvalue(L, retirement_receipt);
		lua_setfield(L, transfer, "perimeter_retirement_receipt");
	}
	lua_pushvalue(L, transfer);
	lua_setfield(L, resident, "transfer");
	lua_createtable(L, 0, 2);
	lua_pushnumber(L, sequence + 1);
	lua_setfield(L, -2, "next_transfer");
	lua_pushvalue(L, residents);
	lua_setfield(L, -2, "residents");
	callCore(L, "native_village_store_set_village_fields", {1, -1}, 1);
	const bool prepared_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!prepared_saved) {
		lua_settop(L, base);
		return queueFailure(L, "could not save stockpile deposit intent");
	}
	if (!callApi(L, api, "get_stockpile", {1, 5}, 2) || !lua_istable(L, -2)) {
		lua_settop(L, base);
		return queueFailure(L, "transfer prepared but destination changed");
	}
	const int refreshed = absoluteIndex(L, -2);
	if (!callApi(L, api, "get_stockpile_slot_locks", {1, 5, 2}, 2) ||
			!lua_istable(L, -2)) {
		lua_settop(L, base);
		return queueFailure(L, "transfer prepared but destination changed");
	}
	const int refreshed_locks = absoluteIndex(L, -2);
	if (!callApi(L, api, "has_job_lease", {1, 2, 3, 4}, 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "transfer prepared but destination changed");
	}
	lua_pop(L, 1);
	lua_rawgeti(L, refreshed, destination_index);
	lua_rawgeti(L, stacks, destination_index);
	const bool unchanged = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	lua_rawgeti(L, refreshed_locks, destination_index);
	const bool now_locked = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!unchanged || now_locked) {
		lua_settop(L, base);
		return queueFailure(L, "transfer prepared but destination changed");
	}
	callCore(L, "get_meta", {chest}, 1);
	const int metadata = absoluteIndex(L, -1);
	if (!callObjectMethod(L, metadata, "get_inventory", 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "stockpile unavailable");
	}
	const int inventory = absoluteIndex(L, -1);
	lua_getglobal(L, "ItemStack");
	lua_pushvalue(L, after);
	lua_call(L, 1, 1);
	const int replacement = absoluteIndex(L, -1);
	lua_pushliteral(L, "main");
	lua_pushinteger(L, destination_index);
	if (!callObjectMethodWithThreeArguments(
				L, inventory, "set_stack", -2, -1, replacement, 0)) {
		lua_settop(L, base);
		return queueFailure(L, "stockpile unavailable");
	}
	lua_pop(L, 3);
	lua_pushliteral(L, "committed");
	lua_setfield(L, transfer, "phase");
	lua_pushliteral(L, "");
	lua_setfield(L, resident, "carried");
	if (!callCore(L, "native_village_store_clear_returned_planting", {1, 2, carried, 3},
				1) ||
			!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return queueFailure(
				L, "deposit applied but returned planting could not be cleared");
	}
	lua_pop(L, 1);
	if (retirement_receipt && lua_toboolean(L, retirement_receipt)) {
		if (!callCore(L, "native_village_store_mark_perimeter_salvage",
					{1, retirement_receipt}, 1) ||
				!lua_toboolean(L, -1)) {
			lua_settop(L, base);
			return queueFailure(
					L, "deposit applied but perimeter salvage receipt is invalid");
		}
		lua_pop(L, 1);
	}
	lua_createtable(L, 0, 2);
	lua_pushliteral(L, "");
	lua_setfield(L, -2, "carried");
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	callCore(L, "native_village_store_set_resident_fields", {1, 2, -1}, 1);
	const bool committed_saved = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!committed_saved) {
		lua_settop(L, base);
		return queueFailure(
				L, "deposit applied but committed transfer could not be saved");
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	lua_pushnumber(L, sequence);
	return 2;
}

int l_native_village_queue_tool_pickup(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING ||
			(!lua_isnil(L, 2) && lua_type(L, 2) != LUA_TSTRING) ||
			lua_type(L, 3) != LUA_TSTRING || lua_objlen(L, 3) > 64 ||
			!validToolName(L, 4))
		return queueFailure(L, "invalid tool or actor");
	const int api = lua_upvalueindex(1);
	if (!callCore(L, "native_village_store_resident", {1, 2}, 1))
		return queueFailure(L, "unknown resident");
	const int resident = lua_isnil(L, 2) ? 0 : absoluteIndex(L, -1);
	if (!lua_isnil(L, 2) && !lua_istable(L, resident)) {
		lua_settop(L, base);
		return queueFailure(L, "unknown resident");
	}
	if (!lua_isnil(L, 2)) {
		lua_getfield(L, resident, "transfer");
		const bool has_transfer = !lua_isnil(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, resident, "carried");
		const bool carried = lua_toboolean(L, -1) &&
							 !(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
		lua_pop(L, 1);
		if (has_transfer || carried) {
			lua_settop(L, base);
			return queueFailure(L, "resident carrying or reconciling another item");
		}
	}
	const int name = 4;
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	lua_pushvalue(L, name);
	lua_gettable(L, -2);
	const int definition = absoluteIndex(L, -1);
	if (!lua_istable(L, definition)) {
		lua_settop(L, base);
		return queueFailure(L, "invalid tool or actor");
	}
	lua_getfield(L, definition, "type");
	const bool is_tool = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "tool";
	lua_pop(L, 1);
	if (!is_tool) {
		lua_settop(L, base);
		return queueFailure(L, "invalid tool or actor");
	}
	int object = 0;
	bool has_requested_tool = false;
	if (!lua_isnil(L, 2)) {
		if (callApi(L, api, "get_active_resident", {1, 2}, 1) && !lua_isnil(L, -1))
			object = absoluteIndex(L, -1);
		lua_getfield(L, resident, "inventory");
		if (lua_istable(L, -1)) {
			const int inventory = absoluteIndex(L, -1);
			for (int index = 1; index <= static_cast<int>(lua_objlen(L, inventory));
					++index) {
				lua_rawgeti(L, inventory, index);
				const int value = absoluteIndex(L, -1);
				has_requested_tool = itemStackNameEquals(L, value, name);
				lua_pop(L, 1);
				if (has_requested_tool)
					break;
			}
		}
		lua_pop(L, 1);
	}
	if (object != 0 && callObjectMethod(L, object, "get_wielded_item", 1) &&
			!lua_isnil(L, -1)) {
		const int wielded = absoluteIndex(L, -1);
		const bool wield_is_empty = itemStackIsEmpty(L, wielded);
		lua_pop(L, 1);
		if (!wield_is_empty) {
			bool has_empty_slot = false;
			lua_getfield(L, api, "resident_inventory_size");
			int slots = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : 8;
			lua_pop(L, 1);
			if (slots < 1 || slots > 64)
				slots = 8;
			lua_getfield(L, resident, "inventory");
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				lua_newtable(L);
			}
			const int inventory = absoluteIndex(L, -1);
			for (int index = 1; index <= slots; ++index) {
				lua_rawgeti(L, inventory, index);
				if (!lua_isstring(L, -1)) {
					lua_pop(L, 1);
					lua_pushliteral(L, "");
				}
				const bool empty = [&]() {
					lua_getglobal(L, "ItemStack");
					lua_pushvalue(L, -2);
					lua_call(L, 1, 1);
					const int stack = absoluteIndex(L, -1);
					const bool result = itemStackIsEmpty(L, stack);
					lua_pop(L, 1);
					return result;
				}();
				lua_pop(L, 1);
				if (empty) {
					has_empty_slot = true;
					break;
				}
			}
			lua_pop(L, 1);
			if (!has_empty_slot && !has_requested_tool) {
				lua_settop(L, base);
				return queueFailure(L, "no inventory slot to stow the held item");
			}
		}
	}
	lua_pushliteral(L, "fetch_tool");
	lua_pushliteral(L, "tool");
	lua_pushvalue(L, name);
	callCore(L, "native_village_store_has_job_field", {1, -3, -2, -1}, 1);
	const bool tool_queued = lua_toboolean(L, -1);
	lua_pop(L, 4);
	bool resident_queued = false;
	if (!lua_isnil(L, 2)) {
		lua_pushliteral(L, "fetch_tool");
		lua_pushliteral(L, "resident");
		lua_pushvalue(L, 2);
		callCore(L, "native_village_store_has_job_field", {1, -3, -2, -1}, 1);
		resident_queued = lua_toboolean(L, -1);
		lua_pop(L, 4);
	}
	if (tool_queued || resident_queued) {
		lua_settop(L, base);
		return queueFailure(L, "tool pickup already queued");
	}
	lua_Number priority = 70;
	if (lua_type(L, 5) == LUA_TNUMBER) {
		const lua_Number candidate = lua_tonumber(L, 5);
		if (std::isfinite(candidate) && std::floor(candidate) == candidate &&
				candidate >= 0 && candidate <= 100)
			priority = candidate;
	}
	lua_pushliteral(L, "stockpile");
	callCore(L, "native_village_store_field", {1, -1}, 1);
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "stockpile inaccessible");
	}
	const int stockpile = absoluteIndex(L, -1);
	if (!pushStockpileStanding(L, api, stockpile, 3)) {
		lua_settop(L, base);
		return queueFailure(L, "stockpile inaccessible");
	}
	const int standing = absoluteIndex(L, -1);
	lua_createtable(L, 0, 8);
	const int job = absoluteIndex(L, -1);
	lua_pushliteral(L, "fetch_tool");
	lua_setfield(L, job, "kind");
	setJobPositionFields(L, job, standing);
	lua_pushnumber(L, priority);
	lua_setfield(L, job, "priority");
	if (!lua_isnil(L, 2)) {
		lua_getfield(L, resident, "role");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "farmer");
		}
		lua_setfield(L, job, "role");
	} else {
		lua_pushliteral(L, "farmer");
		lua_setfield(L, job, "role");
	}
	lua_pushvalue(L, 2);
	lua_setfield(L, job, "resident");
	lua_pushvalue(L, 3);
	lua_setfield(L, job, "actor");
	lua_pushvalue(L, name);
	lua_setfield(L, job, "tool");
	lua_pushnumber(L, 1.9);
	lua_setfield(L, job, "reach");
	callCore(L, "native_village_store_append_job", {1, job}, 2);
	if (lua_isnil(L, -2)) {
		if (!lua_isnil(L, -1))
			return 2;
		lua_settop(L, base);
		return queueFailure(L, "job limit reached");
	}
	lua_pushvalue(L, -2);
	return 1;
}

int l_native_village_queue_wheat_seed_pickup(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_objlen(L, 3) > 64)
		return queueFailure(L, "invalid actor");
	const int api = lua_upvalueindex(1);
	if (!callCore(L, "native_village_store_resident", {1, 2}, 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "unknown resident");
	}
	const int resident = absoluteIndex(L, -1);
	lua_getfield(L, resident, "transfer");
	const bool has_transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	const bool carrying = lua_toboolean(L, -1) &&
						  !(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
	lua_pop(L, 1);
	if (has_transfer || carrying) {
		lua_settop(L, base);
		return queueFailure(L, "resident carrying or reconciling another item");
	}
	lua_pushliteral(L, "fetch_wheat_seed");
	lua_pushliteral(L, "resident");
	lua_pushvalue(L, 2);
	callCore(L, "native_village_store_has_job_field", {1, -3, -2, -1}, 1);
	const bool already_queued = lua_toboolean(L, -1);
	lua_pop(L, 4);
	if (already_queued) {
		lua_settop(L, base);
		return queueFailure(L, "seed pickup already queued");
	}
	lua_pushliteral(L, "stockpile");
	callCore(L, "native_village_store_field", {1, -1}, 1);
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return queueFailure(L, "stockpile inaccessible");
	}
	const int stockpile = absoluteIndex(L, -1);
	if (!pushStockpileStanding(L, api, stockpile, 3)) {
		lua_settop(L, base);
		return queueFailure(L, "stockpile inaccessible");
	}
	const int standing = absoluteIndex(L, -1);
	lua_createtable(L, 0, 8);
	const int job = absoluteIndex(L, -1);
	lua_pushliteral(L, "fetch_wheat_seed");
	lua_setfield(L, job, "kind");
	setJobPositionFields(L, job, standing);
	lua_pushinteger(L, 100);
	lua_setfield(L, job, "priority");
	lua_getfield(L, resident, "role");
	lua_setfield(L, job, "role");
	lua_pushvalue(L, 2);
	lua_setfield(L, job, "resident");
	lua_pushvalue(L, 3);
	lua_setfield(L, job, "actor");
	lua_pushnumber(L, 1.9);
	lua_setfield(L, job, "reach");
	if (!lua_isnil(L, 4))
		callCore(L, "native_village_store_append_job_dependent", {1, job, 4, 2}, 2);
	else
		callCore(L, "native_village_store_append_job", {1, job}, 2);
	if (lua_isnil(L, -2)) {
		if (!lua_isnil(L, -1))
			return 2;
		lua_settop(L, base);
		return queueFailure(L, "job limit reached");
	}
	lua_pushvalue(L, -2);
	return 1;
}

} // namespace

int ModApiFmMob::l_native_village_register_resident_transfer_queues(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_queue_delivery, 1);
	lua_setfield(L, 1, "queue_delivery");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_queue_tool_pickup, 1);
	lua_setfield(L, 1, "queue_tool_pickup");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_queue_wheat_seed_pickup, 1);
	lua_setfield(L, 1, "queue_wheat_seed_pickup");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_deposit_carried, 1);
	lua_setfield(L, 1, "deposit_carried");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_return_unplanted_seed, 1);
	lua_setfield(L, 1, "return_unplanted_seed");
	lua_getfield(L, 1, "return_unplanted_seed");
	lua_setfield(L, 1, "return_replant_cargo");
	return 0;
}
