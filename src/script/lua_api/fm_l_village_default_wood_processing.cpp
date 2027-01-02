// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <string>
#include <vector>

namespace
{
using namespace FmVillageLua;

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
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, name);
	lua_remove(L, core);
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

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool fieldIsTrue(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
	lua_pop(L, 1);
	return value;
}

bool evalEqualsTrue(lua_State *L, int index)
{
	return lua_type(L, index) == LUA_TBOOLEAN && lua_toboolean(L, index);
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

std::string numberText(double value)
{
	if (std::isfinite(value) && std::floor(value) == value &&
			std::fabs(value) < 9007199254740992.0)
		return std::to_string(static_cast<long long>(value));
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "%.14g", value);
	return std::string(buffer);
}

int pushVillageView(
		lua_State *L, int api, int id, std::initializer_list<const char *> fields)
{
	pushCoreFields(L, fields);
	const int field_list = absoluteIndex(L, -1);
	if (hasCoreFunction(L, "native_village_store_fields")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_fields");
		lua_remove(L, -2);
		lua_pushvalue(L, id);
		lua_pushvalue(L, field_list);
		lua_call(L, 2, 1);
		if (lua_toboolean(L, -1)) {
			return absoluteIndex(L, -1);
		}
		lua_pop(L, 1);
	}
	callApiResults(L, api, "_load", {id}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	return absoluteIndex(L, -1);
}

int pushVillageJobs(
		lua_State *L, int api, int id, std::initializer_list<const char *> fields)
{
	pushCoreFields(L, fields);
	const int field_list = absoluteIndex(L, -1);
	if (hasCoreFunction(L, "native_village_store_jobs")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_jobs");
		lua_remove(L, -2);
		lua_pushvalue(L, id);
		lua_pushvalue(L, field_list);
		lua_call(L, 2, 1);
		if (lua_toboolean(L, -1))
			return absoluteIndex(L, -1);
		lua_pop(L, 1);
	}
	callApiResults(L, api, "_load", {id}, 1);
	if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
		lua_getfield(L, -1, "jobs");
		return absoluteIndex(L, -1);
	}
	lua_pushnil(L);
	return absoluteIndex(L, -1);
}

bool pushValueOrEmptyTable(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_toboolean(L, index) && lua_istable(L, index)) {
		lua_pushvalue(L, index);
		return true;
	}
	lua_newtable(L);
	return false;
}

double lookupNumberOrZero(lua_State *L, int table, int key)
{
	table = absoluteIndex(L, table);
	key = absoluteIndex(L, key);
	lua_pushvalue(L, key);
	lua_gettable(L, table);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return 0.0;
	}
	const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	return value;
}

double lookupFieldNumberOrZero(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return 0.0;
	}
	const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	return value;
}

bool tableHasTruthyKey(lua_State *L, int table, int key)
{
	table = absoluteIndex(L, table);
	key = absoluteIndex(L, key);
	lua_pushvalue(L, key);
	lua_gettable(L, table);
	const bool present = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return present;
}

double coreUsSeconds(lua_State *L)
{
	callCoreResults(L, "get_us_time", {}, 1);
	const double now = (lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0) / 1000000.0;
	lua_pop(L, 1);
	return now;
}

bool addAutoWoodlot(
		lua_State *L, int api, int deps, int id, int village, int tree, int lumber_needed)
{
	if (!lua_toboolean(L, tree) || !lua_toboolean(L, lumber_needed) ||
			truthyField(L, village, "alarm"))
		return false;
	lua_getfield(L, village, "resource_areas");
	const std::size_t area_count = lua_istable(L, -1) ? lua_objlen(L, -1) : 0;
	lua_pop(L, 1);
	lua_getfield(L, api, "MAX_RESOURCE_AREAS");
	double limit = 32.0;
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		limit = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (static_cast<double>(area_count) >= limit)
		return false;
	lua_getfield(L, deps, "next_woodlot_search");
	const int search_map = absoluteIndex(L, -1);
	const double now = coreUsSeconds(L);
	lua_pushvalue(L, id);
	lua_gettable(L, search_map);
	const double next_time =
			lua_toboolean(L, -1) && lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (now < next_time)
		return false;
	lua_pushvalue(L, id);
	lua_pushnumber(L, now + 10.0);
	lua_settable(L, search_map);
	callCoreResults(L, "native_mob_lumber_auto_candidate", {api, village, tree}, 1);
	const int candidate = absoluteIndex(L, -1);
	const bool have_candidate =
			!lua_isnil(L, candidate) && lua_toboolean(L, candidate) != 0;
	const std::string id_text = luaValueString(L, id);
	const std::string tree_text = luaValueString(L, tree);
	const std::string message = "[fm_villagers] event=woodlot_survey village=" + id_text +
								" tree=" + tree_text + " found=" +
								(!lua_isnil(L, candidate) ? "true" : "false") +
								" area_count=" + std::to_string(area_count);
	lua_pushliteral(L, "action");
	lua_pushlstring(L, message.data(), message.size());
	callCoreResults(L, "log", {-2, -1}, 0);
	lua_pop(L, 2);
	if (!have_candidate)
		return false;
	lua_getfield(L, deps, "copy");
	const int copy = absoluteIndex(L, -1);
	callCoreResults(L, "native_mob_lumber_accept_candidate",
			{api, copy, village, id, tree, candidate}, 1);
	return evalEqualsTrue(L, -1);
}

int planLumber(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int deps = lua_upvalueindex(2);
	if (lua_gettop(L) < 1)
		lua_settop(L, 1);
	const int id = 1;
	const int village = pushVillageView(L, api, id,
			{"alarm", "boundary", "building_wood", "id", "jobs", "lumber_tool_bootstrap",
					"meeting", "projects", "residents", "resource_areas",
					"sector_approach_bounds", "sectors", "setup_actor", "stockpile",
					"stockpile_start", "stock_targets"});
	if (!lua_toboolean(L, village))
		return 0;
	lua_getfield(L, village, "jobs");
	const int jobs = absoluteIndex(L, -1);
	if (lua_istable(L, jobs)) {
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			const int job = absoluteIndex(L, -1);
			if (lua_istable(L, job) &&
					stringFieldEquals(L, job, "managed_adapter", "lumber")) {
				lua_getfield(L, job, "expected");
				int tree = 0;
				if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
					lua_getfield(L, -1, "name");
					tree = absoluteIndex(L, -1);
				} else {
					lua_pushnil(L);
					tree = absoluteIndex(L, -1);
				}
				lua_getfield(L, deps, "trees_for_planks");
				const int tree_planks = absoluteIndex(L, -1);
				int plank = 0;
				if (lua_istable(L, tree_planks)) {
					lua_pushnil(L);
					while (lua_next(L, tree_planks) != 0) {
						const int value_top = lua_gettop(L);
						if (luaValuesEqual(L, -1, tree)) {
							plank = absoluteIndex(L, value_top - 1);
							lua_settop(L, value_top);
							break;
						}
						lua_settop(L, value_top - 1);
					}
					if (plank) {
						lua_pushvalue(L, plank);
						plank = absoluteIndex(L, -1);
					}
				}
				lua_getfield(L, deps, "production_tools");
				const int tools = absoluteIndex(L, -1);
				if (lua_toboolean(L, tree) && plank) {
					lua_getfield(L, job, "actor");
					if (!lua_toboolean(L, -1)) {
						lua_pop(L, 1);
						lua_getfield(L, village, "setup_actor");
						if (!lua_toboolean(L, -1)) {
							lua_pop(L, 1);
							lua_pushliteral(L, "");
						}
					}
					const int actor = absoluteIndex(L, -1);
					lua_getfield(L, job, "id");
					const int job_id = absoluteIndex(L, -1);
					callApiResults(L, tools, "connect_lumber_chain",
							{id, actor, tree, plank, job_id}, 0);
				}
				const int view = pushVillageView(L, api, id,
						{"id", "setup_actor", "residents", "jobs", "stockpile",
								"stockpile_start", "lumber_tool_bootstrap",
								"stock_targets"});
				int view_value = view;
				if (!lua_toboolean(L, view_value)) {
					lua_pop(L, 1);
					lua_pushvalue(L, village);
					view_value = absoluteIndex(L, -1);
				}
				callApiResults(L, tools, "ensure_lumber_tool", {view_value, job}, 0);
				lua_getfield(L, job, "id");
				return 1;
			}
			lua_settop(L, loop_top);
		}
	}
	// Lumber demand planning.
	{
		lua_getfield(L, village, "setup_actor");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "");
		}
		const int actor = absoluteIndex(L, -1);
		callApiResults(L, api, "get_stock_shortages", {id, actor}, 1);
		const int shortages = absoluteIndex(L, -1);
		if (!lua_toboolean(L, shortages)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		const int shortages_table = absoluteIndex(L, -1);
		callApiResults(L, api, "get_build_bill", {id}, 1);
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		const int build_bills = absoluteIndex(L, -1);
		lua_getfield(L, deps, "trunks");
		const int trunks = absoluteIndex(L, -1);
		lua_getfield(L, deps, "trees_for_planks");
		const int tree_planks = absoluteIndex(L, -1);
		lua_getfield(L, deps, "unmet_stock");
		const int unmet_stock = absoluteIndex(L, -1);
		callCoreResults(L, "native_mob_lumber_demand_context",
				{village, shortages_table, build_bills, trunks, tree_planks, unmet_stock},
				1);
		const int demand = absoluteIndex(L, -1);
		if (!lua_toboolean(L, demand) || !lua_istable(L, demand))
			return 0;
		const bool has_wood_area = truthyField(L, demand, "has_wood_area");
		lua_getfield(L, demand, "tree");
		const int tree = absoluteIndex(L, -1);
		lua_getfield(L, demand, "lumber_needed");
		const int lumber_needed = absoluteIndex(L, -1);
		lua_getfield(L, demand, "survey_needed");
		const int survey_needed = absoluteIndex(L, -1);
		if (!has_wood_area &&
				addAutoWoodlot(L, api, deps, id, village, tree, lumber_needed)) {
			lua_pushboolean(L, 1);
			return 1;
		}
		bool wood_areas_empty = true;
		bool wood_scan_complete = true;
		lua_getfield(L, village, "resource_areas");
		if (lua_istable(L, -1)) {
			const int resource_areas = absoluteIndex(L, -1);
			for (std::size_t index = 1, count = lua_objlen(L, resource_areas);
					index <= count; ++index) {
				const int loop_top = lua_gettop(L);
				lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
				const int area = absoluteIndex(L, -1);
				if (!lua_istable(L, area) || !stringFieldEquals(L, area, "kind", "wood"))
					goto area_next;
				if (!lua_istable(L, survey_needed))
					goto area_next;
				{
					lua_pushnil(L);
					const bool has_survey = lua_next(L, survey_needed) != 0;
					if (has_survey)
						lua_pop(L, 2);
					if (!has_survey)
						goto area_next;
				}
				{
					lua_pushliteral(L, "wood");
					const int group = absoluteIndex(L, -1);
					callApiResults(L, deps, "area_cursor", {group, id, area}, 1);
					const int state = absoluteIndex(L, -1);
					const double now = coreUsSeconds(L);
					lua_pushnumber(L, now);
					const int now_index = absoluteIndex(L, -1);
					lua_getfield(L, deps, "next_woodlot_search");
					const int search_map = absoluteIndex(L, -1);
					callCoreResults(L, "native_mob_lumber_area_survey",
							{api, id, area, survey_needed, state, search_map, now_index},
							1);
					const int step = absoluteIndex(L, -1);
					bool step_complete = false;
					bool step_empty = true;
					if (lua_toboolean(L, step) && lua_istable(L, step)) {
						step_complete = truthyField(L, step, "complete");
						step_empty = truthyField(L, step, "empty");
					}
					if (!lua_toboolean(L, step) || !step_complete)
						wood_scan_complete = false;
					if (lua_toboolean(L, step) && !step_empty)
						wood_areas_empty = false;
					lua_getfield(L, step, "survey");
					const int survey = absoluteIndex(L, -1);
					if (lua_toboolean(L, survey) && lua_istable(L, survey)) {
						lua_getfield(L, survey, "matches");
						const int matches = absoluteIndex(L, -1);
						lua_getfield(L, deps, "trees_for_planks");
						const int tree_plank_table = absoluteIndex(L, -1);
						lua_getfield(L, deps, "production_tools");
						const int tools = absoluteIndex(L, -1);
						lua_getfield(L, village, "building_wood");
						if (!lua_toboolean(L, -1)) {
							lua_pop(L, 1);
							lua_pushliteral(L, "default:wood");
						}
						const int building_wood = absoluteIndex(L, -1);
						if (lua_istable(L, matches)) {
							for (std::size_t m = 1, mc = lua_objlen(L, matches); m <= mc;
									++m) {
								lua_rawgeti(L, matches, static_cast<lua_Integer>(m));
								const int match = absoluteIndex(L, -1);
								callCoreResults(L, "native_mob_lumber_queue_match",
										{api, id, area, match, trunks, tools,
												building_wood},
										1);
								const int jid = absoluteIndex(L, -1);
								if (lua_toboolean(L, jid)) {
									lua_pushvalue(L, jid);
									return 1;
								}
								lua_pop(L, 1);
							}
						}
						(void)tree_plank_table;
					}
				}
			area_next:
				lua_settop(L, loop_top);
			}
		}
		if (wood_areas_empty && wood_scan_complete &&
				addAutoWoodlot(L, api, deps, id, village, tree, lumber_needed)) {
			lua_pushboolean(L, 1);
			return 1;
		}
	}
	return 0;
}

int processingConflictsWithBuild(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	callCoreResults(L, "native_mob_processing_conflicts_with_build", {api, 1, 2}, 1);
	const bool result = evalEqualsTrue(L, -1);
	lua_pushboolean(L, result ? 1 : 0);
	return 1;
}

int planMaterialProcessing(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int deps = lua_upvalueindex(2);
	if (lua_gettop(L) < 1)
		lua_settop(L, 1);
	const int id = 1;
	const int village = pushVillageView(L, api, id,
			{"alarm", "building_wood", "job_stock_targets", "jobs", "residents",
					"resource_areas", "setup_actor", "stock_targets"});
	if (!lua_toboolean(L, village) || !lua_istable(L, village) ||
			truthyField(L, village, "alarm"))
		return 0;
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absoluteIndex(L, -1);
	callApiResults(L, api, "get_build_bill", {id}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int build_bills = absoluteIndex(L, -1);
	callApiResults(L, api, "get_stockpile", {id, actor}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int stock = absoluteIndex(L, -1);
	callApiResults(L, api, "get_stockpile_slot_locks", {id, actor}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int stock_locks = absoluteIndex(L, -1);
	lua_getfield(L, deps, "production_tools");
	const int production_tools = absoluteIndex(L, -1);
	lua_getfield(L, production_tools, "furnace_outputs");
	const int furnace_outputs = absoluteIndex(L, -1);
	lua_getfield(L, production_tools, "recipes_for_output");
	const int recipes_for_output = absoluteIndex(L, -1);
	callCoreResults(L, "native_mob_processing_target_context",
			{api, village, stock, stock_locks, furnace_outputs, recipes_for_output}, 1);
	const int target_context = absoluteIndex(L, -1);
	if (!lua_toboolean(L, target_context) || !lua_istable(L, target_context)) {
		lua_pushnil(L);
		lua_pushliteral(L, "could not create processing target context");
		return 2;
	}
	lua_getfield(L, village, "job_stock_targets");
	const int old_targets = absoluteIndex(L, -1);
	if (!lua_toboolean(L, old_targets) || !lua_istable(L, old_targets)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int old_job_targets = absoluteIndex(L, -1);
	lua_getfield(L, target_context, "job_targets");
	const int job_targets = absoluteIndex(L, -1);
	callCoreResults(L, "native_mob_processing_add_village_targets",
			{target_context, build_bills}, 0);
	int pick_upgrade = 0, pick_recipe = 0;
	if (hasApiFunction(L, api, "next_pickaxe_upgrade"))
		callApiResults(L, api, "next_pickaxe_upgrade", {id}, 2);
	else {
		lua_pushnil(L);
		lua_pushnil(L);
	}
	pick_recipe = absoluteIndex(L, -1);
	pick_upgrade = absoluteIndex(L, -2);
	bool pick_needed = false;
	if (lua_toboolean(L, pick_upgrade) && hasApiFunction(L, api, "has_usable_pickaxe")) {
		callApiResults(L, api, "has_usable_pickaxe", {id}, 1);
		pick_needed = !lua_toboolean(L, -1);
		lua_pop(L, 1);
	}
	const bool pick_recipe_ready = pick_needed && lua_istable(L, pick_recipe);
	auto callTarget = [&](int name, double count, bool include, int preferred) {
		lua_pushnumber(L, count);
		const int count_index = absoluteIndex(L, -1);
		lua_pushnumber(L, 0);
		const int depth = absoluteIndex(L, -1);
		lua_pushboolean(L, include ? 1 : 0);
		const int include_index = absoluteIndex(L, -1);
		if (preferred)
			lua_pushvalue(L, preferred);
		else
			lua_pushnil(L);
		const int preferred_index = absoluteIndex(L, -1);
		callCoreResults(L, "native_mob_processing_add_target",
				{target_context, name, count_index, depth, include_index,
						preferred_index},
				1);
		lua_pop(L, 1);
	};
	if (lua_toboolean(L, pick_upgrade))
		callTarget(pick_upgrade, 1, true, pick_recipe);
	int axe_upgrade = 0, axe_recipe = 0;
	if (!pick_needed && hasApiFunction(L, api, "next_axe_upgrade"))
		callApiResults(L, api, "next_axe_upgrade", {id}, 2);
	else {
		lua_pushnil(L);
		lua_pushnil(L);
	}
	axe_recipe = absoluteIndex(L, -1);
	axe_upgrade = absoluteIndex(L, -2);
	if (lua_toboolean(L, axe_upgrade))
		callTarget(axe_upgrade, 1, true, axe_recipe);
	int shovel_upgrade = 0, shovel_recipe = 0;
	if (!pick_needed && hasApiFunction(L, api, "next_shovel_upgrade"))
		callApiResults(L, api, "next_shovel_upgrade", {id}, 2);
	else {
		lua_pushnil(L);
		lua_pushnil(L);
	}
	shovel_recipe = absoluteIndex(L, -1);
	shovel_upgrade = absoluteIndex(L, -2);
	if (lua_toboolean(L, shovel_upgrade))
		callTarget(shovel_upgrade, 1, true, shovel_recipe);
	int sword_upgrade = 0, sword_recipe = 0, sword_guard = 0;
	if (hasApiFunction(L, api, "next_sword_upgrade"))
		callApiResults(L, api, "next_sword_upgrade", {id}, 3);
	else {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
	}
	sword_guard = absoluteIndex(L, -1);
	sword_recipe = absoluteIndex(L, -2);
	sword_upgrade = absoluteIndex(L, -3);
	if (lua_toboolean(L, sword_upgrade))
		callTarget(sword_upgrade,
				lua_toboolean(L, sword_guard) && lua_isnumber(L, sword_guard)
						? lua_tonumber(L, sword_guard)
						: 1.0,
				true, sword_recipe);
	bool has_field = false;
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int resource_areas = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, resource_areas); index <= count;
				++index) {
			lua_rawgeti(L, resource_areas, static_cast<lua_Integer>(index));
			const int area = absoluteIndex(L, -1);
			const bool is_field = lua_istable(L, area) &&
								  stringFieldEquals(L, area, "kind", "field") &&
								  fieldEqualsValue(L, area, "actor", actor);
			lua_pop(L, 1);
			if (is_field) {
				has_field = true;
				break;
			}
		}
	}
	int hoe_upgrade = 0, hoe_recipe = 0;
	if (has_field && hasApiFunction(L, api, "next_hoe_upgrade"))
		callApiResults(L, api, "next_hoe_upgrade", {id}, 2);
	else {
		lua_pushnil(L);
		lua_pushnil(L);
	}
	hoe_recipe = absoluteIndex(L, -1);
	hoe_upgrade = absoluteIndex(L, -2);
	if (lua_toboolean(L, hoe_upgrade))
		callTarget(hoe_upgrade, 1, true, hoe_recipe);
	callApiResults(L, api, "get_stockpile", {id, actor}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int hoe_stock = absoluteIndex(L, -1);
	callApiResults(L, api, "get_stockpile_slot_locks", {id, actor}, 1);
	const int hoe_locks = absoluteIndex(L, -1);
	callCoreResults(L, "native_mob_processing_has_hoe",
			{api, id, village, hoe_stock, hoe_locks}, 1);
	const bool has_hoe = lua_toboolean(L, -1) != 0;
	if (has_field && !has_hoe) {
		if (lua_toboolean(L, hoe_upgrade))
			lua_pushvalue(L, hoe_upgrade);
		else
			lua_pushliteral(L, "farming:hoe_wood");
		const int needed_hoe = absoluteIndex(L, -1);
		lua_getglobal(L, "core");
		const int core = absoluteIndex(L, -1);
		lua_getfield(L, core, "registered_items");
		const int items = absoluteIndex(L, -1);
		lua_pushvalue(L, needed_hoe);
		lua_gettable(L, items);
		const bool registered = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (registered)
			callTarget(needed_hoe, 1, true, 0);
	}
	callCoreResults(L, "native_mob_processing_store_targets",
			{id, old_job_targets, job_targets}, 2);
	const int saved = absoluteIndex(L, -1);
	const int changed = absoluteIndex(L, -2);
	if (lua_toboolean(L, changed)) {
		if (!lua_toboolean(L, saved)) {
			lua_pushnil(L);
			lua_pushliteral(L, "could not save construction supply targets");
			return 2;
		}
		lua_pushvalue(L, job_targets);
		lua_setfield(L, village, "job_stock_targets");
	}
	callCoreResults(
			L, "native_mob_link_material_producers", {api, village, id, build_bills}, 0);
	callApiResults(L, api, "get_stock_shortages", {id, actor}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int shortages = absoluteIndex(L, -1);
	// Direct wood processing from build bills.
	if (lua_istable(L, build_bills)) {
		const bool tools_available = lua_istable(L, production_tools);
		for (std::size_t index = 1, count = lua_objlen(L, build_bills); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, build_bills, static_cast<lua_Integer>(index));
			const int bill = absoluteIndex(L, -1);
			const double wood_needed =
					lua_istable(L, bill)
							? lookupFieldNumberOrZero(L, bill, "default:wood")
							: 0.0;
			if (!lua_istable(L, bill) || wood_needed <= 0) {
				lua_settop(L, loop_top);
				continue;
			}
			lua_getfield(L, bill, "actor");
			const int bill_actor = absoluteIndex(L, -1);
			callApiResults(L, api, "get_stockpile", {id, bill_actor}, 1);
			if (!lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				lua_newtable(L);
			}
			const int slots = absoluteIndex(L, -1);
			callApiResults(L, api, "get_stockpile_slot_locks", {id, bill_actor}, 1);
			const int locks = absoluteIndex(L, -1);
			callCoreResults(L, "native_mob_processing_stock_counts", {slots, locks}, 1);
			const int counts = absoluteIndex(L, -1);
			const double have =
					lua_toboolean(L, counts) && lua_istable(L, counts)
							? lookupFieldNumberOrZero(L, counts, "default:wood")
							: 0.0;
			const double logs =
					lua_toboolean(L, counts) && lua_istable(L, counts)
							? lookupFieldNumberOrZero(L, counts, "default:tree")
							: 0.0;
			if (have < wood_needed && logs > 0) {
				lua_pushliteral(L, "default:tree");
				const int tree_item = absoluteIndex(L, -1);
				lua_pushliteral(L, "default:wood");
				const int plank_item = absoluteIndex(L, -1);
				lua_pushnumber(L, 1);
				const int amount = absoluteIndex(L, -1);
				callApiResults(L, api, "find_processing_recipe",
						{tree_item, plank_item, amount}, 1);
				const int recipe = absoluteIndex(L, -1);
				if (lua_toboolean(L, recipe)) {
					callApiResults(
							L, api, "queue_processing", {id, bill_actor, recipe}, 1);
					const int process_job = absoluteIndex(L, -1);
					if (tools_available) {
						callApiResults(L, production_tools, "connect_lumber_chain",
								{id, bill_actor, tree_item, plank_item}, 0);
					}
					if (lua_toboolean(L, process_job)) {
						lua_pushvalue(L, process_job);
						return 1;
					}
				}
			}
			lua_settop(L, loop_top);
		}
	}
	// Stock-based processing planning.
	callApiResults(L, api, "get_stockpile", {id, actor}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int stock2 = absoluteIndex(L, -1);
	callApiResults(L, api, "get_stockpile_slot_locks", {id, actor}, 1);
	const int locks2 = absoluteIndex(L, -1);
	callCoreResults(L, "native_mob_processing_stock_counts", {stock2, locks2}, 1);
	const int available = absoluteIndex(L, -1);
	callCoreResults(L, "native_mob_plan_build_processing_dependency",
			{api, village, id, build_bills, available, production_tools}, 2);
	const int build_waiting = absoluteIndex(L, -1);
	const int build_process = absoluteIndex(L, -2);
	if (lua_toboolean(L, build_process)) {
		lua_pushvalue(L, build_process);
		return 1;
	}
	if (lua_toboolean(L, build_waiting)) {
		lua_pushnil(L);
		return 1;
	}
	const bool has_cook = hasApiFunction(L, api, "queue_default_cooking_recipe");
	if ((lua_toboolean(L, available) && lua_istable(L, available)
						? lookupFieldNumberOrZero(L, available, "default:cobble")
						: 0.0) > 0 &&
			has_cook) {
		callApiResults(L, api, "get_build_bill", {id}, 1);
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		const int bills2 = absoluteIndex(L, -1);
		if (lua_istable(L, bills2)) {
			for (std::size_t index = 1, count = lua_objlen(L, bills2); index <= count;
					++index) {
				lua_rawgeti(L, bills2, static_cast<lua_Integer>(index));
				const int bill = absoluteIndex(L, -1);
				const double stone_need =
						lua_istable(L, bill)
								? lookupFieldNumberOrZero(L, bill, "default:stone")
								: 0.0;
				const double stone_have =
						lua_toboolean(L, available) && lua_istable(L, available)
								? lookupFieldNumberOrZero(L, available, "default:stone")
								: 0.0;
				lua_pop(L, 1);
				if (stone_need > stone_have) {
					lua_pushliteral(L, "default:cobble");
					const int cobble = absoluteIndex(L, -1);
					lua_pushliteral(L, "default:stone");
					const int stone = absoluteIndex(L, -1);
					callApiResults(L, api, "queue_default_cooking_recipe",
							{id, cobble, stone}, 1);
					if (lua_toboolean(L, -1)) {
						lua_pushvalue(L, -1);
						return 1;
					}
				}
			}
		}
	}
	// Smelting.
	{
		struct Recipe
		{
			const char *input;
			const char *output;
		};
		const Recipe smelting[4] = {{"default:iron_lump", "default:steel_ingot"},
				{"default:copper_lump", "default:copper_ingot"},
				{"default:tin_lump", "default:tin_ingot"},
				{"default:gold_lump", "default:gold_ingot"}};
		for (const Recipe &recipe : smelting) {
			lua_pushstring(L, recipe.input);
			const int input = absoluteIndex(L, -1);
			const double input_count =
					lua_toboolean(L, available) && lua_istable(L, available)
							? lookupNumberOrZero(L, available, input)
							: 0.0;
			lua_getglobal(L, "core");
			const int core = absoluteIndex(L, -1);
			lua_getfield(L, core, "registered_items");
			const int items = absoluteIndex(L, -1);
			lua_pushstring(L, recipe.output);
			lua_gettable(L, items);
			const bool registered = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!pick_needed && input_count > 0 && registered && has_cook) {
				if (lua_istable(L, shortages)) {
					for (std::size_t index = 1, count = lua_objlen(L, shortages);
							index <= count; ++index) {
						const int loop_top = lua_gettop(L);
						lua_rawgeti(L, shortages, static_cast<lua_Integer>(index));
						const int shortage = absoluteIndex(L, -1);
						if (lua_istable(L, shortage) &&
								stringFieldEquals(L, shortage, "name", recipe.output) &&
								lookupFieldNumberOrZero(
										L, shortage, "pending_transfers") == 0) {
							lua_pushvalue(L, shortage);
							const int shortage_view = absoluteIndex(L, -1);
							lua_getfield(L, deps, "unmet_stock");
							lua_pushvalue(L, shortage_view);
							lua_call(L, 1, 1);
							const bool unmet =
									lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
							lua_pop(L, 1);
							if (unmet) {
								lua_pushstring(L, recipe.output);
								const int output = absoluteIndex(L, -1);
								callApiResults(L, api, "queue_default_cooking_recipe",
										{id, input, output}, 1);
								const int cooking = absoluteIndex(L, -1);
								if (lua_toboolean(L, cooking)) {
									lua_pushvalue(L, cooking);
									return 1;
								}
							}
						}
						lua_settop(L, loop_top);
					}
				}
			}
			lua_pop(L, 3);
		}
	}
	// Replacement pick recipe.
	if (pick_recipe_ready && lua_toboolean(L, pick_upgrade) &&
			lua_istable(L, pick_recipe)) {
		bool enough = true;
		lua_pushnil(L);
		while (lua_next(L, pick_recipe) != 0) {
			const int value_top = lua_gettop(L);
			const int key = absoluteIndex(L, value_top - 1);
			const double count =
					lua_isnumber(L, value_top) ? lua_tonumber(L, value_top) : 0.0;
			const double have = lua_toboolean(L, available) && lua_istable(L, available)
										? lookupNumberOrZero(L, available, key)
										: 0.0;
			lua_settop(L, value_top - 1);
			if (have < count) {
				enough = false;
				break;
			}
		}
		if (enough) {
			callApiResults(
					L, api, "find_processing_recipe", {pick_recipe, pick_upgrade}, 1);
			const int recipe = absoluteIndex(L, -1);
			if (lua_toboolean(L, recipe)) {
				callApiResults(L, api, "queue_processing", {id, actor, recipe}, 1);
				const int process_id = absoluteIndex(L, -1);
				if (lua_toboolean(L, process_id)) {
					lua_pushvalue(L, process_id);
					return 1;
				}
			}
		}
	}
	// General shortage processing.
	if (lua_istable(L, shortages)) {
		for (std::size_t index = 1, count = lua_objlen(L, shortages); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, shortages, static_cast<lua_Integer>(index));
			const int shortage = absoluteIndex(L, -1);
			bool skip = false;
			if (lua_istable(L, shortage) && pick_recipe_ready &&
					lua_istable(L, pick_recipe)) {
				lua_getfield(L, shortage, "name");
				const int shortage_name = absoluteIndex(L, -1);
				const bool same_pick = luaValuesEqual(L, shortage_name, pick_upgrade);
				const bool in_pick_recipe =
						tableHasTruthyKey(L, pick_recipe, shortage_name);
				if (!same_pick && !in_pick_recipe) {
					lua_getfield(L, deps, "production_tools");
					const int tools = absoluteIndex(L, -1);
					callApiResults(
							L, tools, "recipes_for_output", {shortage_name, village}, 1);
					if (!lua_toboolean(L, -1)) {
						lua_pop(L, 1);
						lua_newtable(L);
					}
					const int sources = absoluteIndex(L, -1);
					bool consumes = false;
					if (lua_istable(L, sources)) {
						for (std::size_t s = 1, sc = lua_objlen(L, sources); s <= sc;
								++s) {
							lua_rawgeti(L, sources, static_cast<lua_Integer>(s));
							const int inputs = absoluteIndex(L, -1);
							if (lua_istable(L, inputs)) {
								lua_pushnil(L);
								while (lua_next(L, inputs) != 0) {
									if (tableHasTruthyKey(L, pick_recipe, -2)) {
										consumes = true;
										lua_pop(L, 2);
										break;
									}
									lua_pop(L, 1);
								}
							}
							lua_pop(L, 1);
							if (consumes)
								break;
						}
					}
					if (consumes)
						skip = true;
				}
			}
			if (!skip && lua_istable(L, shortage)) {
				lua_getfield(L, shortage, "name");
				const int shortage_name = absoluteIndex(L, -1);
				const bool pending_zero =
						lookupFieldNumberOrZero(L, shortage, "pending_transfers") == 0;
				lua_getfield(L, deps, "unmet_stock");
				lua_pushvalue(L, shortage);
				lua_call(L, 1, 1);
				const bool unmet = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
				lua_pop(L, 1);
				if (pending_zero && unmet) {
					lua_getfield(L, deps, "production_tools");
					const int tools = absoluteIndex(L, -1);
					callApiResults(
							L, tools, "recipes_for_output", {shortage_name, village}, 1);
					const int sources = absoluteIndex(L, -1);
					if (lua_toboolean(L, sources) && lua_istable(L, sources)) {
						for (std::size_t s = 1, sc = lua_objlen(L, sources); s <= sc;
								++s) {
							const int inner_top = lua_gettop(L);
							lua_rawgeti(L, sources, static_cast<lua_Integer>(s));
							const int inputs = absoluteIndex(L, -1);
							bool conflict = false;
							if (pick_needed && lua_istable(L, pick_recipe)) {
								const bool same_pick =
										luaValuesEqual(L, shortage_name, pick_upgrade);
								const bool in_pick_recipe =
										tableHasTruthyKey(L, pick_recipe, shortage_name);
								if (!same_pick && !in_pick_recipe &&
										lua_istable(L, inputs)) {
									lua_pushnil(L);
									while (lua_next(L, inputs) != 0) {
										if (tableHasTruthyKey(L, pick_recipe, -2)) {
											conflict = true;
											lua_pop(L, 2);
											break;
										}
										lua_pop(L, 1);
									}
								}
							}
							bool ingredients = !conflict;
							if (ingredients && lua_istable(L, inputs)) {
								lua_pushnil(L);
								while (lua_next(L, inputs) != 0) {
									const int value_top = lua_gettop(L);
									const int input_key = absoluteIndex(L, value_top - 1);
									const double needed =
											lua_isnumber(L, value_top)
													? lua_tonumber(L, value_top)
													: 0.0;
									const double have =
											lua_toboolean(L, available) &&
															lua_istable(L, available)
													? lookupNumberOrZero(
															  L, available, input_key)
													: 0.0;
									lua_settop(L, value_top - 1);
									if (have < needed) {
										ingredients = false;
										break;
									}
								}
							}
							if (ingredients) {
								callApiResults(L, api, "find_processing_recipe",
										{inputs, shortage_name}, 1);
								const int recipe = absoluteIndex(L, -1);
								if (lua_toboolean(L, recipe)) {
									callApiResults(L, api, "queue_processing",
											{id, actor, recipe}, 1);
									const int process_id = absoluteIndex(L, -1);
									if (lua_toboolean(L, process_id)) {
										const int jobs2 = pushVillageJobs(L, api, id,
												{"kind", "actor", "item", "id"});
										const int residents = pushVillageView(
												L, api, id, {"residents"});
										if (lua_istable(L, jobs2)) {
											for (std::size_t j = 1,
															 jc = lua_objlen(L, jobs2);
													j <= jc; ++j) {
												const int job_loop_top = lua_gettop(L);
												lua_rawgeti(L, jobs2,
														static_cast<lua_Integer>(j));
												const int job = absoluteIndex(L, -1);
												bool link =
														lua_istable(L, job) &&
														stringFieldEquals(L, job, "kind",
																"build") &&
														fieldEqualsValue(
																L, job, "actor", actor) &&
														fieldEqualsValue(L, job, "item",
																shortage_name);
												if (link) {
													callCoreResults(L,
															"native_mob_builder_has_material",
															{api, residents, id, job}, 1);
													link = !evalEqualsTrue(L, -1);
													lua_pop(L, 1);
												}
												if (link) {
													lua_getfield(L, job, "id");
													const int job_id =
															absoluteIndex(L, -1);
													callApiResults(L, api,
															"link_existing_job_prerequisite",
															{id, job_id, process_id}, 0);
												}
												lua_settop(L, job_loop_top);
											}
										}
										lua_pushvalue(L, process_id);
										return 1;
									}
								}
							}
							lua_settop(L, inner_top);
						}
					}
				}
			}
			lua_settop(L, loop_top);
		}
	}
	// Plank source fallback.
	struct PlankPair
	{
		const char *tree;
		const char *plank;
	};
	const PlankPair plank_sources[5] = {{"default:tree", "default:wood"},
			{"default:jungletree", "default:junglewood"},
			{"default:pine_tree", "default:pine_wood"},
			{"default:acacia_tree", "default:acacia_wood"},
			{"default:aspen_tree", "default:aspen_wood"}};
	if (lua_istable(L, shortages)) {
		for (std::size_t index = 1, count = lua_objlen(L, shortages); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, shortages, static_cast<lua_Integer>(index));
			const int shortage = absoluteIndex(L, -1);
			bool active = lua_istable(L, shortage) &&
						  lookupFieldNumberOrZero(L, shortage, "pending_transfers") == 0;
			if (active) {
				lua_getfield(L, deps, "unmet_stock");
				lua_pushvalue(L, shortage);
				lua_call(L, 1, 1);
				active = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
				lua_pop(L, 1);
			}
			if (active) {
				for (const PlankPair &pair : plank_sources) {
					if (!stringFieldEquals(L, shortage, "name", pair.plank))
						continue;
					lua_pushstring(L, pair.tree);
					const int tree = absoluteIndex(L, -1);
					const double logs =
							lua_toboolean(L, available) && lua_istable(L, available)
									? lookupNumberOrZero(L, available, tree)
									: 0.0;
					if (logs > 0) {
						lua_pushstring(L, pair.plank);
						const int plank = absoluteIndex(L, -1);
						lua_pushnumber(L, 1);
						const int amount = absoluteIndex(L, -1);
						callApiResults(L, api, "find_processing_recipe",
								{tree, plank, amount}, 1);
						const int recipe = absoluteIndex(L, -1);
						if (lua_toboolean(L, recipe)) {
							return callApiAll(
									L, api, "queue_processing", {id, actor, recipe});
						}
					}
				}
			}
			lua_settop(L, loop_top);
		}
	}
	return 0;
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

int ModApiFmMob::l_native_village_register_default_wood_processing_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (lua_gettop(L) < 8)
		lua_settop(L, 8);
	const int api = 1;
	lua_createtable(L, 0, 7);
	const int deps = absoluteIndex(L, -1);
	const char *fields[7] = {"copy", "trunks", "trees_for_planks", "production_tools",
			"next_woodlot_search", "area_cursor", "unmet_stock"};
	for (int index = 0; index < 7; ++index) {
		lua_pushvalue(L, index + 2);
		lua_setfield(L, deps, fields[index]);
	}
	setClosureField(L, api, "plan_lumber", planLumber, {api, deps});
	setClosureField(L, api, "processing_conflicts_with_build",
			processingConflictsWithBuild, {api, deps});
	setClosureField(
			L, api, "plan_material_processing", planMaterialProcessing, {api, deps});
	return 0;
}
