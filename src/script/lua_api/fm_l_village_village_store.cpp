// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace
{
using namespace FmVillageLua;

std::unordered_map<lua_State *, int> g_village_store_callbacks;

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

int callCoreAll(lua_State *L, const char *name, std::initializer_list<int> arguments)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	const int call_top = lua_gettop(L);
	const int arg_count = static_cast<int>(arguments.size());
	lua_call(L, arg_count, LUA_MULTRET);
	return lua_gettop(L) - call_top + 1 + arg_count;
}

int callApiAll(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	api = absoluteIndex(L, api);
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	const int call_top = lua_gettop(L);
	const int arg_count = static_cast<int>(arguments.size());
	lua_call(L, arg_count, LUA_MULTRET);
	return lua_gettop(L) - call_top + 1 + arg_count;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool fieldEqualsString(lua_State *L, int table, const char *name, const char *expected)
{
	lua_getfield(L, table, name);
	lua_pushstring(L, expected);
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
}

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

std::string stringValue(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TSTRING)
		return std::string();
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	return text ? std::string(text, length) : std::string();
}

std::string valueText(lua_State *L, int index)
{
	return luaValueString(L, index);
}

bool validIdValue(lua_State *L, int value)
{
	value = absoluteIndex(L, value);
	if (lua_type(L, value) != LUA_TSTRING)
		return false;
	const std::string text = stringValue(L, value);
	if (text.empty() || text.size() > 64)
		return false;
	for (unsigned char c : text) {
		if (!std::isalnum(c) && c != '_' && c != '-')
			return false;
	}
	return true;
}

bool positionValue(lua_State *L, int value, bool fractional, double max_coord)
{
	value = absoluteIndex(L, value);
	if (!lua_istable(L, value))
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, value, axis);
		const bool type_ok = lua_type(L, -1) == LUA_TNUMBER;
		const double number = type_ok ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (!type_ok || number != number ||
				(!fractional && std::floor(number) != number) || number < -max_coord ||
				number > max_coord)
			return false;
	}
	return true;
}

void pushPositionCopyValidated(lua_State *L, int source)
{
	source = absoluteIndex(L, source);
	lua_createtable(L, 0, 3);
	const int result = absoluteIndex(L, -1);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, source, axis);
		lua_setfield(L, result, axis);
	}
}

void pushDeepCopy(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TTABLE) {
		lua_pushvalue(L, index);
		return;
	}
	lua_createtable(L, 0, 0);
	const int destination = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, index) != 0) {
		const int value_top = lua_gettop(L);
		const int key = absoluteIndex(L, value_top - 1);
		const int value = absoluteIndex(L, value_top);
		pushDeepCopy(L, value);
		lua_pushvalue(L, key);
		lua_insert(L, -2);
		lua_settable(L, destination);
		lua_pop(L, 1); // value; keep key
	}
}

int villageStoreValidId(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	lua_pushboolean(L, validIdValue(L, 1) ? 1 : 0);
	return 1;
}

int villageStorePosition(lua_State *L)
{
	const int max_index = lua_upvalueindex(1);
	const double max_coord = lua_isnumber(L, max_index) ? lua_tonumber(L, max_index) : 0;
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	const bool fractional = lua_gettop(L) >= 2 && lua_toboolean(L, 2) != 0;
	if (!positionValue(L, 1, fractional, max_coord)) {
		lua_pushnil(L);
		return 1;
	}
	pushPositionCopyValidated(L, 1);
	return 1;
}

int villageStoreCopy(lua_State *L)
{
	if (lua_gettop(L) < 1) {
		lua_pushnil(L);
		return 1;
	}
	pushDeepCopy(L, 1);
	return 1;
}

int villageStoreLoad(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	return callCoreAll(L, "native_village_store_load", {1});
}

int villageStoreSave(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	const int village = 1;
	if (!hasCoreFunction(L, "native_village_store_save")) {
		lua_pushboolean(L, 0);
		return 1;
	}
	callCoreResults(L, "native_village_store_save", {village}, 1);
	const bool ok = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!ok && hasCoreFunction(L, "log")) {
		std::string id_text = "nil";
		if (lua_toboolean(L, village) && lua_istable(L, village)) {
			lua_getfield(L, village, "id");
			if (!lua_isnil(L, -1))
				id_text = valueText(L, -1);
			lua_pop(L, 1);
		}
		const std::string message =
				"[freeminer_villagers] failed to save village " + id_text;
		lua_pushliteral(L, "error");
		lua_pushlstring(L, message.data(), message.size());
		callCoreResults(L, "log", {-2, -1}, 0);
		lua_pop(L, 2);
	}
	lua_pushboolean(L, ok ? 1 : 0);
	return 1;
}

int villageStoreSamePosition(lua_State *L)
{
	if (lua_gettop(L) < 2) {
		lua_pushboolean(L, 0);
		return 1;
	}
	const bool same = lua_istable(L, 1) && lua_istable(L, 2) &&
					  fieldEqualsField(L, 1, "x", 2, "x") &&
					  fieldEqualsField(L, 1, "y", 2, "y") &&
					  fieldEqualsField(L, 1, "z", 2, "z");
	lua_pushboolean(L, same ? 1 : 0);
	return 1;
}

int villageStoreExpire(lua_State *L)
{
	const int deps = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	const int id = 1;
	lua_getfield(L, deps, "leases");
	const int leases = absoluteIndex(L, -1);
	if (!lua_istable(L, leases)) {
		lua_pushliteral(L, "error");
		lua_pushliteral(L, "village lease table unavailable");
		callCoreResults(L, "log", {-2, -1}, 0);
		return 2;
	}
	lua_pushvalue(L, id);
	lua_gettable(L, leases);
	int entries = 0;
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		entries = absoluteIndex(L, -1);
	} else {
		lua_pop(L, 1);
		lua_newtable(L);
		entries = absoluteIndex(L, -1);
		lua_pushvalue(L, id);
		lua_pushvalue(L, entries);
		lua_settable(L, leases);
	}
	callCoreResults(L, "get_us_time", {}, 1);
	const double now = (lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0) / 1000000.0;
	lua_pop(L, 1);
	lua_createtable(L, 0, 0);
	const int removals = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, entries) != 0) {
		const int value_top = lua_gettop(L);
		const int key = absoluteIndex(L, value_top - 1);
		const int lease = absoluteIndex(L, value_top);
		bool expired = false;
		if (lua_istable(L, lease)) {
			lua_getfield(L, lease, "expires");
			expired = lua_isnumber(L, -1) && lua_tonumber(L, -1) <= now;
			lua_pop(L, 1);
		}
		if (expired) {
			lua_pushvalue(L, key);
			rawArrayAppend(L, removals, -1);
			lua_pop(L, 1);
		}
		lua_settop(L, value_top - 1);
	}
	for (std::size_t index = 1, count = lua_objlen(L, removals); index <= count;
			++index) {
		lua_rawgeti(L, removals, static_cast<lua_Integer>(index));
		lua_pushvalue(L, -1);
		lua_pushnil(L);
		lua_settable(L, entries);
		lua_pop(L, 1);
	}
	lua_pushvalue(L, entries);
	lua_pushnumber(L, now);
	return 2;
}

bool equalSavedValues(lua_State *L, int first, int second, int *visited)
{
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	if (lua_type(L, first) != lua_type(L, second))
		return false;
	if (lua_type(L, first) == LUA_TTABLE) {
		++(*visited);
		if (*visited > 8192)
			return false;
		lua_pushnil(L);
		while (lua_next(L, first) != 0) {
			const int value_top = lua_gettop(L);
			const int key = absoluteIndex(L, value_top - 1);
			const int value = absoluteIndex(L, value_top);
			lua_pushvalue(L, key);
			lua_rawget(L, second);
			const int other = absoluteIndex(L, -1);
			const bool ok =
					!lua_isnil(L, other) && equalSavedValues(L, value, other, visited);
			lua_pop(L, 2); // other, value; keep key
			if (!ok)
				return false;
		}
		lua_pushnil(L);
		while (lua_next(L, second) != 0) {
			const int value_top = lua_gettop(L);
			const int key = absoluteIndex(L, value_top - 1);
			lua_pushvalue(L, key);
			lua_rawget(L, first);
			const bool present = !lua_isnil(L, -1);
			lua_pop(L, 2);
			if (!present)
				return false;
		}
		return true;
	}
	return luaValuesEqual(L, first, second);
}

int verifyOperation(lua_State *L)
{
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	const int village_id = 1;
	const int operation_id = 2;
	const int expected = 3;
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "native_village_store_load");
	lua_pushvalue(L, village_id);
	const bool pcall_ok = lua_pcall(L, 1, 2, 0) == 0;
	if (!pcall_ok) {
		const std::string error = luaValueString(L, -1);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	const int error_index = absoluteIndex(L, -1);
	const int village = absoluteIndex(L, -2);
	if (!lua_toboolean(L, village)) {
		lua_pushnil(L);
		if (lua_toboolean(L, error_index))
			lua_pushvalue(L, error_index);
		else
			lua_pushliteral(L, "village record unavailable");
		return 2;
	}
	lua_getfield(L, village, "operations");
	int actual = 0;
	if (lua_istable(L, -1)) {
		lua_pushvalue(L, operation_id);
		lua_gettable(L, -2);
		if (lua_isnil(L, -1)) {
			lua_pushboolean(L, 0);
			return 1;
		}
		actual = absoluteIndex(L, -1);
	} else {
		lua_pushboolean(L, 0);
		return 1;
	}
	int visited = 0;
	if (!lua_istable(L, actual) || !equalSavedValues(L, expected, actual, &visited)) {
		lua_pushnil(L);
		lua_pushliteral(L, "operation ID contains a conflicting record");
		return 2;
	}
	lua_pushboolean(L, 1);
	return 1;
}

int registerVillageCreatedCallback(lua_State *L)
{
	if (lua_gettop(L) < 1 || lua_type(L, 1) != LUA_TFUNCTION)
		return luaL_error(L, "invalid village creation callback");
	const int ref = g_village_store_callbacks[L];
	lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
	rawArrayAppend(L, -1, 1);
	lua_pop(L, 1);
	return 0;
}

int notifyVillageCreated(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int id = 1;
	const int meeting = 2;
	if (hasApiFunction(L, api, "_on_village_created"))
		callApiResults(L, api, "_on_village_created", {id, meeting}, 0);
	const int ref = g_village_store_callbacks[L];
	lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
	const int callbacks = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, callbacks); index <= count;
			++index) {
		lua_rawgeti(L, callbacks, static_cast<lua_Integer>(index));
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushvalue(L, id);
		lua_pushvalue(L, meeting);
		const bool ok = lua_pcall(L, 2, 0, 0) == 0;
		if (!ok) {
			const std::string error = luaValueString(L, -1);
			const std::string message =
					"[freeminer_villagers] village creation callback failed: " + error;
			lua_pushliteral(L, "error");
			lua_pushlstring(L, message.data(), message.size());
			callCoreResults(L, "log", {-2, -1}, 0);
			lua_pop(L, 2);
		}
	}
	return 0;
}

int appendJob(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village = 1;
	const int job = 2;
	lua_getfield(L, village, "jobs");
	const int jobs = absoluteIndex(L, -1);
	lua_getfield(L, village, "next_job");
	const int next_job = absoluteIndex(L, -1);
	const bool jobs_ok = lua_istable(L, jobs) && lua_objlen(L, jobs) < 512;
	const bool next_ok =
			lua_type(L, next_job) == LUA_TNUMBER &&
			lua_tonumber(L, next_job) == std::floor(lua_tonumber(L, next_job)) &&
			lua_tonumber(L, next_job) >= 1 && lua_tonumber(L, next_job) <= 2147483647;
	if (!jobs_ok || !next_ok) {
		lua_pushnil(L);
		lua_pushliteral(L, "job limit reached");
		return 2;
	}
	lua_pushvalue(L, next_job);
	lua_setfield(L, job, "id");
	setNumberField(L, village, "next_job", lua_tonumber(L, next_job) + 1.0);
	rawArrayAppend(L, jobs, job);
	lua_pushvalue(L, next_job);
	return 1;
}

void removeLastJob(lua_State *L, int jobs)
{
	const int count = static_cast<int>(lua_objlen(L, jobs));
	lua_getglobal(L, "table");
	const int lib = absoluteIndex(L, -1);
	lua_getfield(L, lib, "remove");
	lua_pushvalue(L, jobs);
	lua_pushnumber(L, count);
	lua_call(L, 2, 0);
}

int appendJobSaved(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village = 1;
	const int job = 2;
	const bool goal_job =
			truthyField(L, job, "goal_key") || truthyField(L, job, "goal_step");
	const bool have_village_id = truthyField(L, village, "id");
	if (!goal_job && have_village_id) {
		lua_getfield(L, village, "id");
		const int village_id = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_append_job", {village_id, job}, 1);
		const int id = absoluteIndex(L, -1);
		if (!lua_toboolean(L, id)) {
			lua_pushnil(L);
			lua_pushliteral(L, "village storage unavailable");
			return 2;
		}
		lua_pushvalue(L, id);
		lua_setfield(L, job, "id");
		lua_getfield(L, village, "jobs");
		rawArrayAppend(L, -1, job);
		lua_pop(L, 1);
		setNumberField(L, village, "next_job",
				(lua_isnumber(L, id) ? lua_tonumber(L, id) : 0.0) + 1.0);
		lua_pushvalue(L, id);
		return 1;
	}
	callApiResults(L, api, "append_job", {village, job}, 2);
	const int err = absoluteIndex(L, -1);
	const int id = absoluteIndex(L, -2);
	if (!lua_toboolean(L, id)) {
		lua_pushnil(L);
		lua_pushvalue(L, err);
		return 2;
	}
	int goal_change = 0;
	if (goal_job) {
		if (!hasApiFunction(L, api, "_mark_goal_job_queued")) {
			lua_getfield(L, village, "jobs");
			removeLastJob(L, absoluteIndex(L, -1));
			lua_pushvalue(L, id);
			lua_setfield(L, village, "next_job");
			lua_pushnil(L);
			lua_setfield(L, job, "id");
			lua_pushnil(L);
			lua_pushliteral(L, "goal job support is unavailable");
			return 2;
		}
		callApiResults(L, api, "_mark_goal_job_queued", {village, job}, 2);
		const int mark_error = absoluteIndex(L, -1);
		const int marked = absoluteIndex(L, -2);
		const bool marked_false =
				lua_type(L, marked) == LUA_TBOOLEAN && !lua_toboolean(L, marked);
		if (marked_false) {
			lua_getfield(L, village, "jobs");
			removeLastJob(L, absoluteIndex(L, -1));
			lua_pushvalue(L, id);
			lua_setfield(L, village, "next_job");
			lua_pushnil(L);
			lua_setfield(L, job, "id");
			lua_pushnil(L);
			lua_pushvalue(L, mark_error);
			return 2;
		}
		if (lua_toboolean(L, marked))
			goal_change = absoluteIndex(L, marked);
	}
	callApiResults(L, api, "_save", {village}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_getfield(L, village, "jobs");
		const int jobs = absoluteIndex(L, -1);
		for (std::size_t index = lua_objlen(L, jobs); index >= 1; --index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			const bool match = lua_istable(L, -1) && fieldEqualsValue(L, -1, "id", id);
			if (match) {
				lua_getglobal(L, "table");
				const int lib = absoluteIndex(L, -1);
				lua_getfield(L, lib, "remove");
				lua_pushvalue(L, jobs);
				lua_pushnumber(L, static_cast<double>(index));
				lua_call(L, 2, 0);
				break;
			}
			lua_pop(L, 1);
		}
		lua_pushnil(L);
		lua_setfield(L, job, "id");
		lua_getfield(L, village, "next_job");
		const bool next_matches = lua_isnumber(L, -1) && lua_isnumber(L, id) &&
								  lua_tonumber(L, -1) == lua_tonumber(L, id) + 1.0;
		lua_pop(L, 1);
		if (next_matches) {
			lua_pushvalue(L, id);
			lua_setfield(L, village, "next_job");
		}
		if (goal_change) {
			lua_getfield(L, goal_change, "step");
			const int step = absoluteIndex(L, -1);
			lua_getfield(L, goal_change, "status");
			lua_setfield(L, step, "status");
			lua_getfield(L, goal_change, "job_id");
			lua_setfield(L, step, "job_id");
			lua_getfield(L, goal_change, "priority");
			lua_setfield(L, job, "priority");
		}
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	lua_pushvalue(L, id);
	return 1;
}

int resolveTransfer(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	const int village_id = 1;
	const int resident_id = 2;
	const int actor = 3;
	callCoreResults(L, "native_village_store_load", {village_id}, 1);
	const int village = absoluteIndex(L, -1);
	int transfer = 0;
	if (lua_toboolean(L, village) && lua_istable(L, village)) {
		lua_getfield(L, village, "residents");
		if (lua_istable(L, -1)) {
			lua_pushvalue(L, resident_id);
			lua_gettable(L, -2);
			if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
				lua_getfield(L, -1, "transfer");
				if (lua_toboolean(L, -1) && lua_istable(L, -1))
					transfer = absoluteIndex(L, -1);
			}
		}
	}
	if (!transfer) {
		lua_pushboolean(L, 1);
		return 1;
	}
	const std::string kind = stringField(L, transfer, "kind");
	if (kind == "dropped") {
		if (fieldEqualsString(L, transfer, "phase", "committed") &&
				fieldEqualsString(L, transfer, "after", "")) {
			lua_getfield(L, transfer, "id");
			const int transfer_id = absoluteIndex(L, -1);
			return callApiAll(L, api, "acknowledge_missing_dropped_transfer",
					{village_id, resident_id, actor, transfer_id});
		}
		int job = 0;
		lua_getfield(L, village, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
					++index) {
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				if (lua_istable(L, -1) &&
						fieldEqualsField(L, -1, "id", transfer, "job_id")) {
					job = absoluteIndex(L, -1);
					break;
				}
				lua_pop(L, 1);
			}
		}
		if (!job || !truthyField(L, job, "work_pos")) {
			lua_pushboolean(L, 0);
			return 1;
		}
		lua_getfield(L, job, "work_pos");
		const int work_pos = absoluteIndex(L, -1);
		lua_pushnumber(L, 2.5);
		const int radius = absoluteIndex(L, -1);
		callCoreResults(L, "get_objects_inside_radius", {work_pos, radius}, 1);
		const int objects = absoluteIndex(L, -1);
		if (!lua_istable(L, objects) || lua_objlen(L, objects) > 64) {
			lua_pushboolean(L, 0);
			return 1;
		}
		for (std::size_t index = 1, count = lua_objlen(L, objects); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, objects, static_cast<lua_Integer>(index));
			const int object = absoluteIndex(L, -1);
			bool matches = false;
			if (callMethod(L, object, "get_guid", {}, 1)) {
				matches = fieldEqualsValue(L, transfer, "guid", -1);
			}
			lua_settop(L, loop_top);
			if (matches) {
				lua_pushboolean(L, 1);
				const int true_index = absoluteIndex(L, -1);
				callApiResults(L, api, "reconcile_dropped_transfer",
						{village_id, resident_id, actor, object, true_index}, 1);
				const bool reconciled = !lua_isnil(L, -1);
				lua_pushboolean(L, reconciled ? 1 : 0);
				return 1;
			}
		}
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_pushboolean(L, 1);
	const int true_index = absoluteIndex(L, -1);
	if (kind == "wield" || kind == "wield_swap") {
		callApiResults(L, api, "reconcile_wield_transfer",
				{village_id, resident_id, actor, true_index}, 1);
		const bool reconciled = !lua_isnil(L, -1);
		lua_pushboolean(L, reconciled ? 1 : 0);
		return 1;
	}
	if (kind == "meal") {
		callApiResults(
				L, api, "reconcile_household_meal", {village_id, resident_id, actor}, 1);
		const bool reconciled = !lua_isnil(L, -1);
		lua_pushboolean(L, reconciled ? 1 : 0);
		return 1;
	}
	callApiResults(L, api, "reconcile_carry_transfer",
			{village_id, resident_id, actor, true_index}, 2);
	const bool reconciled = lua_toboolean(L, -2);
	lua_pushboolean(L, reconciled ? 1 : 0);
	if (!reconciled) {
		lua_pushvalue(L, -2);
		return 2;
	}
	return 1;
}

int createVillage(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	callCoreResults(L, "native_village_store_create", {1, 2, 3}, 2);
	const int err = absoluteIndex(L, -1);
	const int ok = absoluteIndex(L, -2);
	if (!lua_toboolean(L, ok)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, err);
		return 2;
	}
	callApiResults(L, api, "_notify_village_created", {1, 2}, 0);
	lua_pushboolean(L, 1);
	return 1;
}

int getVillage(lua_State *L)
{
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	callCoreResults(L, "native_village_store_load", {1}, 2);
	const int err = absoluteIndex(L, -1);
	const int village = absoluteIndex(L, -2);
	if (!lua_toboolean(L, village)) {
		lua_pushnil(L);
		lua_pushvalue(L, err);
		return 2;
	}
	pushDeepCopy(L, village);
	return 1;
}

int setStockTargets(lua_State *L)
{
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	callCoreResults(L, "native_village_store_set_stock_targets", {1, 2}, 2);
	const int err = absoluteIndex(L, -1);
	const int ok = absoluteIndex(L, -2);
	if (!lua_toboolean(L, ok)) {
		lua_pushboolean(L, 0);
		if (lua_toboolean(L, err))
			lua_pushvalue(L, err);
		else
			lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	lua_pushboolean(L, 1);
	return 1;
}

int setResourceAreas(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int deps = lua_upvalueindex(2);
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	const int id = 1;
	const int areas = 2;
	const int field_expansion = 3;
	const bool has_field_expansion = !lua_isnil(L, field_expansion);
	const bool field_expansion_truthy = lua_toboolean(L, field_expansion) != 0;
	lua_getfield(L, deps, "MAX_COORD");
	const double max_coord = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, deps, "MAX_FIELD_EXPANSION_CURSOR");
	const double max_cursor = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, deps, "MAX_RESOURCE_AREAS");
	double resource_limit = 32;
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		resource_limit = lua_tonumber(L, -1);
	lua_pop(L, 1);

	if (!field_expansion_truthy &&
			!hasApiFunction(L, api, "_validate_road_repair_areas")) {
		callCoreResults(L, "native_village_store_set_resource_areas", {id, areas}, 2);
		const int err = absoluteIndex(L, -1);
		const int ok = absoluteIndex(L, -2);
		if (!lua_toboolean(L, ok)) {
			lua_pushboolean(L, 0);
			lua_pushvalue(L, err);
			return 2;
		}
		lua_pushboolean(L, 1);
		return 1;
	}
	callCoreResults(L, "native_village_store_load", {id}, 2);
	const int load_err = absoluteIndex(L, -1);
	const int village = absoluteIndex(L, -2);
	if (!lua_toboolean(L, village)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, load_err);
		return 2;
	}
	if (!lua_istable(L, areas)) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "invalid areas");
		return 2;
	}
	const std::size_t area_count = lua_objlen(L, areas);
	if (static_cast<double>(area_count) > resource_limit) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "invalid areas");
		return 2;
	}
	{
		lua_pushnil(L);
		while (lua_next(L, areas) != 0) {
			const int value_top = lua_gettop(L);
			const int key = absoluteIndex(L, value_top - 1);
			const bool key_ok =
					lua_type(L, key) == LUA_TNUMBER &&
					lua_tonumber(L, key) == std::floor(lua_tonumber(L, key)) &&
					lua_tonumber(L, key) >= 1 &&
					lua_tonumber(L, key) <= static_cast<double>(area_count);
			lua_settop(L, value_top - 1);
			if (!key_ok) {
				lua_pushboolean(L, 0);
				lua_pushliteral(L, "invalid areas");
				return 2;
			}
		}
	}
	lua_createtable(L, 0, 0);
	const int result = absoluteIndex(L, -1);
	std::unordered_set<std::string> ids;
	for (std::size_t index = 1; index <= area_count; ++index) {
		lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
		const int area = absoluteIndex(L, -1);
		if (!lua_istable(L, area)) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "invalid area");
			return 2;
		}
		lua_getfield(L, area, "id");
		const int area_id = absoluteIndex(L, -1);
		lua_getfield(L, area, "kind");
		const int kind = absoluteIndex(L, -1);
		lua_getfield(L, area, "actor");
		const int actor = absoluteIndex(L, -1);
		const bool fields_ok =
				validIdValue(L, area_id) && (ids.count(stringValue(L, area_id)) == 0) &&
				validIdValue(L, kind) && lua_type(L, actor) == LUA_TSTRING &&
				lua_objlen(L, actor) <= 64;
		if (!fields_ok) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "invalid area");
			return 2;
		}
		lua_getfield(L, area, "min");
		const int raw_min = absoluteIndex(L, -1);
		lua_getfield(L, area, "max");
		const int raw_max = absoluteIndex(L, -1);
		const bool bounds_ok = positionValue(L, raw_min, false, max_coord) &&
							   positionValue(L, raw_max, false, max_coord);
		if (!bounds_ok) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "invalid area bounds");
			return 2;
		}
		bool size_ok = true;
		int volume = 1;
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, raw_min, axis);
			const double min_axis = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, raw_max, axis);
			const double max_axis = lua_tonumber(L, -1);
			lua_pop(L, 1);
			const double size = max_axis - min_axis + 1.0;
			if (size < 1 || size > 32 || std::floor(size) != size) {
				size_ok = false;
				break;
			}
			volume *= static_cast<int>(size);
		}
		if (!size_ok) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "invalid area bounds");
			return 2;
		}
		if (volume > 4096) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "area too large");
			return 2;
		}
		pushPositionCopyValidated(L, raw_min);
		const int minp = absoluteIndex(L, -1);
		pushPositionCopyValidated(L, raw_max);
		const int maxp = absoluteIndex(L, -1);
		lua_createtable(L, 0, 5);
		const int copy = absoluteIndex(L, -1);
		lua_pushvalue(L, area_id);
		lua_setfield(L, copy, "id");
		lua_pushvalue(L, kind);
		lua_setfield(L, copy, "kind");
		lua_pushvalue(L, actor);
		lua_setfield(L, copy, "actor");
		lua_pushvalue(L, minp);
		lua_setfield(L, copy, "min");
		lua_pushvalue(L, maxp);
		lua_setfield(L, copy, "max");
		ids.insert(stringValue(L, area_id));
		rawArrayAppend(L, result, copy);
	}
	// Preserve active grading area.
	lua_getfield(L, village, "grade_plan");
	int grade = 0;
	int grade_plan = 0;
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		grade_plan = absoluteIndex(L, -1);
		lua_getfield(L, grade_plan, "area");
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			grade = absoluteIndex(L, -1);
	}
	if (grade) {
		lua_getfield(L, grade, "id");
		const int grade_id = absoluteIndex(L, -1);
		const bool id_known =
				validIdValue(L, grade_id) && ids.count(stringValue(L, grade_id)) != 0;
		if (!id_known) {
			lua_getfield(L, grade, "kind");
			const int grade_kind = absoluteIndex(L, -1);
			lua_getfield(L, grade, "actor");
			const int grade_actor = absoluteIndex(L, -1);
			const bool fields_ok =
					validIdValue(L, grade_id) && lua_type(L, grade_kind) == LUA_TSTRING &&
					stringValue(L, grade_kind) == "grade" &&
					lua_type(L, grade_actor) == LUA_TSTRING &&
					fieldEqualsValue(L, grade_plan, "actor", grade_actor) &&
					static_cast<double>(lua_objlen(L, result)) < resource_limit;
			if (!fields_ok) {
				lua_pushboolean(L, 0);
				lua_pushliteral(L, "invalid saved grading area");
				return 2;
			}
			lua_getfield(L, grade, "min");
			const int raw_min = absoluteIndex(L, -1);
			lua_getfield(L, grade, "max");
			const int raw_max = absoluteIndex(L, -1);
			const bool bounds_ok = positionValue(L, raw_min, false, max_coord) &&
								   positionValue(L, raw_max, false, max_coord);
			if (!bounds_ok) {
				lua_pushboolean(L, 0);
				lua_pushliteral(L, "invalid saved grading bounds");
				return 2;
			}
			bool size_ok = true;
			int volume = 1;
			for (const char *axis : {"x", "y", "z"}) {
				lua_getfield(L, raw_min, axis);
				const double min_axis = lua_tonumber(L, -1);
				lua_pop(L, 1);
				lua_getfield(L, raw_max, axis);
				const double max_axis = lua_tonumber(L, -1);
				lua_pop(L, 1);
				const double size = max_axis - min_axis + 1.0;
				if (size < 1 || size > 32 || std::floor(size) != size) {
					size_ok = false;
					break;
				}
				volume *= static_cast<int>(size);
			}
			if (!size_ok) {
				lua_pushboolean(L, 0);
				lua_pushliteral(L, "invalid saved grading bounds");
				return 2;
			}
			if (volume > 4096) {
				lua_pushboolean(L, 0);
				lua_pushliteral(L, "saved grading area too large");
				return 2;
			}
			pushPositionCopyValidated(L, raw_min);
			const int minp = absoluteIndex(L, -1);
			pushPositionCopyValidated(L, raw_max);
			const int maxp = absoluteIndex(L, -1);
			lua_createtable(L, 0, 5);
			const int copy = absoluteIndex(L, -1);
			lua_pushvalue(L, grade_id);
			lua_setfield(L, copy, "id");
			lua_pushliteral(L, "grade");
			lua_setfield(L, copy, "kind");
			lua_pushvalue(L, grade_actor);
			lua_setfield(L, copy, "actor");
			lua_pushvalue(L, minp);
			lua_setfield(L, copy, "min");
			lua_pushvalue(L, maxp);
			lua_setfield(L, copy, "max");
			rawArrayAppend(L, result, copy);
		}
	}
	// Field expansion validation and state update.
	if (has_field_expansion) {
		lua_getfield(L, village, "field_expansions");
		const bool existing_expansions_bad = !lua_isnil(L, -1) && !lua_istable(L, -1);
		lua_pop(L, 1);
		const bool table_ok = lua_istable(L, field_expansion);
		bool fields_ok = table_ok && existing_expansions_bad == false;
		int expansion_id = 0, expansion_parent = 0, expansion_next = 0,
			expansion_cursor = 0;
		int observed_at = 0;
		bool observed_valid = true;
		if (fields_ok) {
			lua_getfield(L, field_expansion, "id");
			expansion_id = absoluteIndex(L, -1);
			lua_getfield(L, field_expansion, "parent");
			expansion_parent = absoluteIndex(L, -1);
			lua_getfield(L, field_expansion, "next_sequence");
			expansion_next = absoluteIndex(L, -1);
			lua_getfield(L, field_expansion, "cursor");
			expansion_cursor = absoluteIndex(L, -1);
			lua_getfield(L, field_expansion, "observed_at");
			observed_at = absoluteIndex(L, -1);
			const bool next_ok = lua_type(L, expansion_next) == LUA_TNUMBER &&
								 lua_tonumber(L, expansion_next) ==
										 std::floor(lua_tonumber(L, expansion_next)) &&
								 lua_tonumber(L, expansion_next) >= 2 &&
								 lua_tonumber(L, expansion_next) <= 2147483648.0;
			const bool cursor_ok =
					lua_type(L, expansion_cursor) == LUA_TNUMBER &&
					lua_tonumber(L, expansion_cursor) ==
							std::floor(lua_tonumber(L, expansion_cursor)) &&
					lua_tonumber(L, expansion_cursor) >= 0 &&
					lua_tonumber(L, expansion_cursor) <= max_cursor;
			fields_ok = validIdValue(L, expansion_id) &&
						validIdValue(L, expansion_parent) && next_ok && cursor_ok;
			if (fields_ok && !lua_isnil(L, observed_at)) {
				observed_valid = lua_type(L, observed_at) == LUA_TNUMBER &&
								 std::isfinite(lua_tonumber(L, observed_at)) &&
								 lua_tonumber(L, observed_at) >= 0;
			}
		}
		if (!fields_ok) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "invalid field expansion state");
			return 2;
		}
		const double sequence = lua_tonumber(L, expansion_next) - 1.0;
		const std::string expected_id =
				"field_ext_" + std::to_string(static_cast<long long>(sequence));
		if (stringValue(L, expansion_id) != expected_id || ids.count(expected_id) == 0 ||
				stringValue(L, expansion_id) != expected_id) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "field expansion area is missing");
			return 2;
		}
		if (stringValue(L, expansion_id) != expected_id) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "field expansion area is missing");
			return 2;
		}
		lua_getfield(L, village, "setup_actor");
		const int setup_actor = absoluteIndex(L, -1);
		bool parent_found = false;
		for (std::size_t index = 1, count = lua_objlen(L, result); index <= count;
				++index) {
			lua_rawgeti(L, result, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			const bool match = lua_istable(L, area) &&
							   fieldEqualsValue(L, area, "id", expansion_parent) &&
							   stringFieldEquals(L, area, "kind", "field") &&
							   fieldEqualsValue(L, area, "actor", setup_actor);
			lua_pop(L, 1);
			if (match) {
				parent_found = true;
				break;
			}
		}
		int expansion_count = 0;
		int expansions_table = 0;
		lua_getfield(L, village, "field_expansions");
		if (lua_istable(L, -1)) {
			expansions_table = absoluteIndex(L, -1);
			lua_pushnil(L);
			while (lua_next(L, expansions_table) != 0) {
				++expansion_count;
				lua_pop(L, 1);
			}
		} else {
			lua_pop(L, 1);
		}
		bool existing_expansion = false;
		if (expansions_table) {
			lua_pushvalue(L, expansion_id);
			lua_gettable(L, expansions_table);
			existing_expansion = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		if (!parent_found || expansion_count >= 2 || existing_expansion) {
			lua_pushboolean(L, 0);
			lua_pushliteral(L, "field expansion authorization changed");
			return 2;
		}
		if (!lua_isnil(L, observed_at)) {
			if (!observed_valid) {
				lua_pushboolean(L, 0);
				lua_pushliteral(L, "invalid field expansion time");
				return 2;
			}
			lua_getfield(L, village, "food");
			if (!lua_toboolean(L, -1) || !lua_istable(L, -1)) {
				lua_pop(L, 1);
				lua_newtable(L);
			}
			const int food = absoluteIndex(L, -1);
			lua_pushvalue(L, food);
			lua_setfield(L, village, "food");
			setNumberField(L, food, "field_low_checks", 0);
			lua_pushvalue(L, observed_at);
			lua_setfield(L, food, "last_expansion_at");
			lua_getfield(L, food, "last_expansion_at");
			lua_setfield(L, village, "last_field_expansion");
		}
		lua_pushvalue(L, expansion_next);
		lua_setfield(L, village, "next_field_expansion");
		lua_pushvalue(L, expansion_cursor);
		lua_setfield(L, village, "field_expansion_cursor");
		if (!expansions_table) {
			lua_newtable(L);
			expansions_table = absoluteIndex(L, -1);
			lua_pushvalue(L, expansions_table);
			lua_setfield(L, village, "field_expansions");
		}
		lua_createtable(L, 0, 1);
		const int expansion_record = absoluteIndex(L, -1);
		lua_pushvalue(L, expansion_parent);
		lua_setfield(L, expansion_record, "parent");
		lua_pushvalue(L, expansion_id);
		lua_pushvalue(L, expansion_record);
		lua_settable(L, expansions_table);
	}
	if (hasApiFunction(L, api, "_validate_road_repair_areas")) {
		callApiResults(L, api, "_validate_road_repair_areas", {village, result}, 2);
		const int failure = absoluteIndex(L, -1);
		const int valid = absoluteIndex(L, -2);
		if (!lua_toboolean(L, valid)) {
			lua_pushboolean(L, 0);
			lua_pushvalue(L, failure);
			return 2;
		}
	}
	lua_pushvalue(L, result);
	lua_setfield(L, village, "resource_areas");
	if (!hasCoreFunction(L, "native_village_store_save")) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	callCoreResults(L, "native_village_store_save", {village}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	lua_pushboolean(L, 1);
	return 1;
}

void setClosureFieldFrom(lua_State *L, int api, const char *name, int value)
{
	value = absoluteIndex(L, value);
	lua_pushvalue(L, value);
	lua_setfield(L, api, name);
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn,
		std::initializer_list<int> upvalues)
{
	for (int value : upvalues)
		lua_pushvalue(L, value);
	lua_pushcclosure(L, fn, static_cast<int>(upvalues.size()));
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_village_store_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int deps = 1;
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	lua_getfield(L, deps, "api");
	const int api = absoluteIndex(L, -1);
	if (!lua_toboolean(L, api) || !lua_istable(L, api))
		return 0;
	// Reset creation callbacks.
	auto ref_it = g_village_store_callbacks.find(L);
	if (ref_it != g_village_store_callbacks.end())
		luaL_unref(L, LUA_REGISTRYINDEX, ref_it->second);
	lua_newtable(L);
	const int callbacks_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	g_village_store_callbacks[L] = callbacks_ref;

	lua_getfield(L, deps, "MAX_COORD");
	const int max_coord_value = absoluteIndex(L, -1);
	lua_getfield(L, deps, "leases");
	const int leases = absoluteIndex(L, -1);

	// Helper function closures.
	setClosureField(L, api, "_valid_id", villageStoreValidId, {});
	setClosureField(L, api, "_position", villageStorePosition, {max_coord_value});
	setClosureField(L, api, "_copy", villageStoreCopy, {});
	setClosureField(L, api, "_load", villageStoreLoad, {});
	setClosureField(L, api, "_save", villageStoreSave, {});
	setClosureField(L, api, "_verify_operation", verifyOperation, {api});
	setClosureField(L, api, "_register_village_created_callback",
			registerVillageCreatedCallback, {});
	setClosureField(L, api, "_notify_village_created", notifyVillageCreated, {api});
	setClosureField(L, api, "append_job", appendJob, {});
	setClosureField(L, api, "append_job_saved", appendJobSaved, {api});
	setClosureField(L, api, "resolve_transfer", resolveTransfer, {api});
	setClosureField(L, api, "create", createVillage, {api});
	setClosureField(L, api, "get", getVillage, {});
	setClosureField(L, api, "set_stock_targets", setStockTargets, {});
	setClosureField(L, api, "set_resource_areas", setResourceAreas, {api, deps});
	// expire closure lives in the returned helper table and api._expire? not set.
	lua_pushvalue(L, deps);
	lua_pushcclosure(L, villageStoreExpire, 1);
	const int expire_function = absoluteIndex(L, -1);
	lua_getfield(L, api, "_valid_id");
	const int valid_id_fn = absoluteIndex(L, -1);
	lua_getfield(L, api, "_position");
	const int position_fn = absoluteIndex(L, -1);
	lua_getfield(L, api, "_copy");
	const int copy_fn = absoluteIndex(L, -1);
	lua_getfield(L, api, "_load");
	const int load_fn = absoluteIndex(L, -1);
	lua_getfield(L, api, "_save");
	const int save_fn = absoluteIndex(L, -1);
	lua_getfield(L, api, "_valid_id");
	lua_pop(L, 1);
	setClosureField(L, api, "same_position", villageStoreSamePosition, {});
	lua_getfield(L, api, "same_position");
	const int same_fn = absoluteIndex(L, -1);
	lua_createtable(L, 0, 7);
	const int helpers = absoluteIndex(L, -1);
	lua_pushvalue(L, valid_id_fn);
	lua_setfield(L, helpers, "valid_id");
	lua_pushvalue(L, position_fn);
	lua_setfield(L, helpers, "position");
	lua_pushvalue(L, copy_fn);
	lua_setfield(L, helpers, "copy");
	lua_pushvalue(L, load_fn);
	lua_setfield(L, helpers, "load");
	lua_pushvalue(L, save_fn);
	lua_setfield(L, helpers, "save");
	lua_pushvalue(L, expire_function);
	lua_setfield(L, helpers, "expire");
	lua_pushvalue(L, same_fn);
	lua_setfield(L, helpers, "same_position");
	(void)leases;
	lua_pushvalue(L, helpers);
	return 1;
}
