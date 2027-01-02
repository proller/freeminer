// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace FmVillageLua;

bool isProtected(lua_State *L, int pos, int actor);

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

std::string valueText(lua_State *L, int index)
{
	return luaValueString(L, index);
}

std::string fieldText(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	std::string text = luaValueString(L, -1);
	lua_pop(L, 1);
	return text;
}

bool fieldEqualsString(lua_State *L, int table, const char *name, const char *expected)
{
	lua_getfield(L, table, name);
	lua_pushstring(L, expected);
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
}

double numberOrZero(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	double value = 0;
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return value;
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

int pushFalseMessage(lua_State *L, const std::string &message)
{
	lua_pushboolean(L, 0);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int pushTrueMessage(lua_State *L, const std::string &message)
{
	lua_pushboolean(L, 1);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

std::pair<double, double> offsetXZ(double offset, double rotation)
{
	if (rotation == 90)
		return {0, offset};
	if (rotation == 180)
		return {-offset, 0};
	if (rotation == 270)
		return {0, -offset};
	return {offset, 0};
}

std::string positionKey(lua_State *L, int pos)
{
	lua_getfield(L, pos, "x");
	std::string x = valueText(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, pos, "y");
	std::string y = valueText(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, pos, "z");
	std::string z = valueText(L, -1);
	lua_pop(L, 1);
	return x + ":" + y + ":" + z;
}

bool pushCellPositions(lua_State *L, int api, int segment, int *out_index)
{
	if (!hasApiFunction(L, api, "_project_template"))
		return false;
	lua_createtable(L, 0, 2);
	const int template_arg = absoluteIndex(L, -1);
	lua_getfield(L, segment, "template");
	lua_setfield(L, template_arg, "template");
	lua_getfield(L, segment, "template_definition");
	lua_setfield(L, template_arg, "template_definition");
	callApiResults(L, api, "_project_template", {template_arg}, 1);
	const int templ = absoluteIndex(L, -1);
	if (!lua_toboolean(L, templ) || !lua_istable(L, templ))
		return false;
	lua_getfield(L, templ, "steps");
	const int steps = absoluteIndex(L, -1);
	if (!lua_istable(L, steps))
		return false;
	lua_getfield(L, segment, "rotation");
	const double rotation = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, segment, "origin");
	const int origin = absoluteIndex(L, -1);
	double ox = 0, oy = 0, oz = 0;
	readPosition(L, origin, &ox, &oy, &oz);
	lua_createtable(L, 0, 0);
	const int positions = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, steps); index <= count; ++index) {
		const int loop_top = lua_gettop(L);
		lua_rawgeti(L, steps, static_cast<lua_Integer>(index));
		const int step = absoluteIndex(L, -1);
		const auto offset = offsetXZ(static_cast<double>(index - 1), rotation);
		lua_getfield(L, step, "pos");
		const int step_pos = absoluteIndex(L, -1);
		double sx = 0, sy = 0, sz = 0;
		readPosition(L, step_pos, &sx, &sy, &sz);
		lua_createtable(L, 0, 2);
		const int cell = absoluteIndex(L, -1);
		pushPosition(L, ox + offset.first, oy + sy, oz + offset.second);
		lua_setfield(L, cell, "pos");
		lua_createtable(L, 0, 2);
		const int expected = absoluteIndex(L, -1);
		lua_getfield(L, step, "item");
		lua_setfield(L, expected, "name");
		setNumberField(L, expected, "param2", 0);
		lua_setfield(L, cell, "expected");
		rawArrayAppend(L, positions, cell);
		lua_settop(L, loop_top);
	}
	*out_index = positions;
	return true;
}

bool segmentsIntact(lua_State *L, int api, int village, int loop, bool allow_gate,
		std::string *reason)
{
	lua_getfield(L, loop, "area");
	const int loop_area = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, loop_area}, 1);
	const int area = absoluteIndex(L, -1);
	const bool area_ok = lua_toboolean(L, area) && lua_istable(L, area) &&
						 stringFieldEquals(L, area, "kind", "perimeter") &&
						 fieldEqualsField(L, area, "actor", loop, "actor");
	if (!area_ok) {
		*reason = "perimeter area missing or changed owner";
		return false;
	}
	if (!hasApiFunction(L, api, "_perimeter_segment_cells_intact")) {
		*reason = "loop has a missing, unsafe, unloaded, or open-gate cell";
		return false;
	}
	lua_getfield(L, loop, "actor");
	const int actor = absoluteIndex(L, -1);
	lua_getfield(L, loop, "segments");
	if (lua_istable(L, -1)) {
		const int segments = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, segments); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, segments, static_cast<lua_Integer>(index));
			const int segment = absoluteIndex(L, -1);
			if (allow_gate) {
				lua_getfield(L, loop, "auto_gate");
				const int gate = absoluteIndex(L, -1);
				callApiResults(L, api, "_perimeter_segment_cells_intact",
						{village, area, actor, segment, gate}, 1);
			} else {
				lua_pushnil(L);
				const int nil_index = absoluteIndex(L, -1);
				callApiResults(L, api, "_perimeter_segment_cells_intact",
						{village, area, actor, segment, nil_index}, 1);
			}
			const bool ok = lua_toboolean(L, -1) != 0;
			lua_settop(L, loop_top);
			if (!ok) {
				*reason = "loop has a missing, unsafe, unloaded, or open-gate cell";
				return false;
			}
		}
	}
	return true;
}

bool replacementReadyForSwitch(
		lua_State *L, int api, int village, int loop, std::string *reason)
{
	if (!segmentsIntact(L, api, village, loop, true, reason))
		return false;
	double light_target = 0;
	if (hasApiFunction(L, api, "get_village_night_light_target")) {
		callApiResults(L, api, "get_village_night_light_target", {}, 1);
		if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
			light_target = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	const bool check_lights = light_target > 0;
	if (check_lights) {
		bool time_number = false;
		double timeofday = 0;
		if (hasCoreFunction(L, "get_timeofday")) {
			callCoreResults(L, "get_timeofday", {}, 1);
			time_number = lua_type(L, -1) == LUA_TNUMBER;
			if (time_number)
				timeofday = lua_tonumber(L, -1);
			lua_pop(L, 1);
		}
		if (!time_number || (timeofday >= 0.2 && timeofday <= 0.8)) {
			*reason = "run the handoff inspection at night to verify perimeter lighting";
			return false;
		}
	}
	lua_getfield(L, loop, "segments");
	if (lua_istable(L, -1)) {
		const int segments = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, segments); index <= count;
				++index) {
			lua_rawgeti(L, segments, static_cast<lua_Integer>(index));
			const int segment = absoluteIndex(L, -1);
			int cells = 0;
			if (!pushCellPositions(L, api, segment, &cells)) {
				*reason = "replacement template is unavailable";
				return false;
			}
			for (std::size_t c = 1, cc = lua_objlen(L, cells); c <= cc; ++c) {
				const int loop_top = lua_gettop(L);
				lua_rawgeti(L, cells, static_cast<lua_Integer>(c));
				const int cell = absoluteIndex(L, -1);
				lua_getfield(L, cell, "expected");
				const int expected = absoluteIndex(L, -1);
				lua_getfield(L, expected, "name");
				const int expected_name = absoluteIndex(L, -1);
				lua_getglobal(L, "core");
				const int core = absoluteIndex(L, -1);
				lua_getfield(L, core, "registered_nodes");
				const int nodes = absoluteIndex(L, -1);
				lua_pushvalue(L, expected_name);
				lua_gettable(L, nodes);
				const int definition = absoluteIndex(L, -1);
				if (!lua_toboolean(L, definition) || !lua_istable(L, definition)) {
					*reason = "replacement node definition is unavailable";
					return false;
				}
				lua_getfield(L, definition, "_gate");
				if (lua_type(L, -1) == LUA_TSTRING) {
					const int open_name = absoluteIndex(L, -1);
					lua_pushvalue(L, open_name);
					lua_gettable(L, nodes);
					const int open_def = absoluteIndex(L, -1);
					const bool pair_ok =
							lua_toboolean(L, open_def) && lua_istable(L, open_def) &&
							fieldEqualsValue(L, open_def, "_gate", expected_name);
					if (!pair_ok) {
						*reason = "replacement gate has no operable closed/open pair";
						return false;
					}
				}
				if (check_lights) {
					lua_getfield(L, cell, "pos");
					const int pos = absoluteIndex(L, -1);
					double px = 0, py = 0, pz = 0;
					readPosition(L, pos, &px, &py, &pz);
					pushPosition(L, px, py + 1.0, pz);
					const int light_pos = absoluteIndex(L, -1);
					const bool safe =
							apiCallTruthy(L, api, "is_safe_node_position", {light_pos});
					bool available = false;
					if (safe) {
						callCoreResults(L, "get_node_or_nil", {light_pos}, 1);
						available = lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
					}
					if (!safe || !available) {
						*reason = "replacement light sample is unloaded or unavailable";
						return false;
					}
					bool light_number = false;
					double light = 0;
					if (hasCoreFunction(L, "get_node_light")) {
						lua_pushnumber(L, 0);
						const int timeofday_index = absoluteIndex(L, -1);
						callCoreResults(
								L, "get_node_light", {light_pos, timeofday_index}, 1);
						light_number = lua_type(L, -1) == LUA_TNUMBER;
						if (light_number)
							light = lua_tonumber(L, -1);
						lua_pop(L, 1);
					}
					if (!light_number || light < light_target) {
						*reason = "replacement perimeter light is below target " +
								  numberText(light_target);
						return false;
					}
				}
				lua_settop(L, loop_top);
			}
		}
	}
	return true;
}

bool inventoriesReady(lua_State *L, int village, std::string *reason)
{
	lua_getfield(L, village, "residents");
	if (lua_istable(L, -1)) {
		const int residents = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			const int value_top = lua_gettop(L);
			const int resident = absoluteIndex(L, value_top);
			bool bad = false;
			if (lua_istable(L, resident)) {
				bad = truthyField(L, resident, "transfer");
				if (!bad) {
					lua_getfield(L, resident, "carried");
					bad = !lua_isnil(L, -1) &&
						  !(lua_type(L, -1) == LUA_TBOOLEAN && !lua_toboolean(L, -1)) &&
						  !(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
					lua_pop(L, 1);
				}
			}
			lua_settop(L, value_top - 1);
			if (bad) {
				*reason = "residents must finish carrying and transfer work first";
				return false;
			}
		}
	}
	return true;
}

bool taggedJobExists(lua_State *L, int village, const std::string &loop_id, int index)
{
	lua_getfield(L, village, "jobs");
	if (!lua_istable(L, -1))
		return false;
	const int jobs = absoluteIndex(L, -1);
	for (std::size_t i = 1, count = lua_objlen(L, jobs); i <= count; ++i) {
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(i));
		const int job = absoluteIndex(L, -1);
		bool match = false;
		if (lua_istable(L, job)) {
			lua_getfield(L, job, "perimeter_retire_loop");
			match = lua_toboolean(L, -1) && valueText(L, -1) == loop_id;
			lua_pop(L, 1);
			if (match)
				match = fieldEqualsValue(L, job, "perimeter_retire_index", index);
		}
		lua_pop(L, 1);
		if (match)
			return true;
	}
	return false;
}

int setRetirementError(
		lua_State *L, int api, int village, int retirement, const std::string &message)
{
	setStringField(L, retirement, "error", message);
	callApiResults(L, api, "_save", {village}, 1);
	return pushFalseMessage(L, message);
}

int beginRollback(lua_State *L, int api, int village, int loop_id, int loop,
		int retirement, const std::string &reason)
{
	lua_getfield(L, retirement, "phase");
	const int previous_phase = absoluteIndex(L, -1);
	lua_getfield(L, retirement, "error");
	const int previous_error = absoluteIndex(L, -1);
	lua_getfield(L, village, "active_perimeter_loop");
	const int previous_active = absoluteIndex(L, -1);
	lua_getfield(L, village, "perimeter_expansion_blocked");
	const int previous_blocked = absoluteIndex(L, -1);
	lua_getfield(L, loop, "complete");
	const int previous_complete = absoluteIndex(L, -1);
	lua_getfield(L, loop, "next_segment");
	const int previous_segment = absoluteIndex(L, -1);
	lua_getfield(L, loop, "child_project");
	const int previous_child = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int previous_suspension = absoluteIndex(L, -1);
	setStringField(L, retirement, "phase", "rollback");
	setStringField(L, retirement, "error", reason);
	const std::string loop_id_text = valueText(L, loop_id);
	setStringField(L, village, "active_perimeter_loop", loop_id_text);
	setBoolField(L, village, "perimeter_expansion_blocked", true);
	setBoolField(L, loop, "complete", false);
	setNumberField(L, loop, "next_segment", 1);
	lua_pushnil(L);
	lua_setfield(L, loop, "child_project");

	lua_getfield(L, village, "projects");
	if (lua_istable(L, -1)) {
		const int projects = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, value_top);
			const int project_id = absoluteIndex(L, value_top - 1);
			lua_pushlstring(L, loop_id_text.data(), loop_id_text.size());
			const int loop_id_index = absoluteIndex(L, -1);
			bool matches =
					lua_istable(L, project) &&
					fieldEqualsValue(L, project, "perimeter_loop_id", loop_id_index);
			if (matches) {
				lua_getfield(L, retirement, "retired_segments");
				if (lua_istable(L, -1)) {
					lua_getfield(L, project, "perimeter_segment");
					lua_gettable(L, -2);
					matches = lua_toboolean(L, -1) != 0;
				} else {
					matches = false;
				}
			}
			if (matches) {
				lua_pushvalue(L, project_id);
				lua_getfield(L, project, "repair_suspended");
				lua_settable(L, previous_suspension);
				lua_getfield(L, retirement, "suspended_previous");
				if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
					lua_pushvalue(L, project_id);
					lua_gettable(L, -2);
					if (lua_toboolean(L, -1)) {
						lua_setfield(L, project, "repair_suspended");
					} else {
						lua_pop(L, 1);
						lua_pushnil(L);
						lua_setfield(L, project, "repair_suspended");
					}
				} else {
					lua_pop(L, 1);
					lua_pushnil(L);
					lua_setfield(L, project, "repair_suspended");
				}
			}
			lua_settop(L, value_top - 1);
		}
	}
	callApiResults(L, api, "_save", {village}, 1);
	if (lua_toboolean(L, -1)) {
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, previous_phase);
	lua_setfield(L, retirement, "phase");
	lua_pushvalue(L, previous_error);
	lua_setfield(L, retirement, "error");
	lua_pushvalue(L, previous_active);
	lua_setfield(L, village, "active_perimeter_loop");
	lua_pushvalue(L, previous_blocked);
	lua_setfield(L, village, "perimeter_expansion_blocked");
	lua_pushvalue(L, previous_complete);
	lua_setfield(L, loop, "complete");
	lua_pushvalue(L, previous_segment);
	lua_setfield(L, loop, "next_segment");
	lua_pushvalue(L, previous_child);
	lua_setfield(L, loop, "child_project");
	lua_getfield(L, village, "projects");
	if (lua_istable(L, -1)) {
		const int projects = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, previous_suspension) != 0) {
			const int value_top = lua_gettop(L);
			const int project_id = absoluteIndex(L, value_top - 1);
			const int previous = absoluteIndex(L, value_top);
			lua_pushvalue(L, project_id);
			lua_gettable(L, projects);
			if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
				lua_pushvalue(L, previous);
				lua_setfield(L, -2, "repair_suspended");
			}
			lua_settop(L, value_top - 1);
		}
	}
	return pushFalseMessage(
			L, "could not save perimeter rollback; old retirement state retained");
}

int reconcileRollback(lua_State *L, int api, int village_id, int village, int loop_id,
		int loop, int retirement)
{
	const std::string loop_id_text = valueText(L, loop_id);
	bool pending_delivery = false;
	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			const int job = absoluteIndex(L, -1);
			bool matches = false;
			if (lua_istable(L, job)) {
				lua_getfield(L, job, "perimeter_retire_loop");
				matches = lua_toboolean(L, -1) && valueText(L, -1) == loop_id_text;
				lua_pop(L, 1);
			}
			if (matches && fieldEqualsString(L, job, "harvest_phase", "prepared")) {
				bool valid = true;
				if (truthyField(L, job, "work_pos")) {
					lua_getfield(L, job, "work_pos");
					const int work_pos = absoluteIndex(L, -1);
					callCoreResults(L, "get_node_or_nil", {work_pos}, 1);
					const int node = absoluteIndex(L, -1);
					lua_getfield(L, job, "expected");
					const int expected = absoluteIndex(L, -1);
					valid = lua_toboolean(L, node) && lua_istable(L, node) &&
							lua_istable(L, expected) &&
							fieldEqualsField(L, node, "name", expected, "name") &&
							numberOrZero(L, node, "param2") ==
									numberOrZero(L, expected, "param2");
				} else {
					valid = false;
				}
				if (!valid) {
					lua_pop(L, 1);
					lua_pushboolean(L, 0);
					lua_pushliteral(
							L, "prepared fence harvest needs manual journal recovery");
					return 2;
				}
			} else if (matches && truthyField(L, job, "harvest_phase")) {
				pending_delivery = true;
			}
			lua_pop(L, 1);
		}
	}
	if (pending_delivery)
		return pushTrueMessage(L, "waiting for in-flight fence drops to finish delivery");
	bool changed = false;
	lua_getfield(L, village, "jobs");
	const int jobs = absoluteIndex(L, -1);
	callApiResults(L, api, "_copy", {jobs}, 1);
	const int previous_jobs = absoluteIndex(L, -1);
	for (std::size_t index = lua_objlen(L, jobs); index >= 1; --index) {
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		const int job = absoluteIndex(L, -1);
		bool matches = false;
		if (lua_istable(L, job)) {
			lua_getfield(L, job, "perimeter_retire_loop");
			matches = lua_toboolean(L, -1) && valueText(L, -1) == loop_id_text;
			lua_pop(L, 1);
		}
		const bool has_phase = truthyField(L, job, "harvest_phase");
		lua_pop(L, 1);
		if (matches && !has_phase) {
			lua_getglobal(L, "table");
			const int lib = absoluteIndex(L, -1);
			lua_getfield(L, lib, "remove");
			lua_pushvalue(L, jobs);
			lua_pushnumber(L, static_cast<double>(index));
			lua_call(L, 2, 0);
			changed = true;
		}
	}
	if (changed) {
		callApiResults(L, api, "_save", {village}, 1);
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saved) {
			lua_pushvalue(L, previous_jobs);
			lua_setfield(L, village, "jobs");
			return pushFalseMessage(L, "could not save rollback job cleanup");
		}
	}
	if (!truthyField(L, loop, "complete"))
		return pushTrueMessage(L, "old perimeter build recovery is pending");
	std::string reason;
	if (!segmentsIntact(L, api, village, loop, false, &reason)) {
		lua_pushboolean(L, 1);
		lua_pushlstring(L, reason.data(), reason.size());
		return 2;
	}
	setStringField(L, retirement, "phase", "aborted");
	setStringField(L, retirement, "error",
			"old perimeter restored; replacement handoff aborted");
	setStringField(L, village, "active_perimeter_loop", loop_id_text);
	lua_pushnil(L);
	lua_setfield(L, village, "perimeter_expansion_blocked");
	callApiResults(L, api, "_save", {village}, 1);
	if (lua_toboolean(L, -1)) {
		lua_pushboolean(L, 1);
		return 1;
	}
	lua_pop(L, 1);
	setStringField(L, retirement, "phase", "rollback");
	setBoolField(L, village, "perimeter_expansion_blocked", true);
	return pushFalseMessage(L, "could not save restored old perimeter");
}

int reconcileRetirementImpl(lua_State *L, int api, int village_id)
{
	callApiResults(L, api, "_load", {village_id}, 1);
	const int village = absoluteIndex(L, -1);
	if (!lua_toboolean(L, village) || !lua_istable(L, village)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_getfield(L, village, "perimeter_loops");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, 1);
		return 1;
	}
	const int loops = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, loops) != 0) {
		const int value_top = lua_gettop(L);
		const int loop_id = absoluteIndex(L, value_top - 1);
		const int loop = absoluteIndex(L, value_top);
		int retirement = 0;
		if (lua_istable(L, loop)) {
			lua_getfield(L, loop, "retirement");
			if (lua_toboolean(L, -1) && lua_istable(L, -1))
				retirement = absoluteIndex(L, -1);
		}
		if (retirement) {
			const std::string phase = stringField(L, retirement, "phase");
			if (phase == "rollback") {
				if (truthyField(L, village, "alarm"))
					return pushTrueMessage(
							L, "village alarm suspends old perimeter recovery");
				return reconcileRollback(
						L, api, village_id, village, loop_id, loop, retirement);
			}
			if (phase == "removing") {
				if (truthyField(L, village, "alarm"))
					return pushTrueMessage(L, "village alarm suspends fence retirement");
				lua_getfield(L, retirement, "items");
				const int items = absoluteIndex(L, -1);
				lua_getfield(L, retirement, "next_index");
				const int next_index = absoluteIndex(L, -1);
				const bool items_ok = lua_istable(L, items);
				const double count =
						items_ok ? static_cast<double>(lua_objlen(L, items)) : 0.0;
				const bool index_ok = lua_type(L, next_index) == LUA_TNUMBER &&
									  std::floor(lua_tonumber(L, next_index)) ==
											  lua_tonumber(L, next_index) &&
									  lua_tonumber(L, next_index) >= 1 &&
									  lua_tonumber(L, next_index) <= count + 1.0;
				if (!items_ok || !index_ok)
					return setRetirementError(L, api, village, retirement,
							"saved retirement record is invalid");
				const int index = static_cast<int>(lua_tonumber(L, next_index));
				if (static_cast<double>(index) > count) {
					setStringField(L, retirement, "phase", "complete");
					lua_pushnil(L);
					lua_setfield(L, retirement, "error");
					lua_pushnil(L);
					lua_setfield(L, village, "perimeter_expansion_blocked");
					callApiResults(L, api, "_save", {village}, 1);
					if (lua_toboolean(L, -1)) {
						lua_pushboolean(L, 1);
						return 1;
					}
					lua_pop(L, 1);
					setStringField(L, retirement, "phase", "removing");
					setBoolField(L, village, "perimeter_expansion_blocked", true);
					return pushFalseMessage(
							L, "could not save completed perimeter retirement");
				}
				lua_rawgeti(L, items, index);
				const int item = absoluteIndex(L, -1);
				bool node_checked = false;
				int node = 0;
				if (lua_istable(L, item) && truthyField(L, item, "pos")) {
					lua_getfield(L, item, "pos");
					const int item_pos = absoluteIndex(L, -1);
					callCoreResults(L, "get_node_or_nil", {item_pos}, 1);
					node = absoluteIndex(L, -1);
					node_checked = lua_toboolean(L, node) && lua_istable(L, node) &&
								   !stringFieldEquals(L, node, "name", "ignore");
				}
				if (!node_checked)
					return pushFalseMessage(L, "retirement cell is unloaded");
				if (taggedJobExists(L, village, valueText(L, loop_id), index)) {
					lua_pushboolean(L, 1);
					return 1;
				}
				bool removed_entry = false;
				lua_getfield(L, retirement, "removed");
				if (lua_istable(L, -1)) {
					lua_rawgeti(L, -1, index);
					removed_entry = lua_toboolean(L, -1) != 0;
				}
				if (removed_entry) {
					if (!stringFieldEquals(L, node, "name", "air"))
						return beginRollback(L, api, village, loop_id, loop, retirement,
								"harvested fence cell changed before handoff could verify it");
					bool received_entry = false;
					lua_getfield(L, retirement, "received");
					if (lua_istable(L, -1)) {
						lua_rawgeti(L, -1, index);
						received_entry = lua_toboolean(L, -1) != 0;
					}
					if (!received_entry)
						return beginRollback(L, api, village, loop_id, loop, retirement,
								"fence drop has no active delivery job or stockpile receipt");
					const std::string replacement_key =
							fieldText(L, retirement, "replacement");
					int replacement = 0;
					lua_getfield(L, village, "perimeter_loops");
					if (lua_istable(L, -1)) {
						lua_pushlstring(
								L, replacement_key.data(), replacement_key.size());
						lua_gettable(L, -2);
						if (lua_toboolean(L, -1) && lua_istable(L, -1))
							replacement = absoluteIndex(L, -1);
					}
					bool replacement_ok = false;
					std::string replacement_error = "nil";
					if (replacement) {
						replacement_ok = segmentsIntact(
								L, api, village, replacement, true, &replacement_error);
					}
					if (!replacement_ok)
						return beginRollback(L, api, village, loop_id, loop, retirement,
								"replacement loop changed during handoff: " +
										replacement_error);
					const int previous_next = next_index;
					setNumberField(L, retirement, "next_index", index + 1.0);
					lua_pushnil(L);
					lua_setfield(L, retirement, "error");
					callApiResults(L, api, "_save", {village}, 1);
					if (!lua_toboolean(L, -1)) {
						lua_pushvalue(L, previous_next);
						lua_setfield(L, retirement, "next_index");
						return pushFalseMessage(
								L, "could not save perimeter retirement progress");
					}
					lua_pop(L, 1);
					return reconcileRetirementImpl(L, api, village_id);
				}
				lua_getfield(L, item, "expected");
				const int expected = absoluteIndex(L, -1);
				if (!lua_istable(L, expected) ||
						!fieldEqualsField(L, node, "name", expected, "name") ||
						numberOrZero(L, node, "param2") !=
								numberOrZero(L, expected, "param2"))
					return beginRollback(L, api, village, loop_id, loop, retirement,
							"fence cell changed before its gather job was queued");
				const std::string replacement_key =
						fieldText(L, retirement, "replacement");
				int replacement = 0;
				lua_getfield(L, village, "perimeter_loops");
				if (lua_istable(L, -1)) {
					lua_pushlstring(L, replacement_key.data(), replacement_key.size());
					lua_gettable(L, -2);
					if (lua_toboolean(L, -1) && lua_istable(L, -1))
						replacement = absoluteIndex(L, -1);
				}
				std::string replacement_error = "nil";
				const bool replacement_ok =
						replacement && segmentsIntact(L, api, village, replacement, true,
											   &replacement_error);
				if (!replacement_ok)
					return beginRollback(L, api, village, loop_id, loop, retirement,
							"replacement loop is no longer intact: " + replacement_error);
				lua_getfield(L, item, "pos");
				const int item_pos = absoluteIndex(L, -1);
				lua_getfield(L, loop, "actor");
				const int actor = absoluteIndex(L, -1);
				callApiResults(L, api, "find_standing", {item_pos, actor}, 1);
				if (!lua_toboolean(L, -1))
					return pushFalseMessage(
							L, "no safe standing position for fence removal");
				lua_pop(L, 1);
				lua_getfield(L, loop, "area");
				const int loop_area = absoluteIndex(L, -1);
				callApiResults(L, api, "area_for", {village, loop_area}, 1);
				const int area = absoluteIndex(L, -1);
				bool area_ok = lua_toboolean(L, area) && lua_istable(L, area) &&
							   stringFieldEquals(L, area, "kind", "perimeter") &&
							   fieldEqualsField(L, area, "actor", loop, "actor") &&
							   apiCallTruthy(L, api, "in_approved_area",
									   {village, item_pos, loop_area}) &&
							   !isProtected(L, item_pos, actor);
				if (area_ok) {
					lua_pushliteral(L, "");
					const int empty = absoluteIndex(L, -1);
					callCoreResults(L, "is_protected", {item_pos, empty}, 1);
					area_ok = !lua_toboolean(L, -1);
					lua_pop(L, 1);
				}
				if (!area_ok)
					return beginRollback(L, api, village, loop_id, loop, retirement,
							"old perimeter area is no longer authorized");
				lua_createtable(L, 0, 13);
				const int job = absoluteIndex(L, -1);
				setStringField(L, job, "kind", "gather");
				setStringField(L, job, "role", "builder");
				setNumberField(L, job, "priority", 100);
				callApiResults(L, api, "find_standing", {item_pos, actor}, 1);
				lua_setfield(L, job, "target");
				callApiResults(L, api, "_copy", {item_pos}, 1);
				lua_setfield(L, job, "work_pos");
				callApiResults(L, api, "_copy", {expected}, 1);
				lua_setfield(L, job, "expected");
				setStringField(L, job, "drop_name", "default:fence_wood");
				lua_pushvalue(L, actor);
				lua_setfield(L, job, "actor");
				lua_pushvalue(L, loop_area);
				lua_setfield(L, job, "area_id");
				setNumberField(L, job, "max_down", 1);
				setStringField(L, job, "managed_adapter", "perimeter_dismantle");
				const std::string loop_id_text = valueText(L, loop_id);
				setStringField(L, job, "perimeter_retire_loop", loop_id_text);
				setNumberField(L, job, "perimeter_retire_index", index);
				setStringField(L, job, "perimeter_replacement_loop", replacement_key);
				callApiResults(L, api, "append_job", {village, job}, 2);
				const int append_error = absoluteIndex(L, -1);
				const int job_id = absoluteIndex(L, -2);
				if (!lua_toboolean(L, job_id)) {
					lua_pushboolean(L, 0);
					lua_pushvalue(L, append_error);
					return 2;
				}
				lua_pushvalue(L, job_id);
				lua_setfield(L, item, "job_id");
				lua_pushnil(L);
				lua_setfield(L, retirement, "error");
				callApiResults(L, api, "_save", {village}, 1);
				if (!lua_toboolean(L, -1)) {
					lua_getfield(L, village, "jobs");
					const int jobs_now = absoluteIndex(L, -1);
					for (std::size_t j = lua_objlen(L, jobs_now); j >= 1; --j) {
						lua_rawgeti(L, jobs_now, static_cast<lua_Integer>(j));
						const bool match = lua_istable(L, -1) &&
										   fieldEqualsValue(L, -1, "id", job_id);
						lua_pop(L, 1);
						if (match) {
							lua_getglobal(L, "table");
							const int lib = absoluteIndex(L, -1);
							lua_getfield(L, lib, "remove");
							lua_pushvalue(L, jobs_now);
							lua_pushnumber(L, static_cast<double>(j));
							lua_call(L, 2, 0);
							break;
						}
					}
					lua_pushnil(L);
					lua_setfield(L, item, "job_id");
					return pushFalseMessage(L, "village storage unavailable");
				}
				lua_pop(L, 1);
				lua_pushboolean(L, 1);
				lua_pushvalue(L, job_id);
				return 2;
			}
		}
		lua_settop(L, value_top - 1);
	}
	lua_pushboolean(L, 1);
	return 1;
}

int reconcilePerimeterRetirement(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 1)
		lua_pushnil(L);
	return reconcileRetirementImpl(L, api, 1);
}

bool isProtected(lua_State *L, int pos, int actor)
{
	callCoreResults(L, "is_protected", {pos, actor}, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

std::vector<std::string> splitWhitespace(const std::string &text)
{
	std::vector<std::string> tokens;
	std::size_t index = 0;
	while (index < text.size()) {
		while (index < text.size() &&
				std::isspace(static_cast<unsigned char>(text[index])))
			++index;
		if (index >= text.size())
			break;
		const std::size_t start = index;
		while (index < text.size() &&
				!std::isspace(static_cast<unsigned char>(text[index])))
			++index;
		tokens.push_back(text.substr(start, index - start));
	}
	return tokens;
}

int retireCommand(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int actor = 1;
	if (lua_type(L, 2) != LUA_TSTRING)
		return pushFalseMessage(L, "Invalid command arguments");
	const std::vector<std::string> args = splitWhitespace(luaValueString(L, 2));
	if (args.size() != 3)
		return pushFalseMessage(L,
				"Usage: /village_fence_loop_retire <village> <old_loop_id> "
				"<replacement_loop_id>");
	lua_pushlstring(L, args[0].data(), args[0].size());
	const int village_id = absoluteIndex(L, -1);
	callApiResults(L, api, "get", {village_id}, 2);
	const int err = absoluteIndex(L, -1);
	const int village = absoluteIndex(L, -2);
	if (!lua_toboolean(L, village)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, err);
		return 2;
	}
	lua_getfield(L, village, "perimeter_loops");
	const int loops = absoluteIndex(L, -1);
	int old_loop = 0;
	int replacement = 0;
	if (lua_istable(L, loops)) {
		lua_pushlstring(L, args[1].data(), args[1].size());
		lua_gettable(L, loops);
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			old_loop = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
		lua_pushlstring(L, args[2].data(), args[2].size());
		lua_gettable(L, loops);
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			replacement = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	if (!old_loop || !replacement || lua_rawequal(L, old_loop, replacement))
		return pushFalseMessage(L, "Both distinct perimeter loops must exist");
	if (!fieldEqualsValue(L, old_loop, "actor", actor) ||
			!fieldEqualsValue(L, replacement, "actor", actor))
		return pushFalseMessage(L, "Both loops must belong to the issuing administrator");
	if (!truthyField(L, old_loop, "complete") || !truthyField(L, replacement, "complete"))
		return pushFalseMessage(L, "Both loops must be complete before handoff");
	lua_getfield(L, old_loop, "retirement");
	if (lua_toboolean(L, -1) &&
			!(lua_istable(L, -1) && fieldEqualsString(L, -1, "phase", "aborted")))
		return pushFalseMessage(L, "Old loop already has a retirement record");
	lua_pop(L, 1);
	if (lua_istable(L, loops)) {
		lua_pushnil(L);
		while (lua_next(L, loops) != 0) {
			const int value_top = lua_gettop(L);
			const int loop = absoluteIndex(L, value_top);
			int retirement = 0;
			if (lua_istable(L, loop)) {
				lua_getfield(L, loop, "retirement");
				if (lua_toboolean(L, -1) && lua_istable(L, -1))
					retirement = absoluteIndex(L, -1);
			}
			bool active = false;
			if (retirement) {
				const std::string phase = stringField(L, retirement, "phase");
				active = phase == "removing" || phase == "rollback";
			}
			lua_settop(L, value_top - 1);
			if (active)
				return pushFalseMessage(L, "Another perimeter handoff is already active");
		}
	}
	std::string reason;
	if (!replacementReadyForSwitch(L, api, village, replacement, &reason))
		return pushFalseMessage(L, "Replacement loop must be intact: " + reason);
	if (!segmentsIntact(L, api, village, old_loop, false, &reason))
		return pushFalseMessage(
				L, "Old loop must be intact and its gates closed: " + reason);
	lua_getfield(L, old_loop, "area");
	const int old_area_id = absoluteIndex(L, -1);
	lua_getfield(L, replacement, "area");
	const int new_area_id = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, old_area_id}, 1);
	const int old_area = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, new_area_id}, 1);
	const int new_area = absoluteIndex(L, -1);
	const bool areas_ok = lua_toboolean(L, old_area) && lua_istable(L, old_area) &&
						  lua_toboolean(L, new_area) && lua_istable(L, new_area) &&
						  stringFieldEquals(L, old_area, "kind", "perimeter") &&
						  stringFieldEquals(L, new_area, "kind", "perimeter") &&
						  fieldEqualsValue(L, old_area, "actor", actor) &&
						  fieldEqualsValue(L, new_area, "actor", actor);
	if (!areas_ok)
		return pushFalseMessage(
				L, "Both loops need currently authorized perimeter areas");
	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			const bool match =
					lua_istable(L, -1) && truthyField(L, -1, "perimeter_retire_loop");
			lua_pop(L, 1);
			if (match)
				return pushFalseMessage(L, "Another perimeter retirement is active");
		}
	}
	lua_getfield(L, village, "residents");
	if (lua_istable(L, -1)) {
		const int residents = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			const int value_top = lua_gettop(L);
			const int resident_id = absoluteIndex(L, value_top - 1);
			if (hasApiFunction(L, api, "is_resident_busy") &&
					apiCallTruthy(L, api, "is_resident_busy", {village_id, resident_id}))
				return pushFalseMessage(
						L, "Residents must finish active jobs before perimeter handoff");
			lua_settop(L, value_top - 1);
		}
	}
	if (!inventoriesReady(L, village, &reason))
		return pushFalseMessage(L, reason);
	callApiResults(L, api, "get_stockpile", {village_id, actor}, 2);
	const int stock_error = absoluteIndex(L, -1);
	const int stock = absoluteIndex(L, -2);
	if (!lua_toboolean(L, stock))
		return pushFalseMessage(
				L, "Fence salvage cannot be returned: " + valueText(L, stock_error));
	lua_getfield(L, village, "stockpile");
	const int stockpile = absoluteIndex(L, -1);
	lua_pushliteral(L, "");
	const int empty = absoluteIndex(L, -1);
	callCoreResults(L, "is_protected", {stockpile, empty}, 1);
	if (lua_toboolean(L, -1))
		return pushFalseMessage(
				L, "Fence salvage cannot be returned to a publicly protected stockpile");
	lua_pop(L, 1);
	if (!apiCallTruthy(L, api, "find_standing", {stockpile, actor}))
		return pushFalseMessage(L, "Stockpile has no safe delivery approach");
	lua_createtable(L, 0, 0);
	const int replacement_cells = absoluteIndex(L, -1);
	lua_getfield(L, replacement, "segments");
	if (lua_istable(L, -1)) {
		const int segments = absoluteIndex(L, -1);
		for (std::size_t index = 1, count = lua_objlen(L, segments); index <= count;
				++index) {
			lua_rawgeti(L, segments, static_cast<lua_Integer>(index));
			const int segment = absoluteIndex(L, -1);
			int cells = 0;
			if (!pushCellPositions(L, api, segment, &cells))
				return pushFalseMessage(L, "Replacement template is unavailable");
			for (std::size_t c = 1, cc = lua_objlen(L, cells); c <= cc; ++c) {
				lua_rawgeti(L, cells, static_cast<lua_Integer>(c));
				const int cell = absoluteIndex(L, -1);
				lua_getfield(L, cell, "pos");
				const int pos = absoluteIndex(L, -1);
				const std::string key = positionKey(L, pos);
				lua_pushlstring(L, key.data(), key.size());
				lua_pushboolean(L, 1);
				lua_settable(L, replacement_cells);
				lua_pop(L, 2);
			}
		}
	}
	lua_createtable(L, 0, 0);
	const int retired_segments = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int items = absoluteIndex(L, -1);
	int retained_segments = 0;
	lua_getfield(L, old_loop, "segments");
	if (lua_istable(L, -1)) {
		const int segments = absoluteIndex(L, -1);
		for (std::size_t segment_index = 1, sc = lua_objlen(L, segments);
				segment_index <= sc; ++segment_index) {
			lua_rawgeti(L, segments, static_cast<lua_Integer>(segment_index));
			const int segment = absoluteIndex(L, -1);
			int cells = 0;
			if (!pushCellPositions(L, api, segment, &cells))
				return pushFalseMessage(L, "Old loop template is unavailable");
			bool overlaps = false;
			for (std::size_t c = 1, cc = lua_objlen(L, cells); c <= cc; ++c) {
				lua_rawgeti(L, cells, static_cast<lua_Integer>(c));
				const int cell = absoluteIndex(L, -1);
				lua_getfield(L, cell, "pos");
				const int pos = absoluteIndex(L, -1);
				const std::string key = positionKey(L, pos);
				lua_getfield(L, replacement_cells, key.c_str());
				overlaps = lua_toboolean(L, -1) != 0;
				lua_pop(L, 2);
				if (overlaps)
					break;
			}
			if (overlaps || truthyField(L, segment, "gate_index")) {
				++retained_segments;
				continue;
			}
			lua_pushnumber(L, static_cast<double>(segment_index));
			lua_pushboolean(L, 1);
			lua_settable(L, retired_segments);
			for (std::size_t c = 1, cc = lua_objlen(L, cells); c <= cc; ++c) {
				lua_rawgeti(L, cells, static_cast<lua_Integer>(c));
				const int cell = absoluteIndex(L, -1);
				lua_getfield(L, cell, "expected");
				const int expected = absoluteIndex(L, -1);
				const std::string name = stringField(L, expected, "name");
				if (name != "default:fence_wood")
					return pushFalseMessage(L,
							"Unexpected non-fence node in a redundant perimeter segment");
				lua_getfield(L, cell, "pos");
				const int pos = absoluteIndex(L, -1);
				callCoreResults(L, "get_node_or_nil", {pos}, 1);
				const int node = absoluteIndex(L, -1);
				if (!lua_toboolean(L, node) || !lua_istable(L, node) ||
						!fieldEqualsField(L, node, "name", expected, "name"))
					return pushFalseMessage(
							L, "Old fence changed during handoff admission");
				setNumberField(L, expected, "param2", numberOrZero(L, node, "param2"));
				rawArrayAppend(L, items, cell);
				lua_pop(L, 2);
			}
		}
	}
	if (lua_objlen(L, items) == 0)
		return pushFalseMessage(
				L, "All old sections overlap or there is nothing safe to retire");
	if (lua_objlen(L, items) > 128)
		return pushFalseMessage(L, "Retirement exceeds the 128 fence-cell limit");
	lua_createtable(L, 0, 0);
	const int suspended = absoluteIndex(L, -1);
	lua_getfield(L, village, "projects");
	if (lua_istable(L, -1)) {
		const int projects = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			const int value_top = lua_gettop(L);
			const int project = absoluteIndex(L, value_top);
			const int project_id = absoluteIndex(L, value_top - 1);
			lua_pushlstring(L, args[1].data(), args[1].size());
			const int old_id_index = absoluteIndex(L, -1);
			bool matches =
					lua_istable(L, project) &&
					fieldEqualsValue(L, project, "perimeter_loop_id", old_id_index);
			if (matches) {
				lua_getfield(L, project, "perimeter_segment");
				lua_gettable(L, retired_segments);
				matches = lua_toboolean(L, -1) != 0;
			}
			if (matches) {
				if (!truthyField(L, project, "complete"))
					return pushFalseMessage(
							L, "Old loop still has unfinished build work");
				lua_getfield(L, project, "repair_suspended");
				const bool repair_suspended =
						lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
				lua_pop(L, 1);
				lua_pushvalue(L, project_id);
				lua_pushboolean(L, repair_suspended ? 1 : 0);
				lua_settable(L, suspended);
			}
			lua_settop(L, value_top - 1);
		}
	}
	lua_getfield(L, village, "projects");
	const int projects = absoluteIndex(L, -1);
	lua_pushnil(L);
	while (lua_next(L, suspended) != 0) {
		const int value_top = lua_gettop(L);
		const int project_id = absoluteIndex(L, value_top - 1);
		lua_pushvalue(L, project_id);
		lua_gettable(L, projects);
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			setBoolField(L, -1, "repair_suspended", true);
		lua_settop(L, value_top - 1);
	}
	lua_getfield(L, village, "active_perimeter_loop");
	const int previous_active = absoluteIndex(L, -1);
	lua_getfield(L, village, "perimeter_expansion_blocked");
	const int previous_blocked = absoluteIndex(L, -1);
	lua_getfield(L, old_loop, "retirement");
	const int previous_retirement = absoluteIndex(L, -1);
	lua_createtable(L, 0, 9);
	const int retirement = absoluteIndex(L, -1);
	lua_pushlstring(L, args[2].data(), args[2].size());
	lua_setfield(L, retirement, "replacement");
	setStringField(L, retirement, "phase", "removing");
	lua_pushvalue(L, items);
	lua_setfield(L, retirement, "items");
	setNumberField(L, retirement, "next_index", 1);
	lua_createtable(L, 0, 0);
	lua_setfield(L, retirement, "removed");
	lua_pushvalue(L, retired_segments);
	lua_setfield(L, retirement, "retired_segments");
	lua_createtable(L, 0, 0);
	lua_setfield(L, retirement, "received");
	setNumberField(L, retirement, "retained_segments", retained_segments);
	lua_pushvalue(L, suspended);
	lua_setfield(L, retirement, "suspended_previous");
	lua_pushvalue(L, retirement);
	lua_setfield(L, old_loop, "retirement");
	lua_pushlstring(L, args[2].data(), args[2].size());
	lua_setfield(L, village, "active_perimeter_loop");
	setBoolField(L, village, "perimeter_expansion_blocked", true);
	lua_pushvalue(L, retirement);
	lua_setfield(L, old_loop, "retirement");
	callApiResults(L, api, "_save", {village}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pushvalue(L, previous_retirement);
		lua_setfield(L, old_loop, "retirement");
		lua_pushvalue(L, previous_active);
		lua_setfield(L, village, "active_perimeter_loop");
		lua_pushvalue(L, previous_blocked);
		lua_setfield(L, village, "perimeter_expansion_blocked");
		lua_pushnil(L);
		while (lua_next(L, suspended) != 0) {
			const int value_top = lua_gettop(L);
			const int project_id = absoluteIndex(L, value_top - 1);
			const int previous = absoluteIndex(L, value_top);
			lua_pushvalue(L, project_id);
			lua_gettable(L, projects);
			if (lua_toboolean(L, -1) && lua_istable(L, -1)) {
				lua_pushvalue(L, previous);
				lua_setfield(L, -2, "repair_suspended");
			}
			lua_settop(L, value_top - 1);
		}
		return pushFalseMessage(L, "Could not save perimeter handoff");
	}
	lua_pop(L, 1);
	callApiResults(L, api, "reconcile_perimeter_retirement", {village_id}, 2);
	const int progress = absoluteIndex(L, -1);
	const int ok = absoluteIndex(L, -2);
	const std::string progress_text =
			lua_toboolean(L, ok) ? "removal queued or waiting" : valueText(L, progress);
	const std::string message =
			"Perimeter handoff saved: " + std::to_string(lua_objlen(L, items)) +
			" redundant fence cells; " + std::to_string(retained_segments) +
			" overlapping or gate segments retained as dividers; " + progress_text;
	return pushTrueMessage(L, message);
}

int planBuildWrapper(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int original = lua_upvalueindex(2);
	const int arg_count = lua_gettop(L);
	if (arg_count >= 1)
		callApiResults(L, api, "reconcile_perimeter_retirement", {1}, 0);
	lua_pushvalue(L, original);
	for (int index = 1; index <= arg_count; ++index)
		lua_pushvalue(L, index);
	const int call_top = lua_gettop(L);
	lua_call(L, arg_count, LUA_MULTRET);
	return lua_gettop(L) - call_top + 1 + arg_count;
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

int ModApiFmMob::l_native_village_register_perimeter_retirement_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	setClosureField(L, api, "reconcile_perimeter_retirement",
			reconcilePerimeterRetirement, {api});
	lua_getfield(L, api, "plan_build");
	if (lua_isfunction(L, -1)) {
		const int original = absoluteIndex(L, -1);
		setClosureField(L, api, "plan_build", planBuildWrapper, {api, original});
	} else {
		lua_pop(L, 1);
	}
	if (hasCoreFunction(L, "register_chatcommand")) {
		lua_createtable(L, 0, 4);
		const int command = absoluteIndex(L, -1);
		lua_pushliteral(L, "<village> <old_loop_id> <replacement_loop_id>");
		lua_setfield(L, command, "params");
		lua_pushliteral(L,
				"Retire redundant fence sections after a replacement loop is verified");
		lua_setfield(L, command, "description");
		lua_createtable(L, 0, 1);
		lua_pushboolean(L, 1);
		lua_setfield(L, -2, "server");
		lua_setfield(L, command, "privs");
		lua_pushvalue(L, api);
		lua_pushcclosure(L, retireCommand, 1);
		lua_setfield(L, command, "func");
		lua_getglobal(L, "core");
		const int core = absoluteIndex(L, -1);
		lua_getfield(L, core, "register_chatcommand");
		lua_pushliteral(L, "village_fence_loop_retire");
		lua_pushvalue(L, command);
		lua_call(L, 2, 0);
	}
	return 0;
}
