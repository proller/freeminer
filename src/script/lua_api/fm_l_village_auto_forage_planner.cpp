// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace
{
using namespace FmVillageLua;

struct AutoForageState
{
	std::unordered_map<std::string, double> next_scan;
	std::unordered_map<std::string, double> last_diagnostic;
};

std::unordered_map<lua_State *, AutoForageState> g_auto_forage_states;

AutoForageState &forageState(lua_State *L)
{
	return g_auto_forage_states[L];
}

struct ForageContext
{
	int api;
	int id;
	int village;
	int actor;
	int foods;
	int resource_demand;
	int previous;
	int reserve;
	int origin;
	int names;
	int matches;
	int path_candidates;
	int holder;
	bool has_nearest = false;
	double checked_routes = 0;
	double reachable_routes = 0;
};

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

std::string luaNumberText(double value)
{
	if (std::isfinite(value) && std::floor(value) == value &&
			std::fabs(value) < 9007199254740992.0)
		return std::to_string(static_cast<long long>(value));
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "%.14g", value);
	return std::string(buffer);
}

std::string boolText(bool value)
{
	return value ? "true" : "false";
}

std::string fieldTextOrNil(lua_State *L, int table, const char *name)
{
	if (!lua_toboolean(L, table) || !lua_istable(L, table))
		return "nil";
	lua_getfield(L, table, name);
	std::string text = luaValueString(L, -1);
	lua_pop(L, 1);
	return text;
}

void emitDiagnostic(lua_State *L, AutoForageState &state, const std::string &id,
		const char *reason, bool has_detail, int detail_index)
{
	if (!hasCoreFunction(L, "log"))
		return;
	callCoreResults(L, "get_us_time", {}, 1);
	const double now = (lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0) / 1000000.0;
	lua_pop(L, 1);
	auto it = state.last_diagnostic.find(id);
	if (now < (it == state.last_diagnostic.end() ? 0.0 : it->second))
		return;
	state.last_diagnostic[id] = now + 30.0;
	std::string message =
			"[fm_villagers] event=food_forage_survey village=" + id + " result=" + reason;
	if (has_detail && detail_index && lua_toboolean(L, detail_index)) {
		message += " detail=";
		message += luaValueString(L, detail_index);
	}
	lua_pushliteral(L, "action");
	lua_pushlstring(L, message.data(), message.size());
	callCoreResults(L, "log", {-2, -1}, 0);
	lua_pop(L, 2);
}

bool pushForageView(lua_State *L, int api, int id)
{
	pushCoreFields(
			L, {"alarm", "boundary", "forage_scan_cursor", "jobs", "meeting",
					   "resource_areas", "setup_actor", "stockpile", "stock_targets"});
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

bool candidateStillValid(lua_State *L, const ForageContext &ctx, int candidate)
{
	const int base = lua_gettop(L);
	lua_getfield(L, candidate, "pos");
	const int pos = absoluteIndex(L, -1);
	lua_getfield(L, candidate, "drop");
	const int drop = absoluteIndex(L, -1);
	lua_getfield(L, ctx.api, "is_stable_build_support");
	const int stable = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_forage_stands",
			{pos, ctx.actor, ctx.village, stable, ctx.foods, drop}, 1);
	bool valid = false;
	if (lua_istable(L, -1)) {
		const int stands = absoluteIndex(L, -1);
		lua_getfield(L, candidate, "stand");
		const int candidate_stand = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, stands); index <= count;
				++index) {
			lua_rawgeti(L, stands, static_cast<lua_Integer>(index));
			const int stand = absoluteIndex(L, -1);
			const bool matches = lua_istable(L, stand) &&
								 fieldEqualsField(L, stand, "x", candidate_stand, "x") &&
								 fieldEqualsField(L, stand, "y", candidate_stand, "y") &&
								 fieldEqualsField(L, stand, "z", candidate_stand, "z");
			lua_pop(L, 1);
			if (matches) {
				valid = true;
				break;
			}
		}
	}
	lua_settop(L, base);
	return valid;
}

int commitCandidate(lua_State *L, const ForageContext &ctx, int candidate)
{
	if (!candidateStillValid(L, ctx, candidate)) {
		lua_pushboolean(L, 0);
		lua_pushnil(L);
		return 2;
	}
	lua_getfield(L, candidate, "pos");
	const int pos = absoluteIndex(L, -1);
	lua_getfield(L, candidate, "drop");
	const int drop = absoluteIndex(L, -1);
	bool resource_only = false;
	if (lua_istable(L, ctx.resource_demand)) {
		lua_pushvalue(L, drop);
		lua_gettable(L, ctx.resource_demand);
		resource_only = !lua_isnil(L, -1);
		lua_pop(L, 1);
	}
	lua_getfield(L, ctx.village, "resource_areas");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int resource_areas = absoluteIndex(L, -1);
	lua_getfield(L, ctx.village, "stock_targets");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int stock_targets = absoluteIndex(L, -1);
	if (lua_toboolean(L, ctx.reserve) && lua_istable(L, ctx.reserve))
		lua_getfield(L, ctx.reserve, "residents");
	else
		lua_pushnil(L);
	const int residents = absoluteIndex(L, -1);
	lua_getfield(L, ctx.api, "_meal_values");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int meal_values = absoluteIndex(L, -1);
	lua_pushvalue(L, drop);
	lua_gettable(L, meal_values);
	const int meal_value = absoluteIndex(L, -1);
	lua_pushboolean(L, resource_only ? 1 : 0);
	const int resource_only_index = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_forage_plan",
			{resource_areas, stock_targets, ctx.previous, pos, drop, ctx.actor,
					resource_only_index, residents, meal_value},
			1);
	const int plan = absoluteIndex(L, -1);
	if (truthyField(L, plan, "stock_targets_changed")) {
		lua_getfield(L, plan, "stock_targets");
		const int targets = absoluteIndex(L, -1);
		callApiResults(L, ctx.api, "set_stock_targets", {ctx.id, targets}, 1);
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saved) {
			lua_pushboolean(L, 1);
			lua_pushboolean(L, 0);
			return 2;
		}
	}
	if (truthyField(L, plan, "covered")) {
		lua_pushboolean(L, 1);
		lua_pushboolean(L, 0);
		return 2;
	}
	lua_getfield(L, plan, "resource_areas");
	const int planned_areas = absoluteIndex(L, -1);
	callApiResults(L, ctx.api, "set_resource_areas", {ctx.id, planned_areas}, 1);
	const bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (stored) {
		pushCoreFields(L, {"area_id"});
		const int fields = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_jobs", {ctx.id, fields}, 1);
		if (lua_istable(L, -1)) {
			const int jobs = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
					++index) {
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				const int job = absoluteIndex(L, -1);
				if (lua_istable(L, job) &&
						stringFieldEquals(L, job, "area_id", "auto_forage")) {
					lua_getfield(L, job, "id");
					const int job_id = absoluteIndex(L, -1);
					callApiResults(
							L, ctx.api, "mark_auto_forage_job", {ctx.id, job_id}, 0);
					lua_pop(L, 1); // job_id
				}
				lua_pop(L, 1);
			}
		}
		lua_pushboolean(L, 1);
		lua_pushboolean(L, 1);
		return 2;
	}
	lua_pushboolean(L, 1);
	lua_pushboolean(L, 0);
	return 2;
}

int commitCandidateCallback(lua_State *L)
{
	ForageContext ctx;
	ctx.api = lua_upvalueindex(1);
	ctx.id = lua_upvalueindex(2);
	ctx.village = lua_upvalueindex(3);
	ctx.actor = lua_upvalueindex(4);
	ctx.foods = lua_upvalueindex(5);
	ctx.resource_demand = lua_upvalueindex(6);
	ctx.previous = lua_upvalueindex(7);
	ctx.reserve = lua_upvalueindex(8);
	return commitCandidate(L, ctx, 1);
}

int resolvePathCandidates(lua_State *L, ForageContext &ctx)
{
	if (!lua_toboolean(L, ctx.path_candidates) ||
			lua_objlen(L, ctx.path_candidates) == 0) {
		lua_pushboolean(L, 0);
		lua_pushnil(L);
		return 2;
	}
	lua_pushvalue(L, ctx.api);
	lua_pushvalue(L, ctx.id);
	lua_pushvalue(L, ctx.village);
	lua_pushvalue(L, ctx.actor);
	lua_pushvalue(L, ctx.foods);
	lua_pushvalue(L, ctx.resource_demand);
	lua_pushvalue(L, ctx.previous);
	lua_pushvalue(L, ctx.reserve);
	lua_pushcclosure(L, commitCandidateCallback, 8);
	const int callback = absoluteIndex(L, -1);
	lua_pushnumber(L, 1);
	const int jump = absoluteIndex(L, -1);
	lua_pushnumber(L, 1);
	const int drop = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_forage_resolve",
			{ctx.origin, ctx.path_candidates, jump, drop, callback}, 1);
	const int resolved = absoluteIndex(L, -1);
	double checked = 0, reachable = 0;
	numberField(L, resolved, "checked", &checked);
	numberField(L, resolved, "reachable", &reachable);
	ctx.checked_routes += checked;
	ctx.reachable_routes += reachable;
	lua_getfield(L, resolved, "nearest_blocked");
	if (!ctx.has_nearest && lua_toboolean(L, -1)) {
		lua_setfield(L, ctx.holder, "nearest");
		ctx.has_nearest = true;
	} else {
		lua_pop(L, 1);
	}
	for (std::size_t index = lua_objlen(L, ctx.path_candidates); index >= 1; --index) {
		lua_pushnil(L);
		lua_rawseti(L, ctx.path_candidates, static_cast<lua_Integer>(index));
	}
	lua_getfield(L, resolved, "stop");
	lua_getfield(L, resolved, "result");
	return 2;
}

int planAutoForageImpl(lua_State *L, int api, int id)
{
	if (!pushForageView(L, api, id))
		return 0;
	const int village = absoluteIndex(L, -1);
	if (!lua_toboolean(L, village) ||
			!hasCoreFunction(L, "native_village_scan_forage_nodes"))
		return 0;
	if (truthyField(L, village, "alarm"))
		return 0;
	const std::string id_text = luaValueString(L, id);
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absoluteIndex(L, -1);
	AutoForageState &state = forageState(L);

	lua_getfield(L, api, "_meal_values");
	const int meal_values_arg = absoluteIndex(L, -1);
	callApiResults(L, api, "get_food_reserve", {id, actor, meal_values_arg, 3}, 1);
	const int reserve = absoluteIndex(L, -1);
	double residents_reserve = 0;
	if (lua_toboolean(L, reserve) && lua_istable(L, reserve))
		numberField(L, reserve, "residents", &residents_reserve);
	const double recruit_reserve = (std::max(1.0, residents_reserve) + 1.0) * 3.0;
	bool food_needed = !lua_toboolean(L, reserve);
	if (!food_needed && lua_istable(L, reserve)) {
		if (!truthyField(L, reserve, "reliable")) {
			food_needed = true;
		} else {
			double meals = 0;
			numberField(L, reserve, "meals", &meals);
			food_needed = meals <= recruit_reserve;
		}
	}
	// resource_nodes
	if (hasApiFunction(L, api, "get_wild_resource_nodes")) {
		callApiResults(L, api, "get_wild_resource_nodes", {}, 1);
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
	} else {
		lua_newtable(L);
	}
	const int resource_nodes = absoluteIndex(L, -1);
	if (lua_objlen(L, resource_nodes) > 0 &&
			hasApiFunction(L, api, "get_stock_shortages")) {
		callApiResults(L, api, "get_stock_shortages", {id, actor}, 1);
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
	} else {
		lua_newtable(L);
	}
	const int shortages = absoluteIndex(L, -1);
	if (food_needed && hasApiFunction(L, api, "get_wild_food_nodes")) {
		callApiResults(L, api, "get_wild_food_nodes", {}, 1);
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
	} else {
		lua_newtable(L);
	}
	const int food_nodes = absoluteIndex(L, -1);
	lua_createtable(L, 0, 3);
	const int fallbacks = absoluteIndex(L, -1);
	setStringField(L, fallbacks, "default:apple", "default:apple");
	setStringField(L, fallbacks, "default:blueberry_bush_leaves_with_berries",
			"default:blueberries");
	setStringField(L, fallbacks, "flowers:mushroom_brown", "flowers:mushroom_brown");
	lua_pushboolean(L, food_needed ? 1 : 0);
	const int food_needed_index = absoluteIndex(L, -1);
	lua_getfield(L, api, "unmet_stock_count");
	const int unmet = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_forage_catalog",
			{food_needed_index, food_nodes, resource_nodes, fallbacks, shortages, unmet},
			4);
	const int resource_fallback = absoluteIndex(L, -1);
	const int resource_demand = absoluteIndex(L, -2);
	const int names = absoluteIndex(L, -3);
	const int foods = absoluteIndex(L, -4);
	if (!lua_istable(L, names) || !lua_istable(L, foods))
		return 0;
	bool demand_empty = true;
	if (lua_istable(L, resource_demand)) {
		lua_pushnil(L);
		if (lua_next(L, resource_demand) != 0) {
			demand_empty = false;
			lua_pop(L, 2);
		}
	}
	if (!food_needed && demand_empty)
		return 0;
	if (lua_objlen(L, names) == 0) {
		const std::string detail_text = "food_needed=" + boolText(food_needed);
		lua_pushlstring(L, detail_text.data(), detail_text.size());
		const int detail = absoluteIndex(L, -1);
		emitDiagnostic(L, state, id_text, "no_registered_food_nodes", true, detail);
		return 0;
	}
	// Gate.
	lua_getfield(L, village, "resource_areas");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int areas_opt = absoluteIndex(L, -1);
	lua_getfield(L, village, "jobs");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int jobs_opt = absoluteIndex(L, -1);
	lua_getfield(L, api, "get_resident_job");
	const int get_lease = absoluteIndex(L, -1);
	lua_getfield(L, api, "set_resource_areas");
	const int set_areas = absoluteIndex(L, -1);
	lua_getfield(L, api, "MAX_RESOURCE_AREAS");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnumber(L, 32);
	}
	const int area_limit = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_forage_gate",
			{id, areas_opt, jobs_opt, get_lease, set_areas, area_limit}, 1);
	const int gate = absoluteIndex(L, -1);
	const std::string action = stringField(L, gate, "action");
	lua_getfield(L, gate, "previous");
	const int previous = absoluteIndex(L, -1);
	if (action == "manual") {
		if (lua_toboolean(L, previous) && lua_istable(L, previous))
			lua_getfield(L, previous, "id");
		else
			lua_pushnil(L);
		const int detail = absoluteIndex(L, -1);
		emitDiagnostic(L, state, id_text, "other_food_area_registered", true, detail);
		return 0;
	}
	if (action == "full") {
		lua_getfield(L, village, "resource_areas");
		const std::size_t count = lua_istable(L, -1) ? lua_objlen(L, -1) : 0;
		lua_pop(L, 1);
		const std::string detail = std::to_string(count);
		lua_pushlstring(L, detail.data(), detail.size());
		const int detail_index = absoluteIndex(L, -1);
		emitDiagnostic(L, state, id_text, "resource_area_limit", true, detail_index);
		return 0;
	}
	if (action == "blocked") {
		std::string failures_text = "0";
		lua_getfield(L, gate, "failures");
		if (lua_toboolean(L, -1))
			failures_text = luaValueString(L, -1);
		lua_pop(L, 1);
		const std::string detail = "area=" + fieldTextOrNil(L, previous, "id") +
								   " job=" + fieldTextOrNil(L, gate, "job_id") +
								   " failures=" + failures_text;
		lua_pushlstring(L, detail.data(), detail.size());
		const int detail_index = absoluteIndex(L, -1);
		emitDiagnostic(L, state, id_text, "existing_forage_job", true, detail_index);
		return 0;
	}
	if (action == "retired") {
		const std::string detail = "job=" + fieldTextOrNil(L, gate, "job_id");
		lua_pushlstring(L, detail.data(), detail.size());
		const int detail_index = absoluteIndex(L, -1);
		emitDiagnostic(L, state, id_text, "stale_forage_retired", true, detail_index);
		return planAutoForageImpl(L, api, id);
	}
	if (action == "retire_failed")
		return 0;
	callCoreResults(L, "get_us_time", {}, 1);
	const double now = (lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0) / 1000000.0;
	lua_pop(L, 1);
	auto next_it = state.next_scan.find(id_text);
	if (now < (next_it == state.next_scan.end() ? 0.0 : next_it->second))
		return 0;
	state.next_scan[id_text] = now + 15.0;
	lua_getfield(L, village, "meeting");
	const int meeting = absoluteIndex(L, -1);
	lua_getfield(L, village, "stockpile");
	const int stockpile = absoluteIndex(L, -1);
	callApiResults(L, api, "find_standing", {stockpile, actor}, 1);
	const int origin = absoluteIndex(L, -1);
	if (!lua_toboolean(L, origin)) {
		emitDiagnostic(L, state, id_text, "no_stockpile_standing_position", false, 0);
		return 0;
	}
	double cursor = 1;
	if (lua_istable(L, village)) {
		lua_getfield(L, village, "forage_scan_cursor");
		const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1;
		if (lua_isnumber(L, -1) && std::isfinite(value) && std::floor(value) == value &&
				value >= 1 && value <= 16)
			cursor = value;
		lua_pop(L, 1);
	}
	lua_pushnumber(L, cursor);
	const int cursor_index = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_scan_forage_nodes",
			{meeting, cursor_index, names, resource_fallback}, 2);
	const int next_cursor = absoluteIndex(L, -1);
	const int matches = absoluteIndex(L, -2);
	lua_createtable(L, 0, 1);
	const int scan_update = absoluteIndex(L, -1);
	lua_pushvalue(L, next_cursor);
	lua_setfield(L, scan_update, "forage_scan_cursor");
	callCoreResults(L, "native_village_store_set_village_fields", {id, scan_update}, 1);
	const bool scan_saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!scan_saved)
		return 0;
	const bool can_batch_paths = hasCoreFunction(L, "native_mob_has_ground_paths");
	const bool can_single_path = hasCoreFunction(L, "native_mob_has_ground_path");
	const bool can_check_path = can_batch_paths || can_single_path;
	lua_createtable(L, 0, 0);
	ForageContext ctx;
	ctx.api = api;
	ctx.id = id;
	ctx.village = village;
	ctx.actor = actor;
	ctx.foods = foods;
	ctx.resource_demand = resource_demand;
	ctx.previous = previous;
	ctx.reserve = reserve;
	ctx.origin = origin;
	ctx.names = names;
	ctx.matches = matches;
	ctx.path_candidates = absoluteIndex(L, -1);
	lua_createtable(L, 0, 1);
	ctx.holder = absoluteIndex(L, -1);
	ctx.has_nearest = false;
	lua_getfield(L, api, "is_stable_build_support");
	const int stable_support = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_forage_candidates",
			{matches, actor, village, foods, stable_support}, 1);
	const int candidates = absoluteIndex(L, -1);
	const bool have_candidates = lua_istable(L, candidates) != 0;
	for (std::size_t index = 1, count = have_candidates ? lua_objlen(L, candidates) : 0;
			index <= count; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, candidates, static_cast<lua_Integer>(index));
		const int candidate = absoluteIndex(L, -1);
		if (!can_check_path) {
			commitCandidate(L, ctx, candidate);
			const int result = absoluteIndex(L, -1);
			const bool ok = lua_toboolean(L, result) != 0;
			lua_getfield(L, candidate, "pos");
			const int pos = absoluteIndex(L, -1);
			const std::string detail = "node=" + fieldTextOrNil(L, pos, "x") + "," +
									   fieldTextOrNil(L, pos, "y") + "," +
									   fieldTextOrNil(L, pos, "z") +
									   " drop=" + fieldTextOrNil(L, candidate, "drop");
			lua_pushlstring(L, detail.data(), detail.size());
			const int detail_index = absoluteIndex(L, -1);
			emitDiagnostic(L, state, id_text,
					ok ? "site_registered" : "candidate_rejected", true, detail_index);
			lua_pushvalue(L, result);
			return 1;
		}
		rawArrayAppend(L, ctx.path_candidates, candidate);
		if (!can_batch_paths || lua_objlen(L, ctx.path_candidates) >= 16) {
			resolvePathCandidates(L, ctx);
			const bool stop = lua_toboolean(L, -2) != 0;
			const int result = absoluteIndex(L, -1);
			if (stop) {
				const bool ok = lua_toboolean(L, result) != 0;
				const std::string detail =
						"matches=" + std::to_string(lua_objlen(L, matches));
				lua_pushlstring(L, detail.data(), detail.size());
				const int detail_index = absoluteIndex(L, -1);
				emitDiagnostic(L, state, id_text,
						ok ? "site_registered" : "candidate_rejected", true,
						detail_index);
				lua_pushvalue(L, result);
				return 1;
			}
		}
		lua_settop(L, loop_top);
	}
	resolvePathCandidates(L, ctx);
	{
		const bool stop = lua_toboolean(L, -2) != 0;
		const int result = absoluteIndex(L, -1);
		if (stop) {
			const bool ok = lua_toboolean(L, result) != 0;
			const std::string detail =
					"matches=" + std::to_string(lua_objlen(L, matches));
			lua_pushlstring(L, detail.data(), detail.size());
			const int detail_index = absoluteIndex(L, -1);
			emitDiagnostic(L, state, id_text,
					ok ? "site_registered" : "candidate_rejected", true, detail_index);
			lua_pushvalue(L, result);
			return 1;
		}
	}
	if (ctx.has_nearest) {
		lua_getfield(L, ctx.holder, "nearest");
		const int nearest = absoluteIndex(L, -1);
		commitCandidate(L, ctx, nearest);
		const bool stop = lua_toboolean(L, -2) != 0;
		const int result = absoluteIndex(L, -1);
		if (stop) {
			const bool ok = lua_toboolean(L, result) != 0;
			const std::string detail =
					"matches=" + std::to_string(lua_objlen(L, matches)) +
					" checked_routes=" + luaNumberText(ctx.checked_routes) +
					" reachable_routes=" + luaNumberText(ctx.reachable_routes);
			lua_pushlstring(L, detail.data(), detail.size());
			const int detail_index = absoluteIndex(L, -1);
			emitDiagnostic(L, state, id_text,
					ok ? "route_repair_site_registered" : "route_repair_site_retained",
					true, detail_index);
			lua_pushboolean(L, 1);
			return 1;
		}
	}
	// Final joined names detail.
	std::string joined;
	if (lua_istable(L, names)) {
		for (std::size_t index = 1, count = lua_objlen(L, names); index <= count;
				++index) {
			lua_rawgeti(L, names, static_cast<lua_Integer>(index));
			const std::string name = luaValueString(L, -1);
			lua_pop(L, 1);
			if (index > 1)
				joined += ",";
			joined += name;
		}
	}
	const std::string detail =
			"matches=" + std::to_string(lua_objlen(L, matches)) +
			" checked_routes=" + luaNumberText(ctx.checked_routes) +
			" reachable_routes=" + luaNumberText(ctx.reachable_routes) +
			" food_nodes=" + std::to_string(lua_objlen(L, names)) + " names=" + joined;
	lua_pushlstring(L, detail.data(), detail.size());
	const int detail_index = absoluteIndex(L, -1);
	emitDiagnostic(L, state, id_text, "no_reachable_food", true, detail_index);
	return 0;
}

int planAutoForage(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	return planAutoForageImpl(L, api, 1);
}

} // namespace

int ModApiFmMob::l_native_village_register_auto_forage_planner_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	lua_pushvalue(L, api);
	lua_pushcclosure(L, planAutoForage, 1);
	lua_setfield(L, api, "plan_auto_forage");
	return 0;
}
