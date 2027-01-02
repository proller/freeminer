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
int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

std::vector<int> pinArguments(lua_State *L, std::initializer_list<int> arguments)
{
	std::vector<int> pinned;
	pinned.reserve(arguments.size());
	for (int argument : arguments)
		pinned.push_back(absoluteIndex(L, argument));
	return pinned;
}

void pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		luaL_error(L, "native delivery queue dependency %s is unavailable", name);
}

void pushArguments(lua_State *L, const std::vector<int> &arguments)
{
	for (int argument : arguments)
		lua_pushvalue(L, argument);
}

void callCore(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	const std::vector<int> pinned = pinArguments(L, arguments);
	pushCoreFunction(L, name);
	pushArguments(L, pinned);
	lua_call(L, static_cast<int>(pinned.size()), results);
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

void pushPositionCopy(lua_State *L, int position)
{
	position = absoluteIndex(L, position);
	lua_createtable(L, 0, 3);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		lua_setfield(L, -2, axis);
	}
}

void setJobPosition(lua_State *L, int job, int standing)
{
	job = absoluteIndex(L, job);
	pushPositionCopy(L, standing);
	lua_setfield(L, job, "target");
}

int deliveryFailure(lua_State *L, int base, const char *message)
{
	lua_settop(L, base);
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}

bool isEmptyString(lua_State *L, int index)
{
	return lua_isnil(L, index) ||
		   (lua_type(L, index) == LUA_TSTRING && lua_objlen(L, index) == 0);
}

std::string itemName(lua_State *L, int value)
{
	value = absoluteIndex(L, value);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		luaL_error(L, "ItemStack constructor is unavailable");
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	const int stack = absoluteIndex(L, -1);
	lua_getfield(L, stack, "get_name");
	if (!lua_isfunction(L, -1))
		luaL_error(L, "ItemStack.get_name is unavailable");
	lua_pushvalue(L, stack);
	lua_call(L, 1, 1);
	std::size_t length = 0;
	const char *name = lua_tolstring(L, -1, &length);
	std::string result = name ? std::string(name, length) : std::string();
	lua_pop(L, 2);
	return result;
}

void setStringField(lua_State *L, int table, const char *name, const char *value)
{
	lua_pushstring(L, value);
	lua_setfield(L, table, name);
}

void setReceiptFields(lua_State *L, int job, int receipt)
{
	job = absoluteIndex(L, job);
	receipt = absoluteIndex(L, receipt);
	lua_getfield(L, receipt, "loop");
	lua_setfield(L, job, "perimeter_retire_loop");
	lua_getfield(L, receipt, "index");
	lua_setfield(L, job, "perimeter_retire_index");
	lua_createtable(L, 0, 2);
	const int copy = absoluteIndex(L, -1);
	lua_getfield(L, receipt, "loop");
	lua_setfield(L, copy, "loop");
	lua_getfield(L, receipt, "index");
	lua_setfield(L, copy, "index");
	lua_setfield(L, job, "perimeter_retirement_receipt");
}

int getDeliveryJobs(lua_State *L)
{
	lua_createtable(L, 0, 15);
	const int fields = absoluteIndex(L, -1);
	static const char *names[] = {"id", "kind", "resident", "actor", "source_job_id",
			"inventory_delivery", "priority", "perimeter_retirement_receipt",
			"perimeter_retire_loop", "perimeter_retire_index", "processed", "phase",
			"output", "delivery_job_id", "depends_on"};
	for (std::size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
		lua_pushstring(L, names[i]);
		lua_rawseti(L, fields, static_cast<int>(i + 1));
	}
	callCore(L, "native_village_store_jobs", {1, fields}, 1);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	return absoluteIndex(L, -1);
}

bool sameField(lua_State *L, int table, const char *field, int value)
{
	table = absoluteIndex(L, table);
	value = absoluteIndex(L, value);
	lua_getfield(L, table, field);
	const bool equal = lua_rawequal(L, -1, value);
	lua_pop(L, 1);
	return equal;
}

bool hasSourceOutput(lua_State *L, int job)
{
	job = absoluteIndex(L, job);
	const std::string kind = fieldString(L, job, "kind");
	if (kind == "process") {
		lua_getfield(L, job, "processed");
	} else if (kind == "cook" && fieldString(L, job, "phase") == "to_stock") {
		lua_getfield(L, job, "output");
	} else {
		return false;
	}
	const bool available = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return available;
}

void copySourceJob(lua_State *L, int source)
{
	source = absoluteIndex(L, source);
	lua_createtable(L, 0, 8);
	const int copy = absoluteIndex(L, -1);
	for (const char *name : {"id", "kind", "processed", "phase", "output", "resident",
				 "actor", "depends_on", "delivery_job_id"}) {
		lua_getfield(L, source, name);
		lua_setfield(L, copy, name);
	}
}

std::string deliveryArgumentTypes(lua_State *L)
{
	std::string message = "invalid delivery request (";
	for (int i = 1; i <= 6; ++i) {
		if (i > 1)
			message += ",";
		const int type = lua_type(L, i);
		const char *name = lua_typename(L, type);
		message += name ? name : "none";
		if (type == LUA_TSTRING) {
			message += ":";
			message += std::to_string(lua_objlen(L, i));
		}
	}
	message += ")";
	return message;
}

int nativeVillageQueueDelivery(lua_State *L)
{
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_objlen(L, 3) > 64 ||
			(!lua_isnoneornil(L, 4) && lua_type(L, 4) != LUA_TNUMBER) ||
			(!lua_isnoneornil(L, 6) && !lua_istable(L, 6))) {
		const std::string message = deliveryArgumentTypes(L);
		return deliveryFailure(L, base, message.c_str());
	}
	const int api = lua_upvalueindex(1);
	const bool has_source_id = !lua_isnoneornil(L, 4);
	const bool inventory_delivery = lua_toboolean(L, 5) != 0;
	const bool has_receipt = !lua_isnoneornil(L, 6);
	callCore(L, "native_village_store_resident", {1, 2}, 1);
	if (!lua_istable(L, -1))
		return deliveryFailure(L, base, "unknown resident");
	const int resident = absoluteIndex(L, -1);
	const bool has_carry = [&]() {
		lua_getfield(L, resident, "carried");
		const bool result = !isEmptyString(L, -1);
		lua_pop(L, 1);
		return result;
	}();
	const bool has_transfer = [&]() {
		lua_getfield(L, resident, "transfer");
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	}();
	if (!has_source_id && !inventory_delivery && !has_receipt && !has_carry)
		return deliveryFailure(L, base, "nothing carried");
	if (has_source_id && (!std::isfinite(lua_tonumber(L, 4)) || lua_tonumber(L, 4) < 1 ||
								 std::floor(lua_tonumber(L, 4)) != lua_tonumber(L, 4)))
		return deliveryFailure(L, base, "invalid delivery source");

	lua_pushliteral(L, "perimeter_loops");
	callCore(L, "native_village_store_field", {1, -1}, 1);
	lua_remove(L, -2);
	const int perimeter_loops = absoluteIndex(L, -1);
	lua_pushliteral(L, "stockpile");
	callCore(L, "native_village_store_field", {1, -1}, 1);
	lua_remove(L, -2);
	const int stockpile = absoluteIndex(L, -1);
	const int jobs = getDeliveryJobs(L);
	int source = 0;
	if (has_source_id) {
		lua_pushnil(L);
		while (lua_next(L, jobs) != 0) {
			const int candidate = absoluteIndex(L, -1);
			if (lua_istable(L, candidate) && sameField(L, candidate, "id", 4)) {
				if (!hasSourceOutput(L, candidate) ||
						!sameField(L, candidate, "resident", 2) ||
						!sameField(L, candidate, "actor", 3)) {
					lua_pop(L, 2);
					return deliveryFailure(L, base, "production source unavailable");
				}
				copySourceJob(L, candidate);
				lua_replace(L, candidate);
				lua_remove(L, candidate - 1);
				source = absoluteIndex(L, -1);
				break;
			}
			lua_pop(L, 1);
		}
		if (!source)
			return deliveryFailure(L, base, "production source unavailable");
		const std::string output = fieldString(L, source,
				fieldString(L, source, "kind") == "process" ? "processed" : "output");
		if (has_carry) {
			lua_getfield(L, resident, "carried");
			const bool same_output = lua_type(L, -1) == LUA_TSTRING &&
									 output == std::string(lua_tostring(L, -1));
			lua_pop(L, 1);
			if (!same_output)
				return deliveryFailure(L, base, "resident carries a different item");
		} else if (!has_transfer) {
			return deliveryFailure(L, base, "production output is no longer carried");
		}
	}

	if (has_receipt) {
		const int receipt = absoluteIndex(L, 6);
		lua_getfield(L, receipt, "loop");
		const bool loop_id_valid = lua_type(L, -1) == LUA_TSTRING;
		const int loop_id = absoluteIndex(L, -1);
		lua_getfield(L, receipt, "index");
		const lua_Number receipt_index = lua_tonumber(L, -1);
		const bool index_valid = lua_type(L, -1) == LUA_TNUMBER &&
								 std::isfinite(receipt_index) &&
								 std::floor(receipt_index) == receipt_index;
		const int index_value = absoluteIndex(L, -1);
		lua_getfield(L, resident, "carried");
		const int carried_stack = absoluteIndex(L, -1);
		const std::string carried_name = itemName(L, carried_stack);
		lua_pop(L, 1);
		if (!loop_id_valid || !index_valid || !has_carry ||
				carried_name != "default:fence_wood" || !lua_istable(L, perimeter_loops))
			return deliveryFailure(L, base, "invalid perimeter salvage delivery");
		lua_pushvalue(L, loop_id);
		lua_gettable(L, perimeter_loops);
		const int loop = absoluteIndex(L, -1);
		if (!lua_istable(L, loop))
			return deliveryFailure(L, base, "invalid perimeter salvage delivery");
		lua_getfield(L, loop, "retirement");
		const int retirement = absoluteIndex(L, -1);
		if (!lua_istable(L, retirement))
			return deliveryFailure(L, base, "invalid perimeter salvage delivery");
		const std::string phase = fieldString(L, retirement, "phase");
		lua_getfield(L, retirement, "next_index");
		const bool same_index =
				lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == receipt_index;
		lua_pop(L, 1);
		lua_getfield(L, retirement, "removed");
		if (lua_istable(L, -1)) {
			lua_pushvalue(L, index_value);
			lua_gettable(L, -2);
		} else {
			lua_pushnil(L);
		}
		const bool removed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		if ((phase != "removing" && phase != "rollback") || !same_index || !removed)
			return deliveryFailure(L, base, "invalid perimeter salvage delivery");
	}

	if (!has_carry && !has_transfer && !source && inventory_delivery) {
		if (!callApi(L, api, "resident_inventory_deliverable_count", {resident}, 1) ||
				!lua_isnumber(L, -1) || lua_tonumber(L, -1) <= 0)
			return deliveryFailure(L, base, "nothing carried");
		lua_pop(L, 1);
	}
	if (source && has_carry) {
		const char *output_field =
				fieldString(L, source, "kind") == "process" ? "processed" : "output";
		const std::string output = fieldString(L, source, output_field);
		lua_getfield(L, resident, "carried");
		const bool same_output = lua_type(L, -1) == LUA_TSTRING &&
								 output == std::string(lua_tostring(L, -1));
		lua_pop(L, 1);
		if (!same_output)
			return deliveryFailure(L, base, "resident carries a different item");
	}

	int existing_delivery = 0;
	lua_pushnil(L);
	while (lua_next(L, jobs) != 0) {
		const int candidate = absoluteIndex(L, -1);
		if (lua_istable(L, candidate) && fieldString(L, candidate, "kind") == "deliver" &&
				sameField(L, candidate, "resident", 2)) {
			lua_pushvalue(L, candidate);
			lua_replace(L, candidate);
			lua_remove(L, candidate - 1);
			existing_delivery = absoluteIndex(L, -1);
			break;
		}
		lua_pop(L, 1);
	}
	if (existing_delivery) {
		lua_getfield(L, existing_delivery, "source_job_id");
		const bool has_existing_source = !lua_isnil(L, -1);
		const bool same_source = !has_existing_source || lua_rawequal(L, -1, 4);
		lua_pop(L, 1);
		if (!source) {
			const bool same_actor = sameField(L, existing_delivery, "actor", 3);
			lua_getfield(L, existing_delivery, "perimeter_retirement_receipt");
			const bool existing_receipt = !lua_isnil(L, -1);
			lua_pop(L, 1);
			if (inventory_delivery && !has_existing_source && !existing_receipt &&
					same_actor) {
				lua_createtable(L, 0, 2);
				const int changes = absoluteIndex(L, -1);
				lua_pushboolean(L, true);
				lua_setfield(L, changes, "inventory_delivery");
				lua_getfield(L, existing_delivery, "priority");
				const lua_Number old_priority =
						lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
				lua_pop(L, 1);
				lua_pushnumber(L, std::max<lua_Number>(old_priority, 90));
				lua_setfield(L, changes, "priority");
				callCore(L, "native_village_store_set_job_fields", {1, -2, changes}, 1);
				if (!lua_toboolean(L, -1))
					return deliveryFailure(
							L, base, "could not upgrade inventory delivery");
				lua_pop(L, 1);
				lua_getfield(L, existing_delivery, "id");
				return 1;
			}
			if (has_receipt && !has_existing_source && !existing_receipt && same_actor) {
				lua_createtable(L, 0, 3);
				const int changes = absoluteIndex(L, -1);
				setReceiptFields(L, changes, 6);
				callCore(L, "native_village_store_set_job_fields", {1, -2, changes}, 1);
				if (!lua_toboolean(L, -1))
					return deliveryFailure(L, base, "could not tag salvage delivery");
				lua_pop(L, 1);
				lua_getfield(L, existing_delivery, "id");
				return 1;
			}
			return deliveryFailure(L, base, "delivery already queued");
		}
		if (!same_source)
			return deliveryFailure(L, base, "delivery belongs to another job");
		lua_getfield(L, source, "depends_on");
		const int old_dependencies = absoluteIndex(L, -1);
		lua_createtable(L, 16, 0);
		const int dependencies = absoluteIndex(L, -1);
		lua_getfield(L, existing_delivery, "id");
		const int dependency_id = absoluteIndex(L, -1);
		int count = 0;
		bool has_dependency = false;
		if (lua_istable(L, old_dependencies)) {
			for (int i = 1; i <= static_cast<int>(lua_objlen(L, old_dependencies)); ++i) {
				lua_rawgeti(L, old_dependencies, i);
				if (lua_rawequal(L, -1, dependency_id))
					has_dependency = true;
				++count;
				lua_rawseti(L, dependencies, i);
			}
		}
		lua_pop(L, 1);
		if (!has_dependency && count >= 16)
			return deliveryFailure(L, base, "production prerequisite limit reached");
		if (!has_dependency) {
			lua_pushvalue(L, dependency_id);
			lua_rawseti(L, dependencies, count + 1);
		}
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, 4);
		lua_setfield(L, -2, "source_job_id");
		callCore(L, "native_village_store_set_job_fields", {1, existing_delivery, -1}, 1);
		if (!lua_toboolean(L, -1))
			return deliveryFailure(L, base, "could not link production delivery");
		lua_pop(L, 2);
		lua_createtable(L, 0, 2);
		lua_pushvalue(L, dependencies);
		lua_setfield(L, -2, "depends_on");
		lua_getfield(L, existing_delivery, "id");
		lua_setfield(L, -2, "delivery_job_id");
		callCore(L, "native_village_store_set_job_fields", {1, 4, -1}, 1);
		if (!lua_toboolean(L, -1))
			return deliveryFailure(L, base, "could not link production delivery");
		lua_pop(L, 1);
		lua_getfield(L, existing_delivery, "id");
		return 1;
	}

	if (source && !has_carry && !has_transfer)
		return deliveryFailure(L, base, "production output is no longer carried");
	if (!lua_istable(L, stockpile))
		return deliveryFailure(L, base, "stockpile inaccessible");
	if (!callApi(L, api, "find_stockpile_standing", {stockpile, 3}, 1) ||
			!lua_istable(L, -1))
		return deliveryFailure(L, base, "stockpile inaccessible");
	const int standing = absoluteIndex(L, -1);
	lua_createtable(L, 0, 10);
	const int job = absoluteIndex(L, -1);
	setStringField(L, job, "kind", "deliver");
	setJobPosition(L, job, standing);
	lua_pushinteger(L, inventory_delivery ? 90 : 60);
	lua_setfield(L, job, "priority");
	lua_getfield(L, resident, "role");
	lua_setfield(L, job, "role");
	lua_pushvalue(L, 2);
	lua_setfield(L, job, "resident");
	lua_pushvalue(L, 3);
	lua_setfield(L, job, "actor");
	lua_pushinteger(L, 1);
	lua_setfield(L, job, "reach");
	if (inventory_delivery) {
		lua_pushboolean(L, true);
		lua_setfield(L, job, "inventory_delivery");
	}
	if (has_receipt)
		setReceiptFields(L, job, 6);
	if (source && has_receipt) {
		lua_getfield(L, source, "depends_on");
		const int dependencies = absoluteIndex(L, -1);
		const int count = lua_istable(L, dependencies)
								  ? static_cast<int>(lua_objlen(L, dependencies))
								  : 0;
		lua_pop(L, 1);
		if (count >= 16)
			return deliveryFailure(L, base, "production prerequisite limit reached");
	}
	if (source) {
		lua_pushvalue(L, 4);
		lua_setfield(L, job, "source_job_id");
		if (!has_receipt) {
			callCore(
					L, "native_village_store_append_job_to_source", {1, job, 4, 2, 3}, 2);
			if (lua_isnil(L, -2)) {
				if (!lua_isnil(L, -1))
					return 2;
				return deliveryFailure(L, base, "job limit reached");
			}
			lua_pushvalue(L, -2);
			return 1;
		}
	}
	callCore(L, "native_village_store_append_job", {1, job}, 2);
	if (lua_isnil(L, -2)) {
		if (!lua_isnil(L, -1))
			return 2;
		return deliveryFailure(L, base, "job limit reached");
	}
	const int appended_id = absoluteIndex(L, -2);
	if (source) {
		lua_getfield(L, source, "depends_on");
		const int old_dependencies = absoluteIndex(L, -1);
		const int count = lua_istable(L, old_dependencies)
								  ? static_cast<int>(lua_objlen(L, old_dependencies))
								  : 0;
		lua_createtable(L, count + 1, 0);
		const int dependencies = absoluteIndex(L, -1);
		for (int i = 1; i <= count; ++i) {
			lua_rawgeti(L, old_dependencies, i);
			lua_rawseti(L, dependencies, i);
		}
		lua_pushvalue(L, appended_id);
		lua_rawseti(L, dependencies, count + 1);
		lua_createtable(L, 0, 2);
		lua_pushvalue(L, appended_id);
		lua_setfield(L, -2, "delivery_job_id");
		lua_pushvalue(L, dependencies);
		lua_setfield(L, -2, "depends_on");
		callCore(L, "native_village_store_set_job_fields", {1, 4, -1}, 1);
		if (!lua_toboolean(L, -1))
			return deliveryFailure(L, base, "could not save production delivery");
		lua_pop(L, 1);
	}
	lua_pushvalue(L, appended_id);
	return 1;
}
} // namespace

int ModApiFmMob::l_native_village_queue_delivery(lua_State *L)
{
	return nativeVillageQueueDelivery(L);
}
