// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <string>
#include <unordered_set>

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

bool fieldIsString(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool result = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	return result;
}

bool fieldEqualsString(lua_State *L, int table, const char *name, const char *expected)
{
	lua_getfield(L, table, name);
	lua_pushstring(L, expected);
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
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

std::string fieldText(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	std::string text = luaValueString(L, -1);
	lua_pop(L, 1);
	return text;
}

double numberOrZeroField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	double value = 0;
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return value;
}

int pushCarriedOrEmpty(lua_State *L, int resident)
{
	lua_getfield(L, resident, "carried");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	return absoluteIndex(L, -1);
}

bool valueIsEmptyString(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	return lua_type(L, index) == LUA_TSTRING && lua_objlen(L, index) == 0;
}

bool residentCarriedEmpty(lua_State *L, int resident)
{
	const int carried = pushCarriedOrEmpty(L, resident);
	const bool empty = valueIsEmptyString(L, carried);
	lua_pop(L, 1);
	return empty;
}

bool tableTruthyKey(lua_State *L, int table, int key)
{
	table = absoluteIndex(L, table);
	key = absoluteIndex(L, key);
	lua_pushvalue(L, key);
	lua_gettable(L, table);
	const bool truthy = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return truthy;
}

bool tableFieldNotNil(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool not_nil = !lua_isnil(L, -1);
	lua_pop(L, 1);
	return not_nil;
}

int buildSnapshot(lua_State *L, int job, std::initializer_list<const char *> keys)
{
	lua_createtable(L, static_cast<int>(keys.size()), 0);
	const int list = absoluteIndex(L, -1);
	int index = 1;
	for (const char *key : keys) {
		lua_createtable(L, 0, 2);
		const int item = absoluteIndex(L, -1);
		lua_pushstring(L, key);
		lua_setfield(L, item, "key");
		lua_getfield(L, job, key);
		lua_setfield(L, item, "value");
		lua_rawseti(L, list, index++);
	}
	return list;
}

bool restartable(lua_State *L, int job)
{
	const std::string kind = stringField(L, job, "kind");
	if (kind == "gather") {
		if (!truthyField(L, job, "harvest_phase"))
			return true;
		return fieldEqualsString(L, job, "harvest_phase", "harvested") &&
			   fieldIsString(L, job, "source_guid") &&
			   !stringField(L, job, "source_guid").empty();
	}
	if (kind == "build")
		return !truthyField(L, job, "build_item");
	if (kind == "path_repair_fill")
		return !truthyField(L, job, "fill_phase");
	if (kind == "process")
		return !truthyField(L, job, "processed") &&
			   !truthyField(L, job, "processing_phase");
	if (kind == "cook")
		return !truthyField(L, job, "phase") && !truthyField(L, job, "pending") &&
			   !truthyField(L, job, "input_item") && !truthyField(L, job, "fuel_item") &&
			   !truthyField(L, job, "return_fuel_state");
	if (kind == "clear_water")
		return !truthyField(L, job, "bucket_before") &&
			   !truthyField(L, job, "bucket_after") && !truthyField(L, job, "pending");
	if (kind == "fetch_tool" || kind == "fetch_wheat_seed" || kind == "fetch_crop_seed")
		return true;
	if (kind == "prepare_soil")
		return !truthyField(L, job, "seed_before") && !truthyField(L, job, "plant_phase");
	if (kind == "plant_wheat" || kind == "plant_crop" || kind == "replant")
		return !truthyField(L, job, "seed_before") &&
			   !truthyField(L, job, "plant_phase") &&
			   !truthyField(L, job, "returning_seed");
	return false;
}

int pushStockTargetPosition(lua_State *L, int api, int village, int job)
{
	lua_pushboolean(L, 1);
	const int true_index = absoluteIndex(L, -1);
	lua_getfield(L, job, "stock_target");
	if (lua_toboolean(L, -1)) {
		const int stock_target = absoluteIndex(L, -1);
		callApiResults(L, api, "_position", {stock_target, true_index}, 1);
		if (lua_toboolean(L, -1))
			return absoluteIndex(L, -1);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "stockpile");
	const int stockpile = absoluteIndex(L, -1);
	callApiResults(L, api, "_position", {stockpile, true_index}, 1);
	return absoluteIndex(L, -1);
}

bool buildCellMatchesPlaced(lua_State *L, int api, int job, int node, int work_pos)
{
	if (!hasApiFunction(L, api, "_build_cell_matches") ||
			!truthyField(L, job, "expected"))
		return false;
	lua_getfield(L, job, "expected");
	const int expected = absoluteIndex(L, -1);
	if (!lua_istable(L, expected))
		return false;
	callApiResults(L, api, "_build_cell_matches", {expected, node, work_pos}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pop(L, 1);
	lua_getfield(L, job, "actor");
	const int actor = absoluteIndex(L, -1);
	callCoreResults(L, "is_protected", {work_pos, actor}, 1);
	const bool protected_pos = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return !protected_pos;
}

bool parseSeedName(const std::string &name, std::string *modname, std::string *plant)
{
	const std::string sep = ":seed_";
	const std::size_t pos = name.find(sep);
	if (pos == std::string::npos || pos == 0)
		return false;
	const std::string prefix = name.substr(0, pos);
	const std::string suffix = name.substr(pos + sep.size());
	if (suffix.empty())
		return false;
	auto valid = [](const std::string &value) {
		for (unsigned char c : value) {
			if (!std::isalnum(c) && c != '_' && c != '-')
				return false;
		}
		return true;
	};
	if (!valid(prefix) || !valid(suffix))
		return false;
	*modname = prefix;
	*plant = suffix;
	return true;
}

bool parsePlantStageName(const std::string &name, std::string *modname,
		std::string *plant, std::string *stage)
{
	const std::size_t colon = name.find(':');
	if (colon == std::string::npos || colon == 0)
		return false;
	const std::size_t underscore = name.rfind('_');
	if (underscore == std::string::npos || underscore <= colon + 1 ||
			underscore + 1 >= name.size())
		return false;
	const std::string prefix = name.substr(0, colon);
	const std::string plant_part = name.substr(colon + 1, underscore - colon - 1);
	const std::string stage_part = name.substr(underscore + 1);
	if (prefix.empty() || plant_part.empty() || stage_part.empty())
		return false;
	for (unsigned char c : prefix) {
		if (!std::isalnum(c) && c != '_' && c != '-')
			return false;
	}
	for (unsigned char c : plant_part) {
		if (!std::isalnum(c) && c != '_' && c != '-')
			return false;
	}
	for (unsigned char c : stage_part) {
		if (!std::isdigit(c))
			return false;
	}
	*modname = prefix;
	*plant = plant_part;
	*stage = stage_part;
	return true;
}

bool checkPlantedStage(lua_State *L, const std::string &seed_mod,
		const std::string &plant_name, int node)
{
	lua_getfield(L, node, "name");
	const std::string node_name = stringValue(L, -1);
	lua_pop(L, 1);
	std::string stage_mod, stage_name, stage;
	if (!parsePlantStageName(node_name, &stage_mod, &stage_name, &stage))
		return false;
	if (stage_mod != seed_mod || stage_name != plant_name)
		return false;
	lua_pushliteral(L, "farming");
	lua_rawget(L, LUA_GLOBALSINDEX);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, "registered_plants");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return false;
	}
	lua_pushlstring(L, plant_name.data(), plant_name.size());
	lua_gettable(L, -2);
	const bool have_plant = lua_toboolean(L, -1) != 0 && lua_istable(L, -1);
	if (!have_plant) {
		lua_pop(L, 3);
		return false;
	}
	lua_getfield(L, -1, "steps");
	const bool steps_number = lua_type(L, -1) == LUA_TNUMBER;
	const double steps = steps_number ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (steps_number) {
		char *end = nullptr;
		const double stage_number = std::strtod(stage.c_str(), &end);
		const bool parsed = end && *end == '\0';
		lua_pop(L, 3);
		return parsed && stage_number <= steps;
	}
	lua_pop(L, 3);
	return false;
}

std::string itemStackToText(lua_State *L, int stack)
{
	if (!callMethod(L, stack, "to_string", {}, 1))
		lua_pushnil(L);
	const std::string text = luaValueString(L, -1);
	lua_pop(L, 1);
	return text;
}

void logAction(lua_State *L, const std::string &message)
{
	lua_pushliteral(L, "action");
	lua_pushlstring(L, message.data(), message.size());
	callCoreResults(L, "log", {-2, -1}, 0);
	lua_pop(L, 2);
}

int recoverAssignments(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int village = 1;
	const int active = 2;
	if (!lua_istable(L, village) || !lua_istable(L, active)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid assignment recovery state");
		return 2;
	}
	lua_getfield(L, village, "residents");
	const int residents = absoluteIndex(L, -1);
	lua_getfield(L, village, "jobs");
	const int jobs = absoluteIndex(L, -1);
	if (!lua_istable(L, residents) || !lua_istable(L, jobs)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid assignment recovery state");
		return 2;
	}
	std::unordered_set<std::string> busy;
	lua_pushnil(L);
	while (lua_next(L, active) != 0) {
		const int value_top = lua_gettop(L);
		const int lease = absoluteIndex(L, value_top);
		if (lua_istable(L, lease)) {
			lua_getfield(L, lease, "resident");
			if (lua_type(L, -1) == LUA_TSTRING)
				busy.insert(stringValue(L, -1));
			lua_pop(L, 1);
		}
		lua_settop(L, value_top - 1);
	}
	auto busyContains = [&](int resident_id) {
		return lua_type(L, resident_id) == LUA_TSTRING &&
			   busy.count(stringValue(L, resident_id)) != 0;
	};
	lua_createtable(L, 0, 0);
	const int changed = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int retired = absoluteIndex(L, -1);

	// First pass: retire empty deliveries.
	const std::size_t initial_jobs = lua_objlen(L, jobs);
	for (std::size_t index = initial_jobs; index >= 1; --index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		const int job = absoluteIndex(L, -1);
		lua_getfield(L, job, "id");
		const int job_id = absoluteIndex(L, -1);
		bool required_by_another = false;
		for (std::size_t p = 1, pc = lua_objlen(L, jobs); p <= pc; ++p) {
			const int parent_top = lua_gettop(L);
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(p));
			const int parent = absoluteIndex(L, -1);
			if (!lua_rawequal(L, parent, job)) {
				lua_getfield(L, parent, "depends_on");
				if (lua_istable(L, -1)) {
					const int deps = absoluteIndex(L, -1);
					for (std::size_t d = 1, dc = lua_objlen(L, deps); d <= dc; ++d) {
						lua_rawgeti(L, deps, static_cast<lua_Integer>(d));
						if (luaValuesEqual(L, -1, job_id))
							required_by_another = true;
						lua_pop(L, 1);
						if (required_by_another)
							break;
					}
				}
			}
			lua_settop(L, parent_top);
			if (required_by_another)
				break;
		}
		bool resident_truthy = false;
		int resident = 0;
		bool pending_zero = false;
		if (truthyField(L, job, "resident")) {
			lua_getfield(L, job, "resident");
			const int resident_id = absoluteIndex(L, -1);
			lua_pushvalue(L, resident_id);
			lua_gettable(L, residents);
			resident = absoluteIndex(L, -1);
			resident_truthy = lua_toboolean(L, resident) != 0;
			if (resident_truthy && lua_istable(L, resident) &&
					!truthyField(L, resident, "transfer") &&
					residentCarriedEmpty(L, resident) &&
					hasApiFunction(L, api, "resident_inventory_pending_delivery_count")) {
				callApiResults(L, api, "resident_inventory_pending_delivery_count",
						{village, resident}, 1);
				pending_zero = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0.0;
				lua_pop(L, 1);
			}
		}
		const bool empty_delivery =
				fieldEqualsString(L, job, "kind", "deliver") &&
				truthyField(L, job, "inventory_delivery") &&
				!tableTruthyKey(L, active, job_id) &&
				!truthyField(L, job, "source_job_id") &&
				!truthyField(L, job, "perimeter_retirement_receipt") &&
				!required_by_another && (!resident_truthy || pending_zero);
		if (empty_delivery) {
			lua_getglobal(L, "table");
			const int lib = absoluteIndex(L, -1);
			lua_getfield(L, lib, "remove");
			lua_pushvalue(L, jobs);
			lua_pushnumber(L, static_cast<double>(index));
			lua_call(L, 2, 1);
			const int removed = absoluteIndex(L, -1);
			lua_createtable(L, 0, 2);
			const int entry = absoluteIndex(L, -1);
			setNumberField(L, entry, "index", static_cast<double>(index));
			lua_pushvalue(L, lua_toboolean(L, removed) ? removed : job);
			lua_setfield(L, entry, "job");
			rawArrayAppend(L, retired, entry);
		}
		lua_settop(L, loop_top);
	}

	// Second pass: recover assignments on remaining jobs.
	const std::size_t job_count = lua_objlen(L, jobs);
	for (std::size_t index = 1; index <= job_count; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		const int job = absoluteIndex(L, -1);
		const std::string kind = stringField(L, job, "kind");
		lua_getfield(L, job, "id");
		const int job_id = absoluteIndex(L, -1);
		const bool active_load = tableTruthyKey(L, active, job_id);

		lua_getfield(L, job, "resident");
		const int resident_id = absoluteIndex(L, -1);
		int resident = 0;
		const bool resident_truthy = [&]() {
			if (!lua_toboolean(L, resident_id))
				return false;
			lua_pushvalue(L, resident_id);
			lua_gettable(L, residents);
			resident = absoluteIndex(L, -1);
			return lua_toboolean(L, resident) != 0 && lua_istable(L, resident);
		}();
		if (!resident_truthy) {
			// Leave nil/false slot pinned; resident index may point to falsy value.
			if (!resident) {
				lua_pushnil(L);
				resident = absoluteIndex(L, -1);
			}
		}
		const bool resident_transfer =
				resident_truthy && truthyField(L, resident, "transfer");
		bool carried_empty = true;
		int carried_index = 0;
		if (resident_truthy) {
			carried_index = pushCarriedOrEmpty(L, resident);
			carried_empty = valueIsEmptyString(L, carried_index);
		}
		const bool busy_resident =
				lua_toboolean(L, resident_id) && busyContains(resident_id);
		const bool prepared_harvest =
				kind == "gather" &&
				fieldEqualsString(L, job, "harvest_phase", "prepared") &&
				lua_toboolean(L, resident_id) && !active_load && !busy_resident &&
				(!resident_truthy || (!resident_transfer && carried_empty));
		int harvest_node = 0;
		if (prepared_harvest && truthyField(L, job, "work_pos")) {
			lua_getfield(L, job, "work_pos");
			const int work_pos = absoluteIndex(L, -1);
			if (apiCallTruthy(L, api, "is_safe_node_position", {work_pos})) {
				callCoreResults(L, "get_node_or_nil", {work_pos}, 1);
				if (lua_toboolean(L, -1) && lua_istable(L, -1))
					harvest_node = absoluteIndex(L, -1);
				else
					lua_pop(L, 1);
			}
		}
		bool unchanged_harvest = false;
		if (harvest_node && truthyField(L, job, "expected")) {
			lua_getfield(L, job, "expected");
			const int expected = absoluteIndex(L, -1);
			if (lua_istable(L, expected)) {
				lua_getfield(L, harvest_node, "name");
				lua_getfield(L, expected, "name");
				const bool names_equal = luaValuesEqual(L, -1, -2);
				lua_pop(L, 2);
				unchanged_harvest =
						names_equal && numberOrZeroField(L, harvest_node, "param2") ==
											   numberOrZeroField(L, expected, "param2");
			}
		}
		bool prepared_cargo_mismatch = false;
		if (resident_truthy && !resident_transfer && kind == "build" &&
				truthyField(L, job, "build_item") &&
				fieldEqualsString(L, job, "build_phase", "prepared")) {
			prepared_cargo_mismatch =
					!fieldEqualsValue(L, job, "build_item", carried_index);
		}
		auto appendChanged = [&](int entry) { rawArrayAppend(L, changed, entry); };
		auto copyTarget = [&](int target) {
			if (lua_toboolean(L, target)) {
				callApiResults(L, api, "_copy", {target}, 1);
				lua_setfield(L, job, "target");
			}
		};
		auto fieldTo = [&](int source, const char *name, int dest,
							   const char *dest_name) {
			lua_getfield(L, source, name);
			lua_setfield(L, dest, dest_name);
		};
		if (prepared_harvest && unchanged_harvest) {
			lua_createtable(L, 0, 4);
			const int entry = absoluteIndex(L, -1);
			lua_pushvalue(L, job);
			lua_setfield(L, entry, "job");
			lua_pushvalue(L, resident_id);
			lua_setfield(L, entry, "resident");
			fieldTo(job, "harvest_phase", entry, "harvest_phase");
			fieldTo(job, "harvest_resident", entry, "harvest_resident");
			appendChanged(entry);
			lua_pushnil(L);
			lua_setfield(L, job, "harvest_phase");
			lua_pushnil(L);
			lua_setfield(L, job, "harvest_resident");
			lua_pushnil(L);
			lua_setfield(L, job, "resident");
		} else if (lua_toboolean(L, resident_id) && !active_load && !busy_resident) {
			if (prepared_cargo_mismatch) {
				const int target = pushStockTargetPosition(L, api, village, job);
				lua_createtable(L, 0, 7);
				const int entry = absoluteIndex(L, -1);
				lua_pushvalue(L, job);
				lua_setfield(L, entry, "job");
				lua_pushvalue(L, resident_id);
				lua_setfield(L, entry, "resident");
				fieldTo(job, "build_item", entry, "build_item");
				fieldTo(job, "build_phase", entry, "build_phase");
				fieldTo(job, "before", entry, "before");
				fieldTo(job, "target", entry, "target");
				setBoolField(L, entry, "can_resume", false);
				appendChanged(entry);
				lua_pushnil(L);
				lua_setfield(L, job, "build_item");
				lua_pushnil(L);
				lua_setfield(L, job, "build_phase");
				lua_pushnil(L);
				lua_setfield(L, job, "before");
				copyTarget(target);
				lua_pushnil(L);
				lua_setfield(L, job, "resident");
			} else {
				const bool orphaned_build =
						!resident_truthy && kind == "build" &&
						truthyField(L, job, "build_item") &&
						!fieldEqualsString(L, job, "build_phase", "prepared") &&
						!fieldEqualsString(L, job, "build_phase", "placed");
				const bool orphaned_unstarted = !resident_truthy && restartable(L, job);
				if (orphaned_build || orphaned_unstarted) {
					const int target = pushStockTargetPosition(L, api, village, job);
					if (orphaned_build) {
						lua_createtable(L, 0, 7);
						const int entry = absoluteIndex(L, -1);
						lua_pushvalue(L, job);
						lua_setfield(L, entry, "job");
						lua_pushvalue(L, resident_id);
						lua_setfield(L, entry, "resident");
						fieldTo(job, "build_item", entry, "build_item");
						fieldTo(job, "build_phase", entry, "build_phase");
						fieldTo(job, "before", entry, "before");
						fieldTo(job, "target", entry, "target");
						setBoolField(L, entry, "can_resume", false);
						appendChanged(entry);
						lua_pushnil(L);
						lua_setfield(L, job, "build_item");
						lua_pushnil(L);
						lua_setfield(L, job, "build_phase");
						lua_pushnil(L);
						lua_setfield(L, job, "before");
						copyTarget(target);
					} else {
						lua_createtable(L, 0, 2);
						const int entry = absoluteIndex(L, -1);
						lua_pushvalue(L, job);
						lua_setfield(L, entry, "job");
						lua_pushvalue(L, resident_id);
						lua_setfield(L, entry, "resident");
						appendChanged(entry);
					}
					lua_pushnil(L);
					lua_setfield(L, job, "resident");
				} else if (!resident_truthy && kind == "gather" &&
						   fieldEqualsString(L, job, "harvest_phase", "prepared") &&
						   harvest_node &&
						   !stringFieldEquals(L, harvest_node, "name", "ignore") &&
						   !unchanged_harvest) {
					lua_createtable(L, 0, 3);
					const int entry = absoluteIndex(L, -1);
					lua_pushvalue(L, job);
					lua_setfield(L, entry, "job");
					setStringField(L, entry, "death_recovery", "spent_harvest_discarded");
					lua_pushvalue(
							L, buildSnapshot(L, job,
									   {"resident", "harvest_phase", "harvest_resident",
											   "source_guid", "dispersed"}));
					lua_setfield(L, entry, "fields");
					appendChanged(entry);
					lua_pushnil(L);
					lua_setfield(L, job, "resident");
					lua_pushnil(L);
					lua_setfield(L, job, "harvest_phase");
					lua_pushnil(L);
					lua_setfield(L, job, "harvest_resident");
					lua_pushnil(L);
					lua_setfield(L, job, "source_guid");
					setBoolField(L, job, "dispersed", true);
				} else if (!resident_truthy && kind == "build" &&
						   truthyField(L, job, "build_item") &&
						   (fieldEqualsString(L, job, "build_phase", "prepared") ||
								   fieldEqualsString(L, job, "build_phase", "placed")) &&
						   truthyField(L, job, "work_pos") && [&]() {
							   lua_getfield(L, job, "work_pos");
							   const int work_pos = absoluteIndex(L, -1);
							   return apiCallTruthy(
									   L, api, "is_safe_node_position", {work_pos});
						   }()) {
					lua_getfield(L, job, "work_pos");
					const int work_pos = absoluteIndex(L, -1);
					callCoreResults(L, "get_node_or_nil", {work_pos}, 1);
					const int node = absoluteIndex(L, -1);
					if (lua_toboolean(L, node) && lua_istable(L, node) &&
							!stringFieldEquals(L, node, "name", "ignore")) {
						const bool placed =
								buildCellMatchesPlaced(L, api, job, node, work_pos);
						lua_createtable(L, 0, 3);
						const int entry = absoluteIndex(L, -1);
						lua_pushvalue(L, job);
						lua_setfield(L, entry, "job");
						setStringField(L, entry, "death_recovery",
								placed ? "placed_node_committed" : "material_refetched");
						lua_pushvalue(L, buildSnapshot(L, job,
												 {"resident", "build_item", "build_phase",
														 "before", "target"}));
						lua_setfield(L, entry, "fields");
						appendChanged(entry);
						lua_pushnil(L);
						lua_setfield(L, job, "resident");
						lua_pushnil(L);
						lua_setfield(L, job, "build_item");
						lua_pushnil(L);
						lua_setfield(L, job, "before");
						if (placed) {
							setStringField(L, job, "build_phase", "placed");
						} else {
							lua_pushnil(L);
							lua_setfield(L, job, "build_phase");
							const int target =
									pushStockTargetPosition(L, api, village, job);
							copyTarget(target);
						}
					}
				} else if (resident_truthy && !resident_transfer) {
					const bool planting_job = kind == "replant" ||
											  kind == "plant_wheat" ||
											  kind == "plant_crop";
					int planting_seed = 0;
					if (kind == "replant" && truthyField(L, job, "sapling")) {
						lua_getfield(L, job, "sapling");
						planting_seed = absoluteIndex(L, -1);
					} else if (kind == "plant_crop" && truthyField(L, job, "seed_name")) {
						lua_getfield(L, job, "seed_name");
						planting_seed = absoluteIndex(L, -1);
					} else {
						lua_pushliteral(L, "farming:seed_wheat");
						planting_seed = absoluteIndex(L, -1);
					}
					const bool stale_planting =
							planting_job &&
							!fieldEqualsString(L, job, "plant_phase", "committed") &&
							truthyField(L, job, "seed_before") && carried_empty;
					bool planted = false;
					if (stale_planting && truthyField(L, job, "work_pos") &&
							lua_toboolean(L, planting_seed)) {
						const std::string seed_text = stringValue(L, planting_seed);
						std::string seed_mod, plant_name;
						const bool has_seed =
								parseSeedName(seed_text, &seed_mod, &plant_name);
						lua_getfield(L, job, "work_pos");
						const int work_pos = absoluteIndex(L, -1);
						double wx = 0, wy = 0, wz = 0;
						readPosition(L, work_pos, &wx, &wy, &wz);
						pushPosition(L, wx, wy + (has_seed ? 1.0 : 0.0), wz);
						const int crop = absoluteIndex(L, -1);
						callCoreResults(L, "get_node_or_nil", {crop}, 1);
						const int node = absoluteIndex(L, -1);
						if (lua_toboolean(L, node) && lua_istable(L, node)) {
							lua_getfield(L, node, "name");
							const int node_name = absoluteIndex(L, -1);
							if (luaValuesEqual(L, node_name, planting_seed)) {
								planted = true;
							} else if (has_seed) {
								planted =
										checkPlantedStage(L, seed_mod, plant_name, node);
							}
						}
					}
					int stale_state = 0;
					if (stale_planting) {
						lua_createtable(L, 0, 6);
						stale_state = absoluteIndex(L, -1);
						fieldTo(job, "resident", stale_state, "resident");
						fieldTo(job, "seed_before", stale_state, "seed_before");
						fieldTo(job, "plant_phase", stale_state, "plant_phase");
						fieldTo(job, "sapling_reservation", stale_state,
								"sapling_reservation");
						fieldTo(job, "target", stale_state, "target");
						fieldTo(job, "field_target", stale_state, "field_target");
					}
					bool prepared_placed = false;
					if (kind == "build" &&
							fieldEqualsString(L, job, "build_phase", "prepared") &&
							truthyField(L, job, "work_pos")) {
						lua_getfield(L, job, "work_pos");
						const int work_pos = absoluteIndex(L, -1);
						if (apiCallTruthy(L, api, "is_safe_node_position", {work_pos})) {
							callCoreResults(L, "get_node_or_nil", {work_pos}, 1);
							const int node = absoluteIndex(L, -1);
							if (lua_toboolean(L, node) && lua_istable(L, node))
								prepared_placed = buildCellMatchesPlaced(
										L, api, job, node, work_pos);
						}
					}
					const bool stale_prepared =
							kind == "build" && truthyField(L, job, "build_item") &&
							fieldEqualsString(L, job, "build_phase", "prepared") &&
							!fieldEqualsValue(L, job, "build_item", carried_index) &&
							!prepared_placed;
					const bool stale_build =
							kind == "build" && truthyField(L, job, "build_item") &&
							!fieldEqualsString(L, job, "build_phase", "prepared") &&
							!fieldEqualsString(L, job, "build_phase", "placed") &&
							(carried_empty || !fieldEqualsValue(L, job, "build_item",
													  carried_index));
					if (stale_planting && planted) {
						lua_createtable(L, 0, 3);
						const int entry = absoluteIndex(L, -1);
						lua_pushvalue(L, job);
						lua_setfield(L, entry, "job");
						lua_pushvalue(L, stale_state);
						lua_setfield(L, entry, "stale_planting");
						setBoolField(L, entry, "planting_committed", true);
						appendChanged(entry);
						setStringField(L, job, "plant_phase", "committed");
						if (kind == "replant") {
							lua_pushnil(L);
							lua_setfield(L, job, "resident");
						}
					} else if (stale_planting) {
						const int target = pushStockTargetPosition(L, api, village, job);
						lua_createtable(L, 0, 2);
						const int entry = absoluteIndex(L, -1);
						lua_pushvalue(L, job);
						lua_setfield(L, entry, "job");
						lua_pushvalue(L, stale_state);
						lua_setfield(L, entry, "stale_planting");
						appendChanged(entry);
						lua_pushnil(L);
						lua_setfield(L, job, "resident");
						lua_pushnil(L);
						lua_setfield(L, job, "seed_before");
						lua_pushnil(L);
						lua_setfield(L, job, "plant_phase");
						lua_pushnil(L);
						lua_setfield(L, job, "sapling_reservation");
						copyTarget(target);
					} else if (stale_prepared) {
						const int target = pushStockTargetPosition(L, api, village, job);
						lua_createtable(L, 0, 8);
						const int entry = absoluteIndex(L, -1);
						lua_pushvalue(L, job);
						lua_setfield(L, entry, "job");
						lua_pushvalue(L, resident_id);
						lua_setfield(L, entry, "resident");
						fieldTo(job, "build_item", entry, "build_item");
						fieldTo(job, "build_phase", entry, "build_phase");
						fieldTo(job, "before", entry, "before");
						fieldTo(job, "target", entry, "target");
						setBoolField(L, entry, "can_resume", false);
						appendChanged(entry);
						lua_pushnil(L);
						lua_setfield(L, job, "resident");
						lua_pushnil(L);
						lua_setfield(L, job, "build_item");
						lua_pushnil(L);
						lua_setfield(L, job, "build_phase");
						lua_pushnil(L);
						lua_setfield(L, job, "before");
						copyTarget(target);
					} else if (stale_build) {
						bool can_resume = false;
						std::string held_text;
						if (pushLuaItemStack(L, carried_index)) {
							const int stack = absoluteIndex(L, -1);
							const bool empty = luaItemStackIsEmpty(L, stack);
							const std::string name = luaItemStackName(L, stack);
							lua_pushlstring(L, name.data(), name.size());
							const int name_index = absoluteIndex(L, -1);
							const bool item_matches =
									fieldEqualsValue(L, job, "item", name_index);
							lua_pop(L, 1);
							can_resume = !empty && item_matches &&
										 luaItemStackCount(L, stack) == 1.0;
							if (can_resume)
								held_text = itemStackToText(L, stack);
						}
						const int target = pushStockTargetPosition(L, api, village, job);
						lua_createtable(L, 0, 8);
						const int entry = absoluteIndex(L, -1);
						lua_pushvalue(L, job);
						lua_setfield(L, entry, "job");
						lua_pushvalue(L, resident_id);
						lua_setfield(L, entry, "resident");
						fieldTo(job, "build_item", entry, "build_item");
						fieldTo(job, "build_phase", entry, "build_phase");
						fieldTo(job, "before", entry, "before");
						fieldTo(job, "target", entry, "target");
						setBoolField(L, entry, "can_resume", can_resume);
						appendChanged(entry);
						if (can_resume) {
							lua_pushvalue(L, resident_id);
							lua_setfield(L, job, "resident");
							lua_pushlstring(L, held_text.data(), held_text.size());
							lua_setfield(L, job, "build_item");
						} else {
							lua_pushnil(L);
							lua_setfield(L, job, "resident");
							lua_pushnil(L);
							lua_setfield(L, job, "build_item");
						}
						lua_pushnil(L);
						lua_setfield(L, job, "build_phase");
						lua_pushnil(L);
						lua_setfield(L, job, "before");
						if (!can_resume)
							copyTarget(target);
					} else if (carried_empty && restartable(L, job) &&
							   !(kind == "gather" &&
									   fieldEqualsString(L, job, "managed_adapter",
											   "stuck_path_cut"))) {
						lua_createtable(L, 0, 2);
						const int entry = absoluteIndex(L, -1);
						lua_pushvalue(L, job);
						lua_setfield(L, entry, "job");
						lua_pushvalue(L, resident_id);
						lua_setfield(L, entry, "resident");
						appendChanged(entry);
						lua_pushnil(L);
						lua_setfield(L, job, "resident");
					}
				}
			}
		}
		lua_settop(L, loop_top);
	}

	const std::size_t changed_count = lua_objlen(L, changed);
	const std::size_t retired_count = lua_objlen(L, retired);
	if (changed_count == 0 && retired_count == 0) {
		lua_pushboolean(L, 1);
		lua_pushboolean(L, 0);
		return 2;
	}
	callApiResults(L, api, "_save", {village}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (saved) {
		const std::string village_text = fieldText(L, village, "id");
		for (std::size_t index = 1; index <= retired_count; ++index) {
			lua_rawgeti(L, retired, static_cast<lua_Integer>(index));
			const int entry = absoluteIndex(L, -1);
			lua_getfield(L, entry, "job");
			const int job = absoluteIndex(L, -1);
			const std::string message =
					"[fm_villagers] event=stale_inventory_delivery_retired village=" +
					village_text + " job=" + fieldText(L, job, "id") +
					" resident=" + fieldText(L, job, "resident") +
					" reason=no_pending_inventory";
			logAction(L, message);
			lua_pop(L, 2);
		}
		for (std::size_t index = 1; index <= changed_count; ++index) {
			lua_rawgeti(L, changed, static_cast<lua_Integer>(index));
			const int entry = absoluteIndex(L, -1);
			lua_getfield(L, entry, "job");
			const int job = absoluteIndex(L, -1);
			const std::string job_id_text = fieldText(L, job, "id");
			if (truthyField(L, entry, "harvest_phase")) {
				logAction(L,
						"[freeminer_villagers] recovered stale harvest intent village=" +
								village_text + " job=" + job_id_text +
								" result=reset_before_dig");
			}
			if (truthyField(L, entry, "stale_planting")) {
				lua_getfield(L, entry, "stale_planting");
				const int stale = absoluteIndex(L, -1);
				const bool committed = truthyField(L, entry, "planting_committed");
				logAction(L, "[freeminer_villagers] recovered stale planting village=" +
									 village_text + " job=" + job_id_text +
									 " kind=" + fieldText(L, job, "kind") +
									 " resident=" + fieldText(L, stale, "resident") +
									 " result=" + (committed ? "committed" : "requeued"));
				lua_pop(L, 1);
			}
			if (tableFieldNotNil(L, entry, "can_resume")) {
				logAction(L,
						"[freeminer_villagers] recovered stale build assignment village=" +
								village_text + " job=" + job_id_text +
								" resident=" + fieldText(L, entry, "resident"));
			}
			if (truthyField(L, entry, "death_recovery")) {
				logAction(L,
						"[freeminer_villagers] event=dead_worker_job_recovered village=" +
								village_text + " job=" + job_id_text +
								" kind=" + fieldText(L, job, "kind") +
								" result=" + fieldText(L, entry, "death_recovery"));
			}
			lua_pop(L, 2);
		}
		lua_pushboolean(L, 1);
		lua_pushboolean(L, 1);
		return 2;
	}
	// Rollback.
	for (std::size_t index = retired_count; index >= 1; --index) {
		lua_rawgeti(L, retired, static_cast<lua_Integer>(index));
		const int entry = absoluteIndex(L, -1);
		lua_getfield(L, entry, "index");
		const int insert_index = absoluteIndex(L, -1);
		lua_getfield(L, entry, "job");
		const int job = absoluteIndex(L, -1);
		lua_getglobal(L, "table");
		const int lib = absoluteIndex(L, -1);
		lua_getfield(L, lib, "insert");
		lua_pushvalue(L, jobs);
		lua_pushvalue(L, insert_index);
		lua_pushvalue(L, job);
		lua_call(L, 3, 0);
		lua_pop(L, 4);
	}
	for (std::size_t index = 1; index <= changed_count; ++index) {
		lua_rawgeti(L, changed, static_cast<lua_Integer>(index));
		const int entry = absoluteIndex(L, -1);
		lua_getfield(L, entry, "job");
		const int job = absoluteIndex(L, -1);
		lua_getfield(L, entry, "resident");
		lua_setfield(L, job, "resident");
		lua_getfield(L, entry, "fields");
		if (lua_istable(L, -1)) {
			const int fields = absoluteIndex(L, -1);
			for (std::size_t f = 1, fc = lua_objlen(L, fields); f <= fc; ++f) {
				lua_rawgeti(L, fields, static_cast<lua_Integer>(f));
				const int field = absoluteIndex(L, -1);
				lua_getfield(L, field, "key");
				lua_getfield(L, field, "value");
				lua_settable(L, job);
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1); // fields
		if (tableFieldNotNil(L, entry, "can_resume")) {
			const char *names[4] = {"build_item", "build_phase", "before", "target"};
			for (const char *name : names) {
				lua_getfield(L, entry, name);
				lua_setfield(L, job, name);
			}
		}
		lua_getfield(L, entry, "stale_planting");
		if (lua_istable(L, -1)) {
			const int stale = absoluteIndex(L, -1);
			lua_pushnil(L);
			while (lua_next(L, stale) != 0) {
				const int value_top = lua_gettop(L);
				lua_pushvalue(L, value_top - 1);
				lua_pushvalue(L, value_top);
				lua_settable(L, job);
				lua_settop(L, value_top - 1);
			}
		}
		lua_pop(L, 1); // stale_planting
		if (truthyField(L, entry, "harvest_phase")) {
			lua_getfield(L, entry, "harvest_phase");
			lua_setfield(L, job, "harvest_phase");
			lua_getfield(L, entry, "harvest_resident");
			lua_setfield(L, job, "harvest_resident");
			lua_getfield(L, entry, "resident");
			lua_setfield(L, job, "resident");
		}
		lua_pop(L, 2);
	}
	lua_pushnil(L);
	lua_pushliteral(L, "could not save recovered job assignments");
	return 2;
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn)
{
	lua_pushvalue(L, api);
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_job_recovery_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	setClosureField(L, api, "recover_unleased_job_assignments", recoverAssignments);
	return 0;
}
