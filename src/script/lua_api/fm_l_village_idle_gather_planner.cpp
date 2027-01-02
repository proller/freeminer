// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

namespace
{
using namespace FmVillageLua;

struct IdleGatherPlannerState
{
	std::unordered_map<std::string, double> retry_after;
	std::unordered_map<std::string, double> log_after;
	std::unordered_map<std::string, double> cursors;
};

std::unordered_map<lua_State *, IdleGatherPlannerState> g_idle_planner_states;

IdleGatherPlannerState &plannerState(lua_State *L)
{
	return g_idle_planner_states[L];
}

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

bool pushIdleView(lua_State *L, int api, int id)
{
	pushCoreFields(
			L, {"alarm", "boundary", "jobs", "meeting", "residents", "resource_areas",
					   "sector_approach_bounds", "sectors", "setup_actor", "stockpile"});
	const int field_list = absoluteIndex(L, -1);
	if (hasCoreFunction(L, "native_village_store_fields")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_fields");
		lua_remove(L, -2);
		lua_pushvalue(L, id);
		lua_pushvalue(L, field_list);
		lua_call(L, 2, 1);
		if (lua_toboolean(L, -1))
			return true;
		lua_pop(L, 1);
	}
	callApiResults(L, api, "_load", {id}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool withinWorkRadius(lua_State *L, int api, int village, int position)
{
	callApiResults(L, api, "inside_village", {village, position}, 1);
	const bool inside = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (inside)
		return true;
	double px = 0, py = 0, pz = 0;
	if (!readPosition(L, position, &px, &py, &pz))
		return false;
	for (const char *anchor_name : {"meeting", "stockpile"}) {
		lua_getfield(L, village, anchor_name);
		if (lua_toboolean(L, -1)) {
			double ax = 0, ay = 0, az = 0;
			if (readPosition(L, -1, &ax, &ay, &az)) {
				const double dx = px - ax;
				const double dz = pz - az;
				const double dy = py - ay;
				if (dx * dx + dz * dz <= 48.0 * 48.0 && std::fabs(dy) <= 12.0) {
					lua_pop(L, 1);
					return true;
				}
			}
		}
		lua_pop(L, 1);
	}
	return false;
}

bool isProtected(lua_State *L, int position, int actor)
{
	callCoreResults(L, "is_protected", {position, actor}, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool isProtectedEmpty(lua_State *L, int position)
{
	lua_pushliteral(L, "");
	const int empty_actor = absoluteIndex(L, -1);
	const bool value = isProtected(L, position, empty_actor);
	lua_pop(L, 1);
	return value;
}

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool isGatherSiteAvoided(lua_State *L, int api, int village_id, int position)
{
	callApiResults(L, api, "is_gather_site_avoided", {village_id, position}, 1);
	const bool avoided = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return avoided;
}

bool coreRegisteredHas(lua_State *L, const char *table_name, const std::string &name)
{
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, table_name);
	const int table = absoluteIndex(L, -1);
	if (!lua_istable(L, table)) {
		lua_pop(L, 2);
		return false;
	}
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, table);
	const bool present = lua_toboolean(L, -1) != 0;
	lua_pop(L, 3);
	return present;
}

std::string joinPosition(lua_State *L, int position)
{
	callCoreResults(L, "pos_to_string", {position}, 1);
	std::string result = luaValueString(L, -1);
	lua_pop(L, 1);
	return result;
}

void logEvent(lua_State *L, const std::string &message)
{
	lua_pushliteral(L, "action");
	lua_pushlstring(L, message.data(), message.size());
	callCoreResults(L, "log", {-2, -1}, 0);
	lua_pop(L, 2);
}

int compareObjectsByDistance(lua_State *L)
{
	const int origin = lua_upvalueindex(1);
	const int first = 1;
	const int second = 2;
	double ox = 0, oy = 0, oz = 0;
	readPosition(L, origin, &ox, &oy, &oz);
	auto distanceSquared = [&](int object, double *result) {
		if (!callMethod(L, object, "get_pos", {}, 1))
			return false;
		double px = 0, py = 0, pz = 0;
		const bool valid = readPosition(L, -1, &px, &py, &pz);
		lua_pop(L, 1);
		if (!valid)
			return false;
		const double dx = px - ox, dy = py - oy, dz = pz - oz;
		*result = dx * dx + dy * dy + dz * dz;
		return true;
	};
	double a = 0, b = 0;
	if (!distanceSquared(first, &a)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	if (!distanceSquared(second, &b)) {
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_pushboolean(L, a < b ? 1 : 0);
	return 1;
}

int comparePositionsByDistance(lua_State *L)
{
	const int origin = lua_upvalueindex(1);
	const int first = 1;
	const int second = 2;
	double ox = 0, oy = 0, oz = 0;
	double ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
	readPosition(L, origin, &ox, &oy, &oz);
	readPosition(L, first, &ax, &ay, &az);
	readPosition(L, second, &bx, &by, &bz);
	const double ad =
			(ax - ox) * (ax - ox) + (ay - oy) * (ay - oy) + (az - oz) * (az - oz);
	const double bd =
			(bx - ox) * (bx - ox) + (by - oy) * (by - oy) + (bz - oz) * (bz - oz);
	bool less;
	if (ad != bd)
		less = ad < bd;
	else if (ax != bx)
		less = ax < bx;
	else if (ay != by)
		less = ay < by;
	else
		less = az < bz;
	lua_pushboolean(L, less ? 1 : 0);
	return 1;
}

void sortTableWithComparator(
		lua_State *L, int table, lua_CFunction comparator, int upvalue)
{
	lua_getglobal(L, "table");
	lua_getfield(L, -1, "sort");
	lua_remove(L, -2);
	lua_pushvalue(L, table);
	if (upvalue) {
		lua_pushvalue(L, upvalue);
		lua_pushcclosure(L, comparator, 1);
	} else {
		lua_pushcfunction(L, comparator);
	}
	lua_call(L, 2, 0);
}

int inspectSiteCallback(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int village_id = lua_upvalueindex(2);
	const int work = lua_upvalueindex(3);
	const int expected = lua_upvalueindex(4);
	const int actor = lua_upvalueindex(5);
	const int candidate = 1;
	lua_pushliteral(L, "idle_gather");
	const int area_id = absoluteIndex(L, -1);
	callApiResults(L, api, "inspect_resource_site",
			{village_id, area_id, work, candidate, expected}, 1);
	bool matches = false;
	if (!lua_isnil(L, -1) && lua_istable(L, -1)) {
		lua_getfield(L, -1, "actor");
		matches = luaValuesEqual(L, -1, actor);
		lua_pop(L, 1);
	}
	lua_pushboolean(L, matches ? 1 : 0);
	return 1;
}

bool pushReachableStanding(lua_State *L, int api, int village_id, int origin, int work,
		int actor, int expected)
{
	lua_getfield(L, api, "find_reachable_standing");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	lua_pushvalue(L, origin);
	lua_pushvalue(L, work);
	lua_pushvalue(L, actor);
	lua_pushnumber(L, 1);
	lua_pushnil(L);
	lua_pushvalue(L, api);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, work);
	lua_pushvalue(L, expected);
	lua_pushvalue(L, actor);
	lua_pushcclosure(L, inspectSiteCallback, 5);
	lua_pushnumber(L, 1);
	lua_pushnumber(L, 1);
	lua_pushnumber(L, 4);
	lua_call(L, 9, 1);
	return lua_toboolean(L, -1) != 0;
}

bool pushStackInfo(lua_State *L, int entity, std::string *name, double *count)
{
	lua_getfield(L, entity, "itemstring");
	const bool string_value = lua_type(L, -1) == LUA_TSTRING;
	const int itemstring = absoluteIndex(L, -1);
	if (!string_value) {
		lua_pop(L, 1);
		return false;
	}
	if (!pushLuaItemStack(L, itemstring)) {
		lua_pop(L, 2); // stack nil, itemstring
		return false;
	}
	const int stack = absoluteIndex(L, -1);
	if (luaItemStackIsEmpty(L, stack)) {
		lua_pop(L, 2);
		return false;
	}
	*name = luaItemStackName(L, stack);
	*count = luaItemStackCount(L, stack);
	lua_pop(L, 2); // stack, itemstring
	return true;
}

int planDroppedFood(lua_State *L, int api, int village_id, int resident_id, int village,
		int origin, int actor)
{
	if (!hasCoreFunction(L, "get_objects_inside_radius") ||
			!hasApiFunction(L, api, "is_food_resource")) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushinteger(L, 24);
	const int radius_index = absoluteIndex(L, -1);
	callCoreResults(L, "get_objects_inside_radius", {origin, radius_index}, 1);
	lua_remove(L, radius_index);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int objects = absoluteIndex(L, -1);
	if (lua_objlen(L, objects) > 128) {
		lua_pushnil(L);
		return 1;
	}
	sortTableWithComparator(L, objects, compareObjectsByDistance, origin);

	int checked = 0;
	for (std::size_t index = 1, count = lua_objlen(L, objects); index <= count; ++index) {
		if (checked >= 32)
			break;
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, objects, static_cast<lua_Integer>(index));
		const int item = absoluteIndex(L, -1);
		bool has_pos = false;
		double px = 0, py = 0, pz = 0;
		if (callMethod(L, item, "get_pos", {}, 1)) {
			has_pos = readPosition(L, -1, &px, &py, &pz);
			lua_pop(L, 1);
		}
		if (!callMethod(L, item, "get_luaentity", {}, 1))
			lua_pushnil(L);
		const int entity = absoluteIndex(L, -1);
		const bool entity_valid = lua_istable(L, entity) != 0;
		const std::string entity_name =
				entity_valid ? stringField(L, entity, "name") : std::string();
		std::string stack_name;
		double stack_count = 0;
		bool stack_valid = false;
		if (entity_valid && entity_name == "__builtin:item")
			stack_valid = pushStackInfo(L, entity, &stack_name, &stack_count);
		std::string guid;
		lua_getfield(L, item, "get_guid");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, item);
			lua_call(L, 1, 1);
			if (lua_type(L, -1) == LUA_TSTRING)
				guid = luaValueString(L, -1);
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		const bool guid_valid = !guid.empty() && guid.size() <= 128;
		bool valid = has_pos && guid_valid && stack_valid;
		if (valid) {
			lua_pushlstring(L, stack_name.data(), stack_name.size());
			const int name_index = absoluteIndex(L, -1);
			valid = apiCallTruthy(L, api, "is_food_resource", {name_index});
			lua_pop(L, 1);
		}
		if (valid)
			valid = coreRegisteredHas(L, "registered_items", stack_name);
		if (valid) {
			pushPosition(L, px, py, pz);
			const int pos_index = absoluteIndex(L, -1);
			valid = withinWorkRadius(L, api, village, pos_index);
			lua_pop(L, 1);
		}
		if (!valid) {
			lua_settop(L, loop_top);
			continue;
		}
		++checked;
		bool duplicate = false;
		lua_getfield(L, village, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absoluteIndex(L, -1);
			for (std::size_t j = 1, jc = lua_objlen(L, jobs); j <= jc; ++j) {
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(j));
				if (lua_istable(L, -1)) {
					lua_getfield(L, -1, "kind");
					lua_pushliteral(L, "gather");
					const bool is_gather = luaValuesEqual(L, -1, -2);
					lua_pop(L, 2);
					if (is_gather) {
						lua_getfield(L, -1, "source_guid");
						lua_pushlstring(L, guid.data(), guid.size());
						duplicate = luaValuesEqual(L, -1, -2);
						lua_pop(L, 2);
					}
				}
				lua_pop(L, 1);
				if (duplicate)
					break;
			}
		}
		lua_pop(L, 1); // jobs
		pushPosition(L, std::floor(px + 0.5), std::floor(py + 0.5), std::floor(pz + 0.5));
		const int work = absoluteIndex(L, -1);
		bool ok = !duplicate && apiCallTruthy(L, api, "is_safe_node_position", {work});
		std::string node_name;
		double node_param2 = 0;
		bool have_node = false;
		if (ok) {
			callCoreResults(L, "get_node_or_nil", {work}, 1);
			if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
				have_node = true;
				node_name = stringField(L, -1, "name");
				node_param2 = numberFieldOr(L, -1, "param2", 0.0);
			}
			lua_pop(L, 1);
			ok = have_node && node_name != "ignore";
		}
		if (ok)
			ok = !isProtected(L, work, actor) && !isProtectedEmpty(L, work) &&
				 !isGatherSiteAvoided(L, api, village_id, work);
		if (ok && hasApiFunction(L, api, "resident_inventory_can_store")) {
			lua_getfield(L, village, "residents");
			if (lua_istable(L, -1)) {
				const int residents_table = absoluteIndex(L, -1);
				lua_pushvalue(L, resident_id);
				lua_gettable(L, residents_table);
			} else {
				lua_pushnil(L);
			}
			const int resident_entry = absoluteIndex(L, -1);
			lua_pushlstring(L, stack_name.data(), stack_name.size());
			const int name_index = absoluteIndex(L, -1);
			lua_pushnumber(L, stack_count);
			const int count_index = absoluteIndex(L, -1);
			ok = apiCallTruthy(L, api, "resident_inventory_can_store",
					{resident_entry, name_index, count_index});
		}
		if (ok) {
			callCoreResults(L, "native_village_idle_gather_reserve_area",
					{api, village_id, village, work}, 2);
			const int area_error = absoluteIndex(L, -1);
			const int area = absoluteIndex(L, -2);
			if (!lua_toboolean(L, area)) {
				lua_pushnil(L);
				lua_pushvalue(L, area_error);
				return 2;
			}
			lua_createtable(L, 0, 2);
			const int expected = absoluteIndex(L, -1);
			lua_pushlstring(L, node_name.data(), node_name.size());
			lua_setfield(L, expected, "name");
			setNumberField(L, expected, "param2", node_param2);
			if (pushReachableStanding(
						L, api, village_id, origin, work, actor, expected)) {
				const int standing = absoluteIndex(L, -1);
				lua_createtable(L, 0, 15);
				const int job = absoluteIndex(L, -1);
				setStringField(L, job, "kind", "gather");
				setStringField(L, job, "role", "farmer");
				setNumberField(L, job, "priority", 6);
				lua_pushvalue(L, standing);
				lua_setfield(L, job, "target");
				lua_pushvalue(L, work);
				lua_setfield(L, job, "work_pos");
				lua_pushliteral(L, "idle_gather");
				lua_setfield(L, job, "area_id");
				lua_createtable(L, 0, 2);
				const int job_expected = absoluteIndex(L, -1);
				lua_pushlstring(L, node_name.data(), node_name.size());
				lua_setfield(L, job_expected, "name");
				setNumberField(L, job_expected, "param2", node_param2);
				lua_setfield(L, job, "expected");
				lua_pushvalue(L, actor);
				lua_setfield(L, job, "actor");
				setNumberField(L, job, "reach", 1);
				setBoolField(L, job, "planned", false);
				lua_pushlstring(L, stack_name.data(), stack_name.size());
				lua_setfield(L, job, "drop_name");
				lua_pushliteral(L, "harvested");
				lua_setfield(L, job, "harvest_phase");
				lua_pushlstring(L, guid.data(), guid.size());
				lua_setfield(L, job, "source_guid");
				setBoolField(L, job, "loose_drop", true);
				callCoreResults(
						L, "native_village_store_append_job", {village_id, job}, 1);
				const int id = absoluteIndex(L, -1);
				if (lua_toboolean(L, id)) {
					const std::string message =
							"[fm_villagers] event=idle_food_drop_queued village=" +
							luaValueString(L, village_id) +
							" resident=" + luaValueString(L, resident_id) +
							" job=" + luaValueString(L, id) + " item=" + stack_name +
							" pos=" + joinPosition(L, work);
					logEvent(L, message);
					lua_pushvalue(L, id);
					return 1;
				}
			}
		}
		lua_settop(L, loop_top);
	}
	lua_pushnil(L);
	return 1;
}

std::string stringArgument(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TSTRING)
		return std::string();
	std::size_t length = 0;
	const char *value = lua_tolstring(L, index, &length);
	return value ? std::string(value, length) : std::string();
}

int planIdleGather(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	const int village_id = 1;
	const int resident_id = 2;
	const int object = 3;
	if (lua_type(L, village_id) != LUA_TSTRING ||
			lua_type(L, resident_id) != LUA_TSTRING ||
			!hasCoreFunction(L, "find_nodes_in_area") ||
			!hasApiFunction(L, api, "get_wild_food_nodes") ||
			!hasApiFunction(L, api, "find_reachable_standing")) {
		lua_pushnil(L);
		return 1;
	}
	callCoreResults(L, "get_us_time", {}, 1);
	const double now = (lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0) / 1000000.0;
	lua_pop(L, 1);
	const std::string v_id = stringArgument(L, village_id);
	const std::string r_id = stringArgument(L, resident_id);
	const std::string key = v_id + ":" + r_id;
	IdleGatherPlannerState &state = plannerState(L);
	auto retry = state.retry_after.find(key);
	if (now < (retry == state.retry_after.end() ? 0.0 : retry->second)) {
		lua_pushnil(L);
		return 1;
	}
	state.retry_after[key] = now + 20.0;

	if (!pushIdleView(L, api, village_id)) {
		lua_pushnil(L);
		return 1;
	}
	const int village = absoluteIndex(L, -1);
	const bool have_village = lua_toboolean(L, village) != 0;
	if (!have_village) {
		lua_pushnil(L);
		return 1;
	}
	bool have_origin = false;
	if (lua_toboolean(L, object)) {
		lua_getfield(L, object, "get_pos");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, object);
			lua_call(L, 1, 1);
			have_origin = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}
	// Keep a copy of origin on the stack.
	bool origin_ready = false;
	if (have_origin && lua_toboolean(L, object)) {
		lua_getfield(L, object, "get_pos");
		lua_pushvalue(L, object);
		lua_call(L, 1, 1);
		origin_ready = lua_istable(L, -1) != 0;
		if (!origin_ready)
			lua_pop(L, 1);
	}
	if (!origin_ready) {
		lua_pushnil(L);
		return 1;
	}
	const int origin = absoluteIndex(L, -1);
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absoluteIndex(L, -1);
	lua_getfield(L, village, "alarm");
	const bool alarm = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	bool in_quarry = false;
	if (hasApiFunction(L, api, "resident_is_in_quarry"))
		in_quarry = apiCallTruthy(L, api, "resident_is_in_quarry", {village_id, object});
	const bool actor_empty =
			lua_type(L, actor) == LUA_TSTRING && lua_objlen(L, actor) == 0;
	if (alarm || in_quarry || actor_empty || !withinWorkRadius(L, api, village, origin)) {
		lua_pushnil(L);
		return 1;
	}
	const int dropped_results =
			planDroppedFood(L, api, village_id, resident_id, village, origin, actor);
	if (dropped_results == 2) {
		lua_pop(L, 2); // ignored reserve error
	} else {
		if (lua_toboolean(L, -1)) {
			return 1; // queued job id is on top
		}
		lua_pop(L, 1);
	}

	lua_createtable(L, 0, 0);
	const int drops = absoluteIndex(L, -1);
	callApiResults(L, api, "get_wild_food_nodes", {}, 1);
	if (lua_istable(L, -1)) {
		const int entries = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, entries); index <= count;
				++index) {
			lua_rawgeti(L, entries, static_cast<lua_Integer>(index));
			const int entry = absoluteIndex(L, -1);
			if (lua_istable(L, entry)) {
				lua_getfield(L, entry, "node");
				lua_getfield(L, entry, "drop");
				lua_settable(L, drops);
			}
			lua_pop(L, 1);
		}
	}
	if (hasApiFunction(L, api, "get_wild_resource_nodes")) {
		callApiResults(L, api, "get_wild_resource_nodes", {}, 1);
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		if (lua_istable(L, -1)) {
			const int entries = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, entries); index <= count;
					++index) {
				lua_rawgeti(L, entries, static_cast<lua_Integer>(index));
				const int entry = absoluteIndex(L, -1);
				if (lua_istable(L, entry)) {
					lua_getfield(L, entry, "node");
					const int node_key = absoluteIndex(L, -1);
					lua_pushvalue(L, node_key);
					lua_gettable(L, drops);
					const bool present = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					if (!present) {
						lua_pushvalue(L, node_key);
						lua_getfield(L, entry, "drop");
						lua_settable(L, drops);
					}
					lua_pop(L, 1); // node key
				}
				lua_pop(L, 1);
			}
		}
	}
	lua_createtable(L, 0, 0);
	const int names = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, drops) != 0) {
		const int drop_value = absoluteIndex(L, -1);
		const int name_key = absoluteIndex(L, -2);
		const std::string name = luaValueString(L, name_key);
		bool accepted = false;
		if (!name.empty()) {
			lua_getglobal(L, "core");
			const int core = absoluteIndex(L, -1);
			lua_getfield(L, core, "registered_nodes");
			const int nodes = absoluteIndex(L, -1);
			lua_pushvalue(L, name_key);
			lua_gettable(L, nodes);
			const bool node_ok = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, core, "registered_items");
			const int items = absoluteIndex(L, -1);
			lua_pushvalue(L, drop_value);
			lua_gettable(L, items);
			const bool item_ok = lua_toboolean(L, -1) != 0;
			lua_pop(L, 4);
			accepted = node_ok && item_ok;
		}
		if (accepted) {
			lua_pushvalue(L, name_key);
			rawArrayAppend(L, names, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1); // value; keep key
	}
	if (lua_objlen(L, names) == 0) {
		lua_pushnil(L);
		return 1;
	}
	lua_getglobal(L, "table");
	lua_getfield(L, -1, "sort");
	lua_remove(L, -2);
	lua_pushvalue(L, names);
	lua_call(L, 1, 0);

	double ox = 0, oy = 0, oz = 0;
	readPosition(L, origin, &ox, &oy, &oz);
	const double cx = std::floor(ox + 0.5);
	const double cy = std::floor(oy + 0.5);
	const double cz = std::floor(oz + 0.5);
	pushPosition(L, cx - 24, cy - 8, cz - 24);
	const int minp = absoluteIndex(L, -1);
	pushPosition(L, cx + 24, cy + 8, cz + 24);
	const int maxp = absoluteIndex(L, -1);
	callCoreResults(L, "find_nodes_in_area", {minp, maxp, names}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int matches = absoluteIndex(L, -1);
	sortTableWithComparator(L, matches, comparePositionsByDistance, origin);

	int attempts = 0;
	const std::size_t match_count = lua_objlen(L, matches);
	double cursor = 1.0;
	auto cursor_it = state.cursors.find(key);
	if (cursor_it != state.cursors.end())
		cursor = cursor_it->second;
	if (cursor > static_cast<double>(match_count))
		cursor = 1.0;
	const long long offset_limit =
			match_count == 0
					? -1
					: std::min<long long>(static_cast<long long>(match_count) - 1, 31);
	for (long long offset = 0; offset <= offset_limit; ++offset) {
		if (attempts >= 12)
			break;
		const int loop_top = lua_gettop(L);
		const long long modulo =
				std::max<long long>(1, static_cast<long long>(match_count));
		const long long index =
				(static_cast<long long>(cursor) + offset - 1) % modulo + 1;
		lua_rawgeti(L, matches, static_cast<lua_Integer>(index));
		const int match = absoluteIndex(L, -1);
		if (!lua_istable(L, match)) {
			lua_settop(L, loop_top);
			continue;
		}
		callCoreResults(L, "get_node_or_nil", {match}, 1);
		const int node = absoluteIndex(L, -1);
		const bool have_node = lua_toboolean(L, node) != 0 && lua_istable(L, node);
		const std::string node_name = have_node ? stringField(L, node, "name") : "";
		const double node_param2 =
				have_node ? numberFieldOr(L, node, "param2", 0.0) : 0.0;
		int drop_index = 0;
		bool have_drop = false;
		if (!node_name.empty()) {
			lua_pushlstring(L, node_name.data(), node_name.size());
			lua_gettable(L, drops);
			have_drop = lua_toboolean(L, -1) != 0;
			if (have_drop)
				drop_index = absoluteIndex(L, -1);
			else
				lua_pop(L, 1);
		}
		bool have_def = false;
		bool def_on_dig = false;
		if (!node_name.empty()) {
			lua_getglobal(L, "core");
			const int core = absoluteIndex(L, -1);
			lua_getfield(L, core, "registered_nodes");
			const int nodes = absoluteIndex(L, -1);
			lua_pushlstring(L, node_name.data(), node_name.size());
			lua_gettable(L, nodes);
			if (lua_istable(L, -1)) {
				have_def = true;
				lua_getfield(L, -1, "on_dig");
				def_on_dig = lua_isfunction(L, -1) != 0;
				lua_pop(L, 1);
			}
			lua_pop(L, 3);
		}
		bool candidate_ok = have_drop && have_def && def_on_dig &&
							withinWorkRadius(L, api, village, match) &&
							!isProtected(L, match, actor) &&
							!isProtectedEmpty(L, match) &&
							!isGatherSiteAvoided(L, api, village_id, match);
		if (candidate_ok) {
			++attempts;
			callCoreResults(L, "native_village_idle_gather_reserve_area",
					{api, village_id, village, match}, 2);
			const int area_error = absoluteIndex(L, -1);
			const int area = absoluteIndex(L, -2);
			if (!lua_toboolean(L, area)) {
				lua_pushnil(L);
				lua_pushvalue(L, area_error);
				return 2;
			}
			lua_createtable(L, 0, 2);
			const int expected = absoluteIndex(L, -1);
			lua_pushlstring(L, node_name.data(), node_name.size());
			lua_setfield(L, expected, "name");
			setNumberField(L, expected, "param2", node_param2);
			if (pushReachableStanding(
						L, api, village_id, origin, match, actor, expected)) {
				const int standing = absoluteIndex(L, -1);
				lua_pushliteral(L, "idle_gather");
				const int area_id = absoluteIndex(L, -1);
				lua_pushlstring(L, node_name.data(), node_name.size());
				const int name_index = absoluteIndex(L, -1);
				lua_pushboolean(L, 1);
				const int planned_index = absoluteIndex(L, -1);
				callApiResults(L, api, "queue_gather",
						{village_id, area_id, match, standing, name_index, planned_index,
								drop_index},
						1);
				const int id = absoluteIndex(L, -1);
				if (lua_toboolean(L, id)) {
					state.cursors[key] =
							static_cast<double>(
									(static_cast<long long>(cursor) + offset) % modulo) +
							1.0;
					lua_createtable(L, 0, 1);
					const int fields = absoluteIndex(L, -1);
					setNumberField(L, fields, "priority", 5);
					callCoreResults(L, "native_village_store_set_job_fields",
							{village_id, id, fields}, 1);
					const bool stored = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					if (!stored) {
						lua_pushnil(L);
						return 1;
					}
					const std::string message =
							"[fm_villagers] event=idle_gather_queued village=" + v_id +
							" resident=" + r_id + " job=" + luaValueString(L, id) +
							" item=" + node_name + " pos=" + joinPosition(L, match);
					logEvent(L, message);
					lua_pushvalue(L, id);
					return 1;
				}
			}
		}
		if (drop_index)
			lua_pop(L, 1); // drop value
		lua_pop(L, 2);	   // node, match
	}
	auto log_it = state.log_after.find(v_id);
	if (now >= (log_it == state.log_after.end() ? 0.0 : log_it->second)) {
		state.log_after[v_id] = now + 60.0;
		const std::string message =
				"[fm_villagers] event=idle_gather_empty village=" + v_id +
				" resident=" + r_id + " candidates=" + std::to_string(match_count) +
				" checked=" + std::to_string(attempts);
		logEvent(L, message);
	}
	lua_pushnil(L);
	return 1;
}

} // namespace

int ModApiFmMob::l_native_village_register_idle_gather_planner_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	lua_pushvalue(L, api);
	lua_pushcclosure(L, planIdleGather, 1);
	lua_setfield(L, api, "plan_idle_gather");
	return 0;
}
