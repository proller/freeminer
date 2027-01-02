// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <limits>
#include <string>
#include <string_view>

namespace
{
constexpr int FM_MOB_TRACE_ROWS = 17;
constexpr int FM_MOB_TRACE_STRIDE = 13;

bool pushCoreFunction(lua_State *L, const char *name)
{
	if (!lua_checkstack(L, 4))
		return false;
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool finiteNumber(lua_State *L, int index)
{
	return lua_isnumber(L, index) && std::isfinite(lua_tonumber(L, index));
}

bool numberOrNil(lua_State *L, int index)
{
	return lua_isnil(L, index) ||
		   (lua_isnumber(L, index) && std::isfinite(lua_tonumber(L, index)));
}

bool stringOrNil(lua_State *L, int index)
{
	return lua_isnil(L, index) || lua_type(L, index) == LUA_TSTRING;
}

void clearField(lua_State *L, int table, const char *name)
{
	lua_pushnil(L);
	lua_setfield(L, table, name);
}

void setFieldNumber(lua_State *L, int table, const char *name, lua_Number value)
{
	lua_pushnumber(L, value);
	lua_setfield(L, table, name);
}

void setPosition(lua_State *L, int context, lua_Number x, lua_Number y, lua_Number z)
{
	lua_newtable(L);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
	lua_setfield(L, context, "position");
}

bool readNumberField(lua_State *L, int table, const char *name, lua_Number &value)
{
	lua_getfield(L, table, name);
	const bool valid = finiteNumber(L, -1);
	if (valid)
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid;
}

bool randomValue(
		lua_State *L, lua_Integer minimum, lua_Number maximum, lua_Number &result)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "math");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "random");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushinteger(L, minimum);
	lua_pushnumber(L, maximum);
	if (lua_pcall(L, 2, 1, 0) != 0 || !finiteNumber(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	result = lua_tonumber(L, -1);
	lua_settop(L, base);
	return true;
}

bool randomUnit(lua_State *L, lua_Number &result)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "math");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "random");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	if (lua_pcall(L, 0, 1, 0) != 0 || !finiteNumber(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	result = lua_tonumber(L, -1);
	lua_settop(L, base);
	return true;
}

int blockSize(lua_State *L)
{
	const int base = lua_gettop(L);
	int size = 16;
	lua_getglobal(L, "core");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "MAP_BLOCKSIZE");
		const lua_Number value = lua_tonumber(L, -1);
		if (finiteNumber(L, -1) && value >= 1 && std::floor(value) == value &&
				value <= 1024)
			size = static_cast<int>(value);
	}
	lua_settop(L, base);
	return size;
}

void emitTrace(lua_State *L, int trace, int context)
{
	const int base = lua_gettop(L);
	lua_getfield(L, trace, "emit");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, context);
		lua_pcall(L, 1, 1, 0);
	}
	lua_settop(L, base);
}

void reject(lua_State *L, int context, int failures, int trace, const char *reason,
		const char *gate, const char *detail)
{
	const int base = lua_gettop(L);
	lua_getfield(L, failures, reason);
	const lua_Integer count = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	lua_pushinteger(L, count + 1);
	lua_setfield(L, failures, reason);
	lua_pushstring(L, reason);
	lua_setfield(L, context, "reason");
	if (gate && *gate) {
		lua_pushstring(L, gate);
		lua_setfield(L, context, "gate");
	}
	if (detail) {
		lua_pushstring(L, detail);
		lua_setfield(L, context, "detail");
	} else {
		clearField(L, context, "detail");
	}
	emitTrace(L, trace, context);
	lua_settop(L, base);
}

int traceFailure(lua_State *L, const char *reason)
{
	lua_settop(L, 0);
	lua_pushboolean(L, false);
	lua_pushstring(L, reason);
	lua_pushnil(L);
	lua_pushboolean(L, false);
	return 4;
}
} // namespace

int ModApiFmMob::l_native_mob_spawn_trace_group_transaction(lua_State *L)
{
	luaL_checktype(L, 15, LUA_TUSERDATA);
	luaL_checktype(L, 16, LUA_TUSERDATA);
	luaL_checktype(L, 17, LUA_TSTRING);
	luaL_checktype(L, 18, LUA_TNUMBER);
	luaL_checktype(L, 19, LUA_TTABLE);
	luaL_checktype(L, 20, LUA_TNUMBER);
	luaL_checktype(L, 21, LUA_TNUMBER);
	const int base = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_spawn_trace_group);
	for (int i = 1; i <= 14; ++i)
		lua_pushvalue(L, i);
	if (lua_pcall(L, 14, 4, 0) != 0)
		return lua_error(L);
	const bool spawned = lua_isnumber(L, base + 1) && lua_tointeger(L, base + 1) > 0;
	if (spawned) {
		lua_pushcfunction(L, l_native_mob_spawn_commit_group);
		for (int i : {15, 16, 17, 18, 2, 19, 20, 21})
			lua_pushvalue(L, i);
		const bool commit_ok = lua_pcall(L, 8, 1, 0) == 0;
		const bool finished = commit_ok && lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		lua_pushboolean(L, finished);
	} else {
		lua_pushcfunction(L, l_native_mob_spawn_abort_group);
		for (int i : {15, 16, 17, 18})
			lua_pushvalue(L, i);
		lua_pushboolean(L, true);
		lua_pushboolean(L, true);
		const bool abort_ok = lua_pcall(L, 6, 1, 0) == 0 && lua_toboolean(L, -1);
		lua_pop(L, 1);
		// Cleanup may have partially completed before an error. Do not retry it
		// through Lua with an unknown transaction state.
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		if (!abort_ok) {
			lua_pushliteral(L, "spawn_marker_abort");
			lua_replace(L, base + 2);
			lua_pushboolean(L, true);
			lua_replace(L, base + 4);
		}
	}
	return 6;
}

int ModApiFmMob::l_native_mob_spawn_trace_group(lua_State *L)
{
	const int base = lua_gettop(L);
	const lua_Integer limit = luaL_checkinteger(L, 12);
	if (limit < 1 || limit > 16 || !lua_istable(L, 6) || !lua_isnil(L, 7) ||
			!lua_istable(L, 13) || !lua_isuserdata(L, 14)) {
		lua_pushinteger(L, 0);
		lua_pushliteral(L, "native_spawn_attempt_unavailable");
		lua_pushnil(L);
		lua_pushboolean(L, true);
		return 4;
	}
	int spawned = 0;
	for (lua_Integer member = 0; member < limit; ++member) {
		lua_pushcfunction(L, l_native_mob_spawn_context_refresh);
		lua_pushvalue(L, 8);
		lua_pushvalue(L, 13);
		if (lua_pcall(L, 2, 2, 0) != 0 || !lua_toboolean(L, -2)) {
			lua_settop(L, base);
			lua_pushinteger(L, spawned);
			lua_pushliteral(L, "native_spawn_context_unavailable");
			lua_pushnil(L);
			lua_pushboolean(L, true);
			return 4;
		}
		lua_replace(L, 9);
		lua_pop(L, 1);
		lua_pushcfunction(L, l_native_mob_spawn_trace_attempt);
		for (int i = 1; i <= 11; ++i)
			lua_pushvalue(L, i);
		if (lua_pcall(L, 11, 4, 0) != 0 || !lua_isboolean(L, base + 1)) {
			lua_settop(L, base);
			lua_pushinteger(L, spawned);
			lua_pushliteral(L, "native_spawn_attempt_unavailable");
			lua_pushnil(L);
			lua_pushboolean(L, true);
			return 4;
		}
		if (!lua_toboolean(L, base + 1)) {
			lua_pushinteger(L, spawned);
			lua_replace(L, base + 1);
			return 4;
		}
		++spawned;
		lua_settop(L, base);
		lua_pushcfunction(L, l_native_mob_spawn_storage_markers_loaded);
		lua_pushvalue(L, 14);
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_toboolean(L, -1)) {
			lua_settop(L, base);
			break;
		}
		lua_settop(L, base);
	}
	lua_pushinteger(L, spawned);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushboolean(L, false);
	return 4;
}

int ModApiFmMob::l_native_mob_spawn_trace_attempt(lua_State *L)
{
	const int base = lua_gettop(L);
	const bool marker_transaction = lua_istable(L, 6) && lua_isnil(L, 7);
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			(!lua_isnil(L, 3) && !lua_istable(L, 3)) || !lua_isuserdata(L, 5) ||
			(!marker_transaction && !lua_isnil(L, 6) && !lua_isfunction(L, 6)) ||
			(!lua_isnil(L, 7) && !lua_isfunction(L, 7)) || !lua_isuserdata(L, 8) ||
			!lua_isboolean(L, 9) || !lua_istable(L, 10) || !lua_istable(L, 11)) {
		lua_settop(L, base);
		return traceFailure(L, "player_unavailable");
	}
	const int player_index = 1;
	const int candidate_index = 3;
	const int climate_index = 4;
	const int probe_budget_index = 5;
	const int before_index = 6;
	const int after_index = 7;
	const int spawn_context_index = 8;
	const bool is_swimmer = lua_toboolean(L, 9);
	const int rule_index = 10;
	const int trace_index = 11;

	std::size_t species_length = 0;
	const char *species_text = lua_tolstring(L, 2, &species_length);
	const std::string species(species_text, species_length);

	lua_Number min_light = 0, max_light = 0, min_distance = 0, max_distance = 0;
	lua_Number region_limit = 0, region_radius = 0;
	const bool has_min_light = readNumberField(L, rule_index, "min_light", min_light);
	const bool has_max_light = readNumberField(L, rule_index, "max_light", max_light);
	readNumberField(L, rule_index, "min_player_distance", min_distance);
	readNumberField(L, rule_index, "max_player_distance", max_distance);
	const bool has_region_limit =
			readNumberField(L, rule_index, "max_per_region", region_limit);
	const bool has_region_radius =
			readNumberField(L, rule_index, "region_radius", region_radius);

	lua_newtable(L);
	const int failures = lua_gettop(L);
	lua_newtable(L);
	const int context = lua_gettop(L);
	lua_pushlstring(L, species.data(), species.size());
	lua_setfield(L, context, "species");
	lua_pushliteral(L, "definition");
	lua_setfield(L, context, "gate");
	if (lua_istable(L, candidate_index)) {
		lua_pushvalue(L, candidate_index);
		lua_setfield(L, context, "position");
	} else {
		lua_pushvalue(L, player_index);
		lua_setfield(L, context, "position");
	}

	const auto markerOperation = [&](const char *operation, int position, int guid) {
		const int top = lua_gettop(L);
		lua_pushcfunction(L, l_native_mob_spawn_marker_mutate_and_save);
		for (const char *field : {"storage", "markers", "key"})
			lua_getfield(L, before_index, field);
		lua_pushstring(L, operation);
		if (guid) {
			lua_createtable(L, 0, 4);
			for (const char *axis : {"x", "y", "z"}) {
				lua_getfield(L, position, axis);
				lua_setfield(L, -2, axis);
			}
			lua_pushvalue(L, guid);
			lua_setfield(L, -2, "guid");
		} else {
			lua_pushvalue(L, position);
		}
		lua_getfield(L, before_index, "index");
		lua_getfield(L, before_index, "save");
		const bool called = lua_pcall(L, 7, 3, 0) == 0;
		const bool ok = called && lua_toboolean(L, top + 1);
		if (!ok) {
			lua_getfield(L, before_index, "failed");
			if (lua_isfunction(L, -1)) {
				if (called) {
					for (int i = 1; i <= 3; ++i)
						lua_pushvalue(L, top + i);
				} else {
					lua_pushboolean(L, false);
					lua_pushboolean(L, false);
					lua_pushliteral(L, "mutation_failed");
				}
				lua_pcall(L, 3, 0, 0);
			}
		}
		lua_settop(L, top);
		return ok;
	};
	std::string permanent_detail;
	for (int probe = 1; probe <= 3; ++probe) {
		bool probe_ok = false;
		{
			const int temp = lua_gettop(L);
			if (pushCoreFunction(L, "native_mob_spawn_scheduler_take_probe")) {
				lua_pushvalue(L, probe_budget_index);
				if (lua_pcall(L, 1, 1, 0) == 0)
					probe_ok = lua_toboolean(L, -1);
			}
			lua_settop(L, temp);
		}
		if (!probe_ok) {
			reject(L, context, failures, trace_index, "cycle_probe_budget", "budget",
					nullptr);
			lua_settop(L, base);
			lua_pushboolean(L, false);
			lua_pushliteral(L, "cycle_probe_budget");
			if (permanent_detail.empty())
				lua_pushnil(L);
			else
				lua_pushlstring(L, permanent_detail.data(), permanent_detail.size());
			lua_pushboolean(L, false);
			return 4;
		}

		const int size = blockSize(L);
		lua_Number x = 0, z = 0;
		if (lua_istable(L, candidate_index)) {
			lua_Number block_x = 0, block_z = 0;
			readNumberField(L, candidate_index, "x", block_x);
			readNumberField(L, candidate_index, "z", block_z);
			lua_Number random_x = 0, random_z = 0;
			if (!randomValue(L, 0, size - 1, random_x) ||
					!randomValue(L, 0, size - 1, random_z)) {
				reject(L, context, failures, trace_index, "native_column_unavailable",
						"native_column", nullptr);
				lua_settop(L, base);
				lua_pushboolean(L, false);
				lua_pushliteral(L, "native_column_unavailable");
				lua_pushnil(L);
				lua_pushboolean(L, false);
				return 4;
			}
			x = block_x * size + random_x;
			z = block_z * size + random_z;
		} else {
			lua_Number angle = 0, fraction = 0;
			if (!randomUnit(L, angle) || !randomUnit(L, fraction)) {
				reject(L, context, failures, trace_index, "native_column_unavailable",
						"native_column", nullptr);
				lua_settop(L, base);
				lua_pushboolean(L, false);
				lua_pushliteral(L, "native_column_unavailable");
				lua_pushnil(L);
				lua_pushboolean(L, false);
				return 4;
			}
			const lua_Number distance =
					min_distance + fraction * (max_distance - min_distance);
			lua_Number px = 0, pz = 0;
			readNumberField(L, player_index, "x", px);
			readNumberField(L, player_index, "z", pz);
			x = std::floor(px + std::cos(angle * 2.0 * std::acos(-1.0)) * distance);
			z = std::floor(pz + std::sin(angle * 2.0 * std::acos(-1.0)) * distance);
		}

		lua_Number block_y = 0, player_y = 0;
		const bool has_block = lua_istable(L, candidate_index);
		if (has_block)
			readNumberField(L, candidate_index, "y", block_y);
		readNumberField(L, player_index, "y", player_y);
		const lua_Integer y_start =
				has_block ? static_cast<lua_Integer>(block_y) * size + size / 2
						  : static_cast<lua_Integer>(std::floor(player_y));
		lua_Number offset_value = 0;
		if (!randomValue(L, -8, 8, offset_value)) {
			reject(L, context, failures, trace_index, "native_column_unavailable",
					"native_column", nullptr);
			lua_settop(L, base);
			lua_pushboolean(L, false);
			lua_pushliteral(L, "native_column_unavailable");
			lua_pushnil(L);
			lua_pushboolean(L, false);
			return 4;
		}
		const lua_Integer y_offset = static_cast<lua_Integer>(offset_value);

		const int column_base = lua_gettop(L);
		if (!pushCoreFunction(L, "native_mob_spawn_column_batch")) {
			lua_settop(L, column_base);
			reject(L, context, failures, trace_index, "native_column_unavailable",
					"native_column", nullptr);
			lua_settop(L, base);
			lua_pushboolean(L, false);
			lua_pushliteral(L, "native_column_unavailable");
			lua_pushnil(L);
			lua_pushboolean(L, false);
			return 4;
		}
		lua_pushnumber(L, x);
		lua_pushnumber(L, z);
		lua_pushinteger(L, y_start);
		lua_pushvalue(L, spawn_context_index);
		lua_pushinteger(L, y_start);
		lua_pushvalue(L, climate_index);
		lua_pushinteger(L, y_offset);
		lua_pushboolean(L, true);
		lua_pushinteger(L, 0);
		if (lua_pcall(L, 9, 1, 0) != 0 || !lua_istable(L, -1)) {
			lua_settop(L, column_base);
			reject(L, context, failures, trace_index, "native_column_unavailable",
					"native_column", nullptr);
			lua_settop(L, base);
			lua_pushboolean(L, false);
			lua_pushliteral(L, "native_column_unavailable");
			lua_pushnil(L);
			lua_pushboolean(L, false);
			return 4;
		}
		const int rows = lua_gettop(L);

		for (int row = 1; row <= FM_MOB_TRACE_ROWS; ++row) {
			const int first = (row - 1) * FM_MOB_TRACE_STRIDE;
			const int row_base = lua_gettop(L);
			for (int i = 1; i <= FM_MOB_TRACE_STRIDE; ++i)
				lua_rawgeti(L, rows, first + i);
			const int r = row_base + 1;
			const bool in_bounds = lua_toboolean(L, r + 12);
			if (in_bounds) {
				const bool valid = lua_isboolean(L, r) && lua_toboolean(L, r) &&
								   finiteNumber(L, r + 2) && stringOrNil(L, r + 1) &&
								   numberOrNil(L, r + 3) && numberOrNil(L, r + 4) &&
								   finiteNumber(L, r + 5) && stringOrNil(L, r + 6) &&
								   numberOrNil(L, r + 7) && numberOrNil(L, r + 8) &&
								   numberOrNil(L, r + 9) && lua_isboolean(L, r + 10) &&
								   lua_isboolean(L, r + 11);
				if (!valid) {
					lua_settop(L, column_base);
					reject(L, context, failures, trace_index, "native_column_unavailable",
							"native_column", nullptr);
					lua_settop(L, base);
					lua_pushboolean(L, false);
					lua_pushliteral(L, "native_column_unavailable");
					lua_pushnil(L);
					lua_pushboolean(L, false);
					return 4;
				}
			}
			const lua_Number mob_y = finiteNumber(L, r + 2) ? lua_tonumber(L, r + 2) : 0;
			const lua_Number temperature =
					finiteNumber(L, r + 7) ? lua_tonumber(L, r + 7) : 0;
			const lua_Number humidity =
					finiteNumber(L, r + 8) ? lua_tonumber(L, r + 8) : 0;
			const lua_Number liquid_heat =
					finiteNumber(L, r + 9) ? lua_tonumber(L, r + 9) : 0;
			const bool has_temperature = finiteNumber(L, r + 7);
			const bool has_humidity = finiteNumber(L, r + 8);
			const bool has_liquid = finiteNumber(L, r + 9);
			const bool temperature_allowed = lua_toboolean(L, r + 10);
			const bool humidity_allowed = lua_toboolean(L, r + 11);
			const char *rejection =
					lua_type(L, r + 6) == LUA_TSTRING ? lua_tostring(L, r + 6) : nullptr;
			const int y = static_cast<int>(y_start) +
						  ((static_cast<int>(y_offset) + (row - 9) + 24) % 17) - 8;

			lua_pushliteral(L, "candidate_probe");
			lua_setfield(L, context, "gate");
			setPosition(L, context, x, y + (is_swimmer ? 0 : 1), z);
			clearField(L, context, "ground");
			clearField(L, context, "light");
			clearField(L, context, "heat");
			clearField(L, context, "humidity");
			clearField(L, context, "player_distance");
			if (has_min_light)
				setFieldNumber(L, context, "min_light", min_light);
			else
				clearField(L, context, "min_light");
			if (has_max_light)
				setFieldNumber(L, context, "max_light", max_light);
			else
				clearField(L, context, "max_light");
			setFieldNumber(L, context, "min_player_distance", min_distance);
			setFieldNumber(L, context, "max_player_distance", max_distance);

			setPosition(L, context, x, mob_y, z);
			if (lua_type(L, r + 1) == LUA_TSTRING) {
				lua_pushvalue(L, r + 1);
				lua_setfield(L, context, "ground");
			}
			if (finiteNumber(L, r + 3)) {
				lua_pushvalue(L, r + 3);
				lua_setfield(L, context, "light");
			}
			if (finiteNumber(L, r + 5)) {
				lua_pushvalue(L, r + 5);
				lua_setfield(L, context, "player_distance");
			}
			if (has_temperature && (!has_liquid || numberOrNil(L, r + 9))) {
				setFieldNumber(
						L, context, "heat", temperature - (has_liquid ? liquid_heat : 0));
			}
			if (has_liquid)
				setFieldNumber(L, context, "water_heat_adjustment", liquid_heat);
			else
				clearField(L, context, "water_heat_adjustment");
			if (has_temperature)
				setFieldNumber(L, context, "spawn_temperature", temperature);
			else
				clearField(L, context, "spawn_temperature");
			if (has_humidity)
				setFieldNumber(L, context, "humidity", humidity);
			else
				clearField(L, context, "humidity");

			if (rejection && *rejection) {
				reject(L, context, failures, trace_index, rejection,
						std::string_view(rejection) == "support" ? "support" : nullptr,
						nullptr);
				lua_settop(L, row_base);
				continue;
			}
			if (!temperature_allowed) {
				reject(L, context, failures, trace_index, "temperature", nullptr,
						nullptr);
				lua_settop(L, row_base);
				continue;
			}
			if (!humidity_allowed) {
				reject(L, context, failures, trace_index, "humidity", nullptr, nullptr);
				lua_settop(L, row_base);
				continue;
			}

			bool volume_failure = false;
			{
				const int temp = lua_gettop(L);
				if (pushCoreFunction(L, "native_mob_spawn_validate_candidate_at")) {
					lua_pushnumber(L, x);
					lua_pushnumber(L, mob_y);
					lua_pushnumber(L, z);
					lua_pushnumber(L, y);
					lua_pushvalue(L, spawn_context_index);
					if (lua_pcall(L, 5, 1, 0) == 0 && !lua_isnil(L, -1))
						volume_failure = true;
				}
				lua_settop(L, temp);
			}
			if (volume_failure) {
				reject(L, context, failures, trace_index, "volume", "volume", nullptr);
				lua_settop(L, row_base);
				continue;
			}

			lua_newtable(L);
			const int mob_position = lua_gettop(L);
			lua_pushnumber(L, x);
			lua_setfield(L, mob_position, "x");
			lua_pushnumber(L, mob_y);
			lua_setfield(L, mob_position, "y");
			lua_pushnumber(L, z);
			lua_setfield(L, mob_position, "z");

			bool marker_ok = true;
			if (marker_transaction) {
				marker_ok = markerOperation("position", mob_position, 0);
			} else if (!lua_isnil(L, before_index)) {
				const int temp = lua_gettop(L);
				lua_pushvalue(L, before_index);
				lua_pushvalue(L, mob_position);
				marker_ok = lua_pcall(L, 1, 1, 0) == 0 && lua_toboolean(L, -1);
				lua_settop(L, temp);
			}
			if (!marker_ok) {
				reject(L, context, failures, trace_index, "spawn_marker_storage",
						"marker", nullptr);
				lua_settop(L, base);
				lua_pushboolean(L, false);
				lua_pushliteral(L, "spawn_marker_storage");
				lua_pushnil(L);
				lua_pushboolean(L, false);
				return 4;
			}

			const int insert_base = lua_gettop(L);
			bool insertion_ok = pushCoreFunction(L, "add_native_mob");
			if (insertion_ok) {
				lua_pushvalue(L, mob_position);
				lua_pushvalue(L, 2);
				lua_newtable(L);
				lua_pushboolean(L, true);
				lua_setfield(L, -2, "wild");
				if (has_region_limit) {
					lua_pushnumber(L, region_limit);
					lua_setfield(L, -2, "population_region_limit");
				}
				if (has_region_radius) {
					lua_pushnumber(L, region_radius);
					lua_setfield(L, -2, "population_region_radius");
				}
				insertion_ok = lua_pcall(L, 3, 7, 0) == 0;
			}
			if (!insertion_ok) {
				lua_settop(L, insert_base);
				lua_pushnil(L);
				lua_pushliteral(L, "insertion_exception");
				lua_pushboolean(L, false);
				lua_pushboolean(L, false);
				lua_pushnil(L);
				lua_pushboolean(L, false);
				lua_pushnil(L);
			}
			const int insertion = lua_gettop(L) - 6;
			const bool inserted = !lua_isnil(L, insertion);
			const bool population_limited = lua_toboolean(L, insertion + 2);
			const bool stops_cycle = lua_toboolean(L, insertion + 3);
			const bool stops_scheduler = lua_toboolean(L, insertion + 5);
			const char *failure = lua_type(L, insertion + 1) == LUA_TSTRING
										  ? lua_tostring(L, insertion + 1)
										  : "commit_rejected";
			const char *spawn_guid = lua_type(L, insertion + 6) == LUA_TSTRING
											 ? lua_tostring(L, insertion + 6)
											 : nullptr;

			if (marker_transaction) {
				if (inserted && spawn_guid) {
					if (!markerOperation("guid", mob_position, insertion + 6))
						reject(L, context, failures, trace_index, "spawn_marker_callback",
								"marker", nullptr);
				} else if (inserted) {
					reject(L, context, failures, trace_index, "spawn_marker_identity",
							"marker", nullptr);
				} else if (!inserted && !markerOperation("forget", mob_position, 0)) {
					reject(L, context, failures, trace_index, "spawn_marker_callback",
							"marker", nullptr);
				}
			} else if (!lua_isnil(L, after_index)) {
				const int temp = lua_gettop(L);
				lua_pushvalue(L, after_index);
				lua_pushvalue(L, mob_position);
				lua_pushboolean(L, inserted);
				if (inserted)
					lua_pushvalue(L, insertion);
				else
					lua_pushnil(L);
				if (spawn_guid)
					lua_pushstring(L, spawn_guid);
				else
					lua_pushnil(L);
				if (lua_pcall(L, 4, 1, 0) != 0)
					reject(L, context, failures, trace_index, "spawn_marker_callback",
							"marker", nullptr);
				lua_settop(L, temp);
			}
			if (inserted) {
				lua_settop(L, base);
				lua_pushboolean(L, true);
				return 1;
			}
			if (std::string_view(failure) == "insertion_exception") {
				reject(L, context, failures, trace_index, "insertion_exception", "commit",
						nullptr);
			} else if (population_limited) {
				reject(L, context, failures, trace_index, "population_limit",
						"population_cap", failure);
				if (stops_cycle) {
					const char *detail_text = lua_type(L, insertion + 4) == LUA_TSTRING
													  ? lua_tostring(L, insertion + 4)
													  : failure;
					permanent_detail = detail_text ? detail_text : failure;
					lua_settop(L, base);
					lua_pushboolean(L, false);
					lua_pushliteral(L, "population_limit");
					lua_pushlstring(L, permanent_detail.data(), permanent_detail.size());
					lua_pushboolean(L, stops_scheduler);
					return 4;
				}
			} else {
				reject(L, context, failures, trace_index, "commit_rejected", "commit",
						failure);
			}
			lua_settop(L, row_base);
		}
		lua_settop(L, column_base);
	}

	const int summary_base = lua_gettop(L);
	std::string most_common;
	if (pushCoreFunction(L, "native_mob_spawn_context_dominant_rejection")) {
		lua_pushvalue(L, spawn_context_index);
		lua_pushvalue(L, failures);
		if (lua_pcall(L, 2, 1, 0) == 0 && lua_type(L, -1) == LUA_TSTRING)
			most_common = lua_tostring(L, -1);
	}
	lua_settop(L, summary_base);
	lua_settop(L, base);
	lua_pushboolean(L, false);
	if (most_common.empty())
		lua_pushliteral(L, "native_rejection_summary_unavailable");
	else
		lua_pushlstring(L, most_common.data(), most_common.size());
	if (permanent_detail.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, permanent_detail.data(), permanent_detail.size());
	lua_pushboolean(L, false);
	return 4;
}
