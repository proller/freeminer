// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_select.h"
#include "lua_api/fm_mob_spawn_scheduler_context.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <iomanip>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>

#include "constants.h"
#include "filesys.h"
#include "log.h"
#include "porting.h"
#include "server/fm_mob_limits.h"
#include "serverenvironment.h"

namespace
{
bool hasDefaultGameNodes(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_nodes");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, "default:dirt_with_grass");
	const bool has_grass = lua_istable(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, -1, "default:stone");
	const bool has_stone = lua_istable(L, -1);
	lua_pop(L, 2);
	return has_grass && has_stone;
}

void pruneUnavailableNativePrey(lua_State *L, int rule)
{
	lua_getfield(L, rule, "prey_species");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	const int source = lua_gettop(L);
	lua_newtable(L);
	const int filtered = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_native_mobs");
	lua_remove(L, -2);
	const int registered = lua_gettop(L);
	size_t output_count = 0;
	for (size_t i = 1; i <= lua_objlen(L, source); ++i) {
		lua_rawgeti(L, source, i);
		if (lua_type(L, -1) == LUA_TSTRING) {
			lua_pushvalue(L, -1);
			lua_gettable(L, registered);
			const bool available = lua_istable(L, -1);
			lua_pop(L, 1);
			if (available) {
				lua_pushvalue(L, -1);
				lua_rawseti(L, filtered, static_cast<int>(++output_count));
			}
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1); // registered definitions
	if (output_count == 0) {
		lua_pop(L, 1); // filtered list
		lua_pushnil(L);
		lua_setfield(L, rule, "prey_species");
		lua_pushnil(L);
		lua_setfield(L, rule, "prey_radius");
		lua_pushnil(L);
		lua_setfield(L, rule, "prey_min_count");
	} else {
		lua_setfield(L, rule, "prey_species");
	}
	lua_pop(L, 1); // original prey list
}

void registerNativeMobSpawnDefinitions(
		lua_State *L, int options, lua_CFunction register_spawn)
{
	// The mod supplies definition data; native registration owns validation and setup.
	if (!hasDefaultGameNodes(L))
		return;

	lua_getfield(L, options, "spawn_rules_path");
	if (lua_type(L, -1) != LUA_TSTRING)
		throw LuaError("initialize_native_mob_spawn: spawn_rules_path must be a string");
	const std::string path = lua_tostring(L, -1);
	lua_pop(L, 1);
	std::string json;
	if (!fs::ReadFile(path, json, true))
		throw LuaError(
				"initialize_native_mob_spawn: unable to read spawn rules: " + path);

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "parse_json");
	lua_remove(L, -2);
	lua_pushlstring(L, json.data(), json.size());
	if (lua_pcall(L, 1, 1, 0) != 0) {
		const char *error = lua_tostring(L, -1);
		const std::string message = error ? error : "invalid JSON";
		lua_pop(L, 1);
		throw LuaError("initialize_native_mob_spawn: " + message);
	}
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		throw LuaError(
				"initialize_native_mob_spawn: spawn rule file must contain a list");
	}
	const int definitions = lua_gettop(L);
	const size_t count = lua_objlen(L, definitions);
	if (count > 128)
		throw LuaError("initialize_native_mob_spawn: too many built-in spawn rules");
	for (size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, definitions, i);
		if (!lua_istable(L, -1))
			throw LuaError("initialize_native_mob_spawn: malformed spawn rule entry");
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "name");
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError(
					"initialize_native_mob_spawn: spawn rule name must be a string");
		lua_getfield(L, entry, "rule");
		if (!lua_istable(L, -1))
			throw LuaError("initialize_native_mob_spawn: spawn rule must be a table");
		pruneUnavailableNativePrey(L, lua_gettop(L));
		lua_pushcfunction(L, register_spawn);
		lua_insert(L, -3);
		lua_call(L, 2, 0);
		lua_pop(L, 1); // entry
	}
	lua_pop(L, 1); // definitions
}

void recordRejection(FmMobSpawnSchedulerContext &scheduler, std::string_view reason,
		std::string_view message)
{
	if (reason.empty() || message.empty())
		return;
	std::uint64_t &count = scheduler.rejections[std::string(reason)];
	if (count < static_cast<std::uint64_t>(std::numeric_limits<lua_Integer>::max()))
		++count;
	constexpr std::size_t max_recent = 12;
	if (scheduler.recent_rejections.size() == max_recent)
		scheduler.recent_rejections.pop_front();
	scheduler.recent_rejections.emplace_back(message);
}

void emitTraceSummary(lua_State *L, int trace, int position, bool block,
		const std::string &species, const std::string &reason, const std::string &detail)
{
	const int base = lua_gettop(L);
	lua_getfield(L, trace, "emit");
	if (!lua_isfunction(L, -1) || !lua_istable(L, position)) {
		lua_settop(L, base);
		return;
	}
	lua_createtable(L, 0, 5);
	lua_pushlstring(L, species.data(), species.size());
	lua_setfield(L, -2, "species");
	lua_pushlstring(L, reason.data(), reason.size());
	lua_setfield(L, -2, "reason");
	lua_pushstring(L, block ? "attempt_summary" : "candidate_selection");
	lua_setfield(L, -2, "gate");
	if (!detail.empty() || !block) {
		lua_pushstring(L, detail.empty() ? "no_candidate_block" : detail.c_str());
		lua_setfield(L, -2, "detail");
	}
	if (block) {
		lua_createtable(L, 0, 3);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, position, axis);
			const lua_Number coordinate = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_pushnumber(L, coordinate * MAP_BLOCKSIZE +
									  (axis[0] == 'y' ? MAP_BLOCKSIZE / 2 : 0));
			lua_setfield(L, -2, axis);
		}
	} else {
		lua_pushvalue(L, position);
	}
	lua_setfield(L, -2, "position");
	lua_pcall(L, 1, 0, 0);
	lua_settop(L, base);
}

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

bool pushNativeStorage(lua_State *L, int storage_index)
{
	lua_pushvalue(L, storage_index);
	if (!lua_isuserdata(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool readMarkerScanState(lua_State *L, lua_CFunction function, int storage_index,
		int &markers_index, int &retry_index, int &index_index, int &save_index)
{
	const int base = lua_gettop(L);
	lua_pushcfunction(L, function);
	if (!pushNativeStorage(L, storage_index)) {
		lua_settop(L, base);
		return false;
	}
	if (lua_pcall(L, 1, 4, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	markers_index = base + 1;
	retry_index = base + 2;
	index_index = base + 3;
	save_index = base + 4;
	return lua_istable(L, markers_index) && lua_isnumber(L, retry_index) &&
		   (lua_isnil(L, index_index) || lua_isuserdata(L, index_index)) &&
		   lua_isfunction(L, save_index);
}

bool readCooldownContext(
		lua_State *L, lua_CFunction function, int storage_index, int &cooldown_index)
{
	const int base = lua_gettop(L);
	lua_pushcfunction(L, function);
	if (!pushNativeStorage(L, storage_index)) {
		lua_settop(L, base);
		return false;
	}
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_isuserdata(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	cooldown_index = base + 1;
	return true;
}

bool markersLoaded(lua_State *L, lua_CFunction function, int storage_index)
{
	const int base = lua_gettop(L);
	bool loaded = false;
	lua_pushcfunction(L, function);
	if (pushNativeStorage(L, storage_index)) {
		if (lua_pcall(L, 1, 1, 0) == 0)
			loaded = lua_toboolean(L, -1);
	}
	lua_settop(L, base);
	return loaded;
}

bool callStorageBool(lua_State *L, lua_CFunction function, int native_index, bool &result)
{
	const int base = lua_gettop(L);
	lua_pushcfunction(L, function);
	lua_pushvalue(L, native_index);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	result = lua_toboolean(L, -1);
	lua_settop(L, base);
	return true;
}

bool callStorageBoolNow(
		lua_State *L, lua_CFunction function, int native_index, double now, bool &result)
{
	const int base = lua_gettop(L);
	lua_pushcfunction(L, function);
	lua_pushvalue(L, native_index);
	lua_pushnumber(L, now);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	result = lua_toboolean(L, -1);
	lua_settop(L, base);
	return true;
}

bool callStorageVoidNow(
		lua_State *L, lua_CFunction function, int native_index, double now)
{
	const int base = lua_gettop(L);
	lua_pushcfunction(L, function);
	lua_pushvalue(L, native_index);
	lua_pushnumber(L, now);
	const bool ok = lua_pcall(L, 2, 0, 0) == 0;
	lua_settop(L, base);
	return ok;
}

void setStateNumber(lua_State *L, int state_index, const char *field, lua_Number value)
{
	lua_pushnumber(L, value);
	lua_setfield(L, state_index, field);
}

void setStateInteger(lua_State *L, int state_index, const char *field, lua_Integer value)
{
	lua_pushinteger(L, value);
	lua_setfield(L, state_index, field);
}

lua_Number stateNumber(lua_State *L, int state_index, const char *field)
{
	lua_getfield(L, state_index, field);
	const lua_Number value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return std::isfinite(value) ? value : 0.0;
}

bool pushSpawnContext(lua_State *L, lua_CFunction refresh, lua_CFunction create,
		FmMobSpawnSchedulerContext &scheduler, int rule_context_index, int name_index,
		int players_index, int center_index, double band_width, int &context_index)
{
	std::size_t name_length = 0;
	const char *name_text = lua_tolstring(L, name_index, &name_length);
	if (!name_text)
		return false;
	const std::string name(name_text, name_length);
	const int base = lua_gettop(L);
	const auto cached = scheduler.spawn_context_refs.find(name);
	if (cached != scheduler.spawn_context_refs.end()) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, cached->second);
		if (lua_isuserdata(L, -1)) {
			const int cached_index = lua_gettop(L);
			lua_pushcfunction(L, refresh);
			{
				lua_pushvalue(L, cached_index);
				lua_pushvalue(L, players_index);
				if (lua_pcall(L, 2, 2, 0) == 0 && lua_toboolean(L, -2)) {
					lua_settop(L, cached_index);
					context_index = cached_index;
					return true;
				}
			}
			lua_settop(L, base);
		} else {
			lua_settop(L, base);
		}
		luaL_unref(L, LUA_REGISTRYINDEX, cached->second);
		scheduler.spawn_context_refs.erase(cached);
	}
	lua_pushcfunction(L, create);
	lua_pushvalue(L, rule_context_index);
	lua_pushvalue(L, name_index);
	lua_pushvalue(L, players_index);
	lua_pushvalue(L, center_index);
	lua_pushnumber(L, band_width);
	if (lua_pcall(L, 5, 2, 0) != 0 || !lua_isuserdata(L, -2)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, -2);
	scheduler.spawn_context_refs[name] = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pop(L, 1);
	context_index = lua_gettop(L);
	return true;
}

int nativeMobFinalizeNoop(lua_State *)
{
	return 0;
}
} // namespace

int ModApiFmMob::l_native_mob_spawn_scheduler_run_native_attempts(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	const lua_Integer attempts = luaL_checkinteger(L, 2);
	const lua_Integer probes = luaL_checkinteger(L, 3);
	const lua_Integer blocks = luaL_checkinteger(L, 4);
	if (!lua_istable(L, 5) || !lua_isuserdata(L, 6) || !lua_isuserdata(L, 7) ||
			!lua_isuserdata(L, 8) || !lua_isuserdata(L, 9) || !lua_isnumber(L, 11) ||
			!lua_isnumber(L, 12) || (!lua_isnil(L, 13) && !lua_istable(L, 13)) ||
			!lua_isnumber(L, 14) || !lua_istable(L, 15)) {
		lua_pushinteger(L, 0);
		lua_pushnumber(L, 0.0);
		return 2;
	}
	const int player_count = static_cast<int>(lua_objlen(L, 5));
	if (!scheduler || attempts < 1 || attempts > 16 || probes < 8 || probes > 512 ||
			blocks < 1 || blocks > 1024 || player_count <= 0 ||
			!fmMobSpawnRuleContextHasRules(L, 6)) {
		lua_pushinteger(L, 0);
		lua_pushnumber(L, 0.0);
		return 2;
	}
	const int player_positions_index = 5;
	const int rule_context_index = 6;
	const int block_context_index = 7;
	const int storage_index = 8;
	const int recent_context_index = 9;
	const int climate_index = 10;
	const double now = lua_tonumber(L, 11);
	const double cycle = lua_tonumber(L, 12);
	const int spawn_center_index = 13;
	const double band_width = lua_tonumber(L, 14);
	const int recent_state_index = 15;
	const bool traced = lua_istable(L, 16);

	scheduler->attempt_limit = attempts;
	scheduler->probe_limit = probes;
	scheduler->block_limit = blocks;
	scheduler->probes_used = 0;
	scheduler->block_checks = 0;
	scheduler->probe_exhausted = false;
	scheduler->block_budget_exhausted = false;
	scheduler->native_unavailable = false;

	const int base = lua_gettop(L);
	lua_Integer executed = 0;
	double evaluation_time_us = 0.0;
	bool stop_scheduler = false;
	while (executed < scheduler->attempt_limit && !stop_scheduler) {
		scheduler->player_cursor =
				scheduler->player_cursor % static_cast<std::size_t>(player_count) + 1;
		if (scheduler->attempts <
				static_cast<std::uint64_t>(std::numeric_limits<lua_Integer>::max()))
			++scheduler->attempts;
		++executed;

		const int choose_base = lua_gettop(L);
		lua_pushcfunction(L, l_native_mob_choose_spawn_rule);
		lua_pushvalue(L, rule_context_index);
		lua_pushnil(L);
		if (lua_pcall(L, 2, 5, 0) != 0) {
			lua_settop(L, choose_base);
			break;
		}
		if (lua_type(L, choose_base + 1) != LUA_TSTRING) {
			lua_settop(L, choose_base);
			continue;
		}
		std::size_t species_length = 0;
		const char *species_text = lua_tolstring(L, choose_base + 1, &species_length);
		const std::string species(species_text, species_length);
		const double cooldown = lua_tonumber(L, choose_base + 2);
		const double landmark = lua_tonumber(L, choose_base + 3);
		const lua_Integer group_min = lua_tointeger(L, choose_base + 4);
		const lua_Integer group_max = lua_tointeger(L, choose_base + 5);
		lua_settop(L, choose_base);

		int markers_index = 0, retry_index = 0, marker_index = 0, save_index = 0;
		int cooldown_index = 0;
		const int attempt_base = lua_gettop(L);
		if (!readMarkerScanState(L, l_native_mob_spawn_storage_marker_scan_state,
					storage_index, markers_index, retry_index, marker_index,
					save_index) ||
				!readCooldownContext(L, l_native_mob_spawn_storage_get_cooldown_context,
						storage_index, cooldown_index)) {
			lua_settop(L, attempt_base);
			scheduler->native_unavailable = true;
			std::string reason = "native_block_scan_unavailable";
			recordRejection(*scheduler, reason, species + ":" + reason);
			break;
		}

		// Select one candidate block through the compiled native scanner.
		const int select_base = lua_gettop(L);
		lua_pushcfunction(L, l_native_mob_select_spawn_block);
		lua_pushvalue(L, block_context_index);
		lua_pushvalue(L, player_positions_index);
		lua_pushnumber(L, cycle);
		lua_pushvalue(L, recent_context_index);
		lua_pushlstring(L, species.data(), species.size());
		lua_pushvalue(L, 1);
		lua_pushnumber(L, landmark);
		lua_pushvalue(L, cooldown_index);
		lua_pushvalue(L, markers_index);
		lua_pushnumber(L, now);
		lua_pushvalue(L, retry_index);
		lua_pushvalue(L, marker_index);
		lua_pushvalue(L, save_index);
		if (lua_pcall(L, 13, 6, 0) != 0) {
			lua_settop(L, attempt_base);
			scheduler->native_unavailable = true;
			std::string reason = "native_block_scan_unavailable";
			recordRejection(*scheduler, reason, species + ":" + reason);
			break;
		}
		const int select_result = select_base + 1;
		const bool has_block = lua_istable(L, select_result);
		std::string reason;
		std::string population_detail;
		if (!has_block) {
			if (lua_type(L, select_result + 5) == LUA_TSTRING)
				reason = lua_tostring(L, select_result + 5);
			if (reason.empty())
				reason = "no_candidate_block";
		}
		if (lua_isnumber(L, select_result + 4)) {
			lua_pushinteger(L, lua_tointeger(L, select_result + 4));
			lua_setfield(L, recent_state_index, "region_blocks");
		}
		if (!has_block) {
			if (traced) {
				lua_rawgeti(L, player_positions_index,
						static_cast<int>(scheduler->player_cursor));
				emitTraceSummary(L, 16, lua_gettop(L), false, species, reason, {});
				lua_pop(L, 1);
			}
			lua_settop(L, attempt_base);
			recordRejection(*scheduler, reason, species + ":" + reason);
			continue;
		}
		const int block_index = select_result;
		int spawned_group = 0;
		int selected_group_size = 0;
		bool marker_started = false;
		bool marker_finished = false;
		bool transaction_handled = false;

		const int begin_base = lua_gettop(L);
		lua_pushcfunction(L, l_native_mob_spawn_begin_group);
		lua_pushvalue(L, storage_index);
		lua_pushvalue(L, rule_context_index);
		lua_pushlstring(L, species.data(), species.size());
		lua_pushvalue(L, select_result + 2);
		lua_pushnumber(L, cooldown);
		lua_pushnumber(L, now);
		lua_pushnumber(L, landmark);
		lua_pushvalue(L, select_result + 3);
		lua_pushboolean(L, false);
		lua_pushinteger(L, group_min);
		lua_pushinteger(L, group_max);
		if (lua_pcall(L, 11, 3, 0) != 0) {
			lua_settop(L, attempt_base);
			break;
		}
		const bool begun = lua_toboolean(L, begin_base + 1);
		if (begun) {
			marker_started = true;
			const double start_us = static_cast<double>(porting::getTimeUs());
			lua_pushlstring(L, species.data(), species.size());
			const int species_index = lua_gettop(L);
			int spawn_context_index = 0;
			bool context_ok = pushSpawnContext(L, l_native_mob_spawn_context_refresh,
					l_native_mob_spawn_context_from_rule_context, *scheduler,
					rule_context_index, species_index, player_positions_index,
					spawn_center_index, band_width, spawn_context_index);
			// pushSpawnContext appends, so re-read the block transaction below the
			// new context value.
			const int transaction_index = begin_base + 3;
			if (context_ok) {
				const int group_base = lua_gettop(L);
				if (traced) {
					const auto selected = fmMobSelectSpawnGroupSize(
							L, rule_context_index, species_index);
					if (!selected ||
							!fmMobPushSpawnRule(L, rule_context_index, species_index)) {
						context_ok = false;
					} else {
						const int rule_index = lua_gettop(L);
						lua_pushvalue(L, storage_index);
						const int native_storage = lua_gettop(L);
						lua_pushcfunction(L, l_native_mob_spawn_trace_group_transaction);
						{
							for (int index :
									{select_result + 1, species_index, block_index,
											climate_index, 1, transaction_index})
								lua_pushvalue(L, index);
							lua_pushnil(L);
							lua_pushvalue(L, spawn_context_index);
							lua_pushboolean(L, false);
							lua_pushvalue(L, rule_index);
							lua_pushvalue(L, 16);
							lua_pushinteger(L, *selected);
							for (int index : {player_positions_index, native_storage,
										 storage_index, recent_context_index,
										 select_result + 3})
								lua_pushvalue(L, index);
							lua_pushnumber(L, cycle);
							lua_pushvalue(L, select_result + 2);
							lua_pushnumber(L, cooldown);
							lua_pushnumber(L, now);
							if (lua_pcall(L, 21, 6, 0) != 0) {
								context_ok = false;
							} else {
								lua_remove(L, native_storage);
								lua_remove(L, rule_index);
								lua_pushinteger(L, *selected);
								lua_insert(L, group_base + 5);
							}
						}
					}
				} else {
					lua_pushcfunction(L, l_native_mob_spawn_attempt_group);
					lua_pushvalue(L, select_result + 1);
					lua_pushvalue(L, block_index);
					lua_pushlstring(L, species.data(), species.size());
					lua_pushnil(L);
					lua_pushvalue(L, spawn_context_index);
					lua_pushvalue(L, climate_index);
					lua_pushvalue(L, 1);
					lua_pushinteger(L, 0);
					lua_pushvalue(L, transaction_index);
					lua_pushnil(L);
					lua_pushvalue(L, player_positions_index);
					lua_pushvalue(L, rule_context_index);
					lua_pushvalue(L, storage_index);
					lua_pushvalue(L, recent_context_index);
					lua_pushvalue(L, select_result + 3);
					lua_pushnumber(L, cycle);
					lua_pushvalue(L, select_result + 2);
					lua_pushnumber(L, cooldown);
					lua_pushnumber(L, now);
					if (lua_pcall(L, 19, 7, 0) != 0) {
						lua_settop(L, group_base);
						context_ok = false;
					}
				}
				if (context_ok) {
					const int result = group_base + 1;
					const lua_Number spawned_number = lua_tonumber(L, result);
					const lua_Number selected_number = lua_tonumber(L, result + 4);
					const bool valid_result =
							lua_isnumber(L, result) && std::isfinite(spawned_number) &&
							spawned_number >= 0 && spawned_number <= 16 &&
							std::floor(spawned_number) == spawned_number &&
							lua_isnumber(L, result + 4) &&
							std::isfinite(selected_number) && selected_number >= 1 &&
							selected_number <= 16 &&
							std::floor(selected_number) == selected_number &&
							spawned_number <= selected_number &&
							(lua_isnil(L, result + 1) ||
									lua_type(L, result + 1) == LUA_TSTRING) &&
							(lua_isnil(L, result + 2) ||
									lua_type(L, result + 2) == LUA_TSTRING) &&
							lua_isboolean(L, result + 3) &&
							(lua_isnil(L, result + 5) || lua_isboolean(L, result + 5)) &&
							(lua_isnil(L, result + 6) || lua_isboolean(L, result + 6));
					if (!valid_result) {
						reason = "native_spawn_attempt_unavailable";
					} else {
						spawned_group = static_cast<int>(spawned_number);
						if (lua_type(L, result + 1) == LUA_TSTRING)
							reason = lua_tostring(L, result + 1);
						if (lua_type(L, result + 2) == LUA_TSTRING)
							population_detail = lua_tostring(L, result + 2);
						selected_group_size = static_cast<int>(selected_number);
						transaction_handled = lua_toboolean(L, result + 5);
						marker_finished = lua_toboolean(L, result + 6);
						stop_scheduler = lua_toboolean(L, result + 3);
					}
				}
				lua_settop(L, group_base);
			}
			evaluation_time_us += static_cast<double>(porting::getTimeUs()) - start_us;
			if (!context_ok) {
				reason = "native_spawn_context_unavailable";
			}
		} else {
			reason = "spawn_marker_storage";
		}
		lua_settop(L, begin_base);

		if (spawned_group > 0) {
			if (!transaction_handled) {
				const int commit_base = lua_gettop(L);
				lua_pushcfunction(L, l_native_mob_spawn_commit_group);
				{
					lua_pushvalue(L, storage_index);
					lua_pushvalue(L, recent_context_index);
					lua_pushvalue(L, select_result + 3);
					lua_pushnumber(L, cycle);
					lua_pushlstring(L, species.data(), species.size());
					lua_pushvalue(L, select_result + 2);
					lua_pushnumber(L, cooldown);
					lua_pushnumber(L, now);
					if (lua_pcall(L, 8, 1, 0) == 0)
						marker_finished = lua_toboolean(L, -1);
					else
						marker_finished = false;
				}
				lua_settop(L, commit_base);
			}
			if (marker_finished) {
				const auto maximum = static_cast<std::uint64_t>(
						std::numeric_limits<lua_Integer>::max());
				if (scheduler->successes < maximum)
					++scheduler->successes;
				const auto spawned = static_cast<std::uint64_t>(spawned_group);
				scheduler->mob_count = spawned > maximum - scheduler->mob_count
											   ? maximum
											   : scheduler->mob_count + spawned;
				if (spawned_group < selected_group_size) {
					std::string message = species + ":group_shortfall:" + reason;
					if (!population_detail.empty())
						message += ":" + population_detail;
					recordRejection(*scheduler, reason, message);
				}
			} else {
				reason = "spawn_marker_commit";
				recordRejection(*scheduler, reason, species + ":" + reason);
			}
		} else {
			if (traced)
				emitTraceSummary(
						L, 16, block_index, true, species, reason, population_detail);
			if (!transaction_handled) {
				const int abort_base = lua_gettop(L);
				lua_pushcfunction(L, l_native_mob_spawn_abort_group);
				{
					lua_pushvalue(L, storage_index);
					lua_pushvalue(L, recent_context_index);
					lua_pushvalue(L, select_result + 3);
					lua_pushnumber(L, cycle);
					lua_pushboolean(L, true);
					lua_pushboolean(L, marker_started);
					if (lua_pcall(L, 6, 1, 0) != 0 || !lua_toboolean(L, -1)) {
						reason = "spawn_marker_abort";
						stop_scheduler = true;
					}
				}
				lua_settop(L, abort_base);
			}
			std::string message = species + ":" + reason;
			if (!population_detail.empty())
				message += ":" + population_detail;
			recordRejection(*scheduler, reason, message);
		}
		lua_settop(L, attempt_base);
		if (reason == "cycle_probe_budget")
			stop_scheduler = true;
		if (!markersLoaded(L, l_native_mob_spawn_storage_markers_loaded, storage_index))
			stop_scheduler = true;
		if (scheduler->probe_exhausted || scheduler->block_budget_exhausted ||
				scheduler->native_unavailable)
			stop_scheduler = true;
	}
	lua_settop(L, base);
	lua_pushinteger(L, executed);
	lua_pushnumber(L, evaluation_time_us);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_register(lua_State *L)
{
	if (!testFmMobSpawnSchedulerContext(L, 1) || !lua_istable(L, 2) ||
			!pushCoreFunction(L, "register_native_periodic_step")) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushnumber(L, 10.0);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(
			L,
			[](lua_State *state) -> int {
				const int deps = lua_upvalueindex(2);
				const double dtime = luaL_checknumber(state, 1);
				lua_getfield(state, deps, "spawn_storage");

				lua_pushcfunction(state, l_native_mob_spawn_storage_enabled);
				lua_insert(state, -2);
				if (lua_pcall(state, 1, 1, 0) != 0)
					return lua_error(state);
				const bool enabled = lua_toboolean(state, -1);
				lua_pop(state, 1);
				lua_getfield(state, deps, "spawn_rejection_trace");
				const int trace = lua_gettop(state);
				lua_getfield(state, trace, "enabled");
				if (lua_pcall(state, 0, 1, 0) != 0)
					return lua_error(state);
				const bool traced = lua_toboolean(state, -1);
				lua_pop(state, 1);
				lua_pushcfunction(state, l_native_mob_spawn_scheduler_run_cycle);
				lua_pushvalue(state, lua_upvalueindex(1));
				lua_pushnumber(state, dtime);
				lua_pushboolean(state, true);
				for (const char *field :
						{"spawn_rule_context", "spawn_storage", "spawn_block_context",
								"spawn_center", "progression_band_width", "recent_state"})
					lua_getfield(state, deps, field);
				lua_pushboolean(state, enabled);
				lua_getfield(state, deps, "state");
				if (traced)
					lua_pushvalue(state, trace);
				else
					lua_pushnil(state);
				if (lua_pcall(state, 12, 0, 0) != 0)
					return lua_error(state);
				return 0;
			},
			2);
	lua_pushnumber(L, 1.0);
	if (lua_pcall(L, 3, 1, 0) != 0)
		return lua_error(L);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_run_cycle(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	const double dtime = luaL_checknumber(L, 2);
	const bool native_periodic = lua_toboolean(L, 3);
	const bool natural_enabled = lua_toboolean(L, 10);
	if (!scheduler || !std::isfinite(dtime) || dtime < 0.0 || !natural_enabled ||
			!lua_isuserdata(L, 4) || !lua_isuserdata(L, 5) || !lua_isuserdata(L, 6) ||
			(!lua_isnil(L, 7) && !lua_istable(L, 7)) || !lua_isnumber(L, 8) ||
			!lua_istable(L, 9) || !lua_istable(L, 11) ||
			!fmMobSpawnRuleContextHasRules(L, 4))
		return 0;
	const int base = lua_gettop(L);
	const int storage_index = 5;
	const int recent_state_index = 9;
	const int state_index = 11;
	auto finish = [&]() -> int {
		lua_settop(L, base);
		return 0;
	};

	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env)
		return finish();
	const double now = env->getGameTime();
	if (!pushNativeStorage(L, storage_index))
		return finish();
	const int native_storage = lua_gettop(L);

	bool ok = false;
	if (!callStorageBoolNow(L, l_native_mob_spawn_storage_ensure_cooldowns,
				native_storage, now, ok) ||
			!ok)
		return finish();
	if (!callStorageBoolNow(
				L, l_native_mob_spawn_storage_ensure_markers, native_storage, now, ok) ||
			!ok)
		return finish();
	if (!callStorageVoidNow(
				L, l_native_mob_spawn_storage_prune_markers, native_storage, now))
		return finish();
	if (!callStorageBool(
				L, l_native_mob_spawn_storage_markers_loaded, native_storage, ok) ||
			!ok)
		return finish();

	if (native_periodic) {
		scheduler->elapsed = 0.0;
	} else {
		scheduler->elapsed += std::min(dtime, 1.0);
		if (!std::isfinite(scheduler->elapsed))
			scheduler->elapsed = 0.0;
	}
	setStateNumber(L, state_index, "elapsed", scheduler->elapsed);
	if (!native_periodic && scheduler->elapsed < 10.0)
		return finish();
	if (!native_periodic)
		scheduler->elapsed = std::fmod(scheduler->elapsed, 10.0);
	setStateNumber(L, state_index, "elapsed", scheduler->elapsed);

	const auto maximum_cycle =
			static_cast<std::uint64_t>(std::numeric_limits<lua_Integer>::max());
	if (scheduler->cycle < maximum_cycle)
		++scheduler->cycle;
	const auto cycle = static_cast<lua_Integer>(scheduler->cycle);
	setStateInteger(L, state_index, "cycle", cycle);

	callStorageBoolNow(
			L, l_native_mob_spawn_storage_prune_cooldowns, native_storage, now, ok);

	{
		const int recent_base = lua_gettop(L);
		lua_getfield(L, recent_state_index, "native_context");
		if (!lua_isuserdata(L, -1)) {
			lua_settop(L, recent_base);
			recordRejection(*scheduler, "scheduler_unavailable",
					"scheduler:recent_context_unavailable");
			return finish();
		}
		const int recent_context = lua_gettop(L);
		lua_pushcfunction(L, l_native_mob_recent_spawn_prune);
		{
			lua_pushvalue(L, recent_context);
			lua_pushinteger(L, cycle);
			lua_pcall(L, 2, 1, 0);
		}
		lua_settop(L, recent_base);
	}
	lua_getfield(L, recent_state_index, "native_context");
	const int recent_context_index = lua_gettop(L);

	{
		const int player_base = lua_gettop(L);
		lua_pushcfunction(L, l_get_native_mob_player_positions);
		if (lua_pcall(L, 0, 1, 0) != 0 || !lua_istable(L, -1) || lua_objlen(L, -1) == 0) {
			lua_settop(L, player_base);
			recordRejection(
					*scheduler, "player_unavailable", "scheduler:player_unavailable");
			return finish();
		}
	}
	const int players_index = lua_gettop(L);

	lua_Integer attempt_budget = 0, probe_limit = 0, block_limit = 0;
	{
		const int limits_base = lua_gettop(L);
		lua_pushcfunction(L, l_native_mob_spawn_cycle_limits);
		if (lua_pcall(L, 0, 3, 0) == 0 && lua_isnumber(L, -3) && lua_isnumber(L, -2) &&
				lua_isnumber(L, -1)) {
			attempt_budget = lua_tointeger(L, -3);
			probe_limit = lua_tointeger(L, -2);
			block_limit = lua_tointeger(L, -1);
		}
		lua_settop(L, limits_base);
	}
	if (attempt_budget < 1 || probe_limit < 8 || block_limit < 1) {
		recordRejection(
				*scheduler, "scheduler_unavailable", "scheduler:scheduler_unavailable");
		return finish();
	}

	{
		const int climate_base = lua_gettop(L);
		bool has_climate = false;
		lua_pushcfunction(L, l_native_mob_spawn_climate_context);
		if (lua_pcall(L, 0, 1, 0) == 0 && !lua_isnil(L, -1))
			has_climate = true;
		if (!has_climate) {
			lua_settop(L, climate_base);
			lua_newtable(L);
		}
		const int climate_index = lua_gettop(L);

		const double cycle_started_us = static_cast<double>(porting::getTimeUs());
		bool executed_ok = false;
		lua_Integer executed = 0;
		lua_Number evaluation_time_us = 0.0;
		const int attempts_base = lua_gettop(L);
		{
			lua_pushcfunction(L, l_native_mob_spawn_scheduler_run_native_attempts);
			lua_pushvalue(L, 1);
			lua_pushinteger(L, attempt_budget);
			lua_pushinteger(L, probe_limit);
			lua_pushinteger(L, block_limit);
			lua_pushvalue(L, players_index);
			lua_pushvalue(L, 4);
			lua_pushvalue(L, 6);
			lua_pushvalue(L, storage_index);
			lua_pushvalue(L, recent_context_index);
			lua_pushvalue(L, climate_index);
			lua_pushnumber(L, now);
			lua_pushinteger(L, cycle);
			lua_pushvalue(L, 7);
			lua_pushnumber(L, lua_tonumber(L, 8));
			lua_pushvalue(L, recent_state_index);
			if (lua_istable(L, 12))
				lua_pushvalue(L, 12);
			else
				lua_pushnil(L);
			if (lua_pcall(L, 16, 2, 0) == 0 && lua_isnumber(L, -2) &&
					lua_isnumber(L, -1)) {
				executed = lua_tointeger(L, -2);
				evaluation_time_us = lua_tonumber(L, -1);
				executed_ok = true;
			}
		}
		lua_settop(L, attempts_base);
		const double cycle_time_ms =
				(static_cast<double>(porting::getTimeUs()) - cycle_started_us) / 1000.0;
		if (!executed_ok) {
			recordRejection(*scheduler, "scheduler_unavailable",
					"scheduler:native_attempt_loop_unavailable");
		}
		(void)executed;
		const lua_Number evaluation_ms = evaluation_time_us / 1000.0;
		const lua_Number previous_cycle_max =
				stateNumber(L, state_index, "cycle_time_max_ms");
		const lua_Number previous_evaluation_max =
				stateNumber(L, state_index, "evaluation_time_max_ms");
		setStateNumber(L, state_index, "cycle_time_ms", cycle_time_ms);
		setStateNumber(L, state_index, "cycle_time_max_ms",
				std::max(previous_cycle_max, cycle_time_ms));
		setStateNumber(L, state_index, "evaluation_time_ms", evaluation_ms);
		setStateNumber(L, state_index, "evaluation_time_max_ms",
				std::max(previous_evaluation_max, evaluation_ms));
		lua_settop(L, climate_base);
	}

	{
		const int finish_base = lua_gettop(L);
		lua_pushcfunction(L, l_native_mob_spawn_scheduler_finish_cycle);
		lua_pushvalue(L, 1);
		if (lua_pcall(L, 1, 9, 0) == 0 && lua_isnumber(L, -9)) {
			setStateInteger(L, state_index, "attempts", lua_tointeger(L, -9));
			setStateInteger(L, state_index, "successes", lua_tointeger(L, -8));
			setStateInteger(L, state_index, "mob_count", lua_tointeger(L, -7));
			setStateInteger(
					L, state_index, "probe_columns_last_cycle", lua_tointeger(L, -6));
			setStateInteger(
					L, state_index, "probe_limit_last_cycle", lua_tointeger(L, -5));
			setStateInteger(
					L, state_index, "block_checks_last_cycle", lua_tointeger(L, -4));
			setStateInteger(
					L, state_index, "block_limit_last_cycle", lua_tointeger(L, -3));
			setStateInteger(
					L, state_index, "probe_budget_exhaustions", lua_tointeger(L, -2));
			setStateInteger(
					L, state_index, "block_budget_exhaustions", lua_tointeger(L, -1));
		}
		lua_settop(L, finish_base);
	}
	return finish();
}

int ModApiFmMob::l_native_mob_spawn_status_tables(lua_State *L)
{
	lua_createtable(L, 0, 16);
	const int state = lua_gettop(L);
	for (const char *field : {"elapsed", "attempts", "successes", "mob_count", "cycle",
				 "probe_columns_last_cycle", "probe_limit_last_cycle",
				 "probe_budget_exhaustions", "block_checks_last_cycle",
				 "block_limit_last_cycle", "block_budget_exhaustions", "cycle_time_ms",
				 "cycle_time_max_ms", "evaluation_time_ms", "evaluation_time_max_ms"})
		setStateInteger(L, state, field, 0);
	lua_createtable(L, 0, 3);
	const int recent = lua_gettop(L);
	setStateInteger(L, recent, "region_blocks", 0);
	setStateInteger(L, recent, "region_block_limit", 0);
	lua_pushcfunction(L, l_native_mob_recent_spawn_context);
	lua_pushinteger(L, 4096);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	lua_setfield(L, recent, "native_context");
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_status_markers(lua_State *L)
{
	lua_pushcfunction(L, l_native_mob_spawn_storage_markers_loaded);
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_pushliteral(L, "markers=unloaded");
		return 1;
	}
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_mob_spawn_marker_counts);
	lua_pushcfunction(L, l_native_mob_spawn_storage_get_markers);
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1) || lua_pcall(L, 1, 2, 0) != 0 ||
			!lua_isnumber(L, -2) || !lua_isnumber(L, -1)) {
		lua_pushliteral(L, "markers=unavailable");
		return 1;
	}
	const std::string result = "markers=pending:" + std::to_string(lua_tointeger(L, -2)) +
							   ",active:" + std::to_string(lua_tointeger(L, -1));
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_status_budget(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	auto count = [L](const char *name, int index = 1) {
		lua_getfield(L, index, name);
		const auto result = lua_tointeger(L, -1);
		lua_pop(L, 1);
		return result;
	};
	std::ostringstream out;
	out << "blocks=" << count("block_checks_last_cycle") << '/'
		<< count("block_limit_last_cycle")
		<< " block_budget_exhaustions=" << count("block_budget_exhaustions")
		<< " probes=" << count("probe_columns_last_cycle") << '/'
		<< count("probe_limit_last_cycle")
		<< " probe_budget_exhaustions=" << count("probe_budget_exhaustions")
		<< " regions=" << count("region_blocks", 2) << '/'
		<< count("region_block_limit", 2) << std::fixed << std::setprecision(2)
		<< " spawn_ms=" << stateNumber(L, 1, "cycle_time_ms") << '/'
		<< stateNumber(L, 1, "cycle_time_max_ms")
		<< " eval_ms=" << stateNumber(L, 1, "evaluation_time_ms") << '/'
		<< stateNumber(L, 1, "evaluation_time_max_ms");
	const std::string result = out.str();
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_initialize_native_mob_spawn(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	registerNativeMobSpawnDefinitions(L, 1, l_register_native_mob_spawn);
	lua_pushcfunction(L, l_register_native_mob_finalize);
	lua_pushcfunction(L, nativeMobFinalizeNoop);
	lua_call(L, 1, 0);
	lua_pushcfunction(L, l_initialize_native_mob_tracks);
	lua_getfield(L, 1, "snow_texture");
	lua_getfield(L, 1, "den_texture");
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1))
		return luaL_error(L, "native mob track registration failed");
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_mob_spawn_rule_context);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_spawn_order");
	lua_remove(L, -2);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_native_mob_spawns");
	lua_remove(L, -2);
	lua_call(L, 2, 1);
	const int rules = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_spawn_storage_context);
	lua_getfield(L, 1, "mob_storage");
	lua_pushnumber(L, fm_mob_limits::max_position_nodes);
	lua_pushnumber(L, std::ceil(fm_mob_limits::max_position_nodes / MAP_BLOCKSIZE));
	lua_call(L, 3, 1);
	const int storage = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_spawn_storage_register);
	lua_pushvalue(L, storage);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1))
		return luaL_error(L, "native mob storage registration failed");
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_mob_spawn_storage_register_retirement);
	lua_pushvalue(L, storage);
	lua_pushvalue(L, rules);
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1))
		return luaL_error(L, "native landmark retirement registration failed");
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_mob_spawn_runtime);
	lua_createtable(L, 0, 6);
	lua_pushvalue(L, rules);
	lua_setfield(L, -2, "spawn_rule_context");
	lua_pushvalue(L, storage);
	lua_setfield(L, -2, "spawn_storage");
	lua_pushcfunction(L, l_native_mob_spawn_trace);
	lua_call(L, 0, 1);
	lua_setfield(L, -2, "spawn_rejection_trace");
	lua_pushcfunction(L, l_native_mob_spawn_block_context_from_rules);
	lua_pushvalue(L, rules);
	lua_pushinteger(L, MAP_BLOCKSIZE);
	lua_call(L, 2, 1);
	lua_setfield(L, -2, "spawn_block_context");
	lua_pushcfunction(L, l_native_mob_progression_config);
	lua_call(L, 0, 4);
	lua_pop(L, 2);
	lua_setfield(L, -3, "progression_band_width");
	lua_setfield(L, -2, "spawn_center");
	lua_call(L, 1, 1);
	const int scheduler = lua_gettop(L);
	lua_pushcfunction(L, l_register_native_mob_info_command);
	lua_pushvalue(L, scheduler);
	lua_call(L, 1, 0);
	lua_pushcfunction(L, l_register_native_mob_recovery_commands);
	lua_pushvalue(L, storage);
	lua_call(L, 1, 0);
	lua_pushvalue(L, storage);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_runtime(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushcfunction(L, l_native_mob_spawn_status_tables);
	lua_call(L, 0, 2);
	const int state = lua_gettop(L) - 1;
	const int recent = lua_gettop(L);
	lua_pushvalue(L, state);
	lua_setfield(L, 1, "state");
	lua_pushvalue(L, recent);
	lua_setfield(L, 1, "recent_state");
	lua_pushcfunction(L, l_native_mob_spawn_scheduler_context);
	lua_call(L, 0, 1);
	const int scheduler = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_spawn_scheduler_register);
	lua_pushvalue(L, scheduler);
	lua_pushvalue(L, 1);
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1))
		return luaL_error(L, "native mob spawn scheduler registration failed");
	lua_pop(L, 1);
	lua_createtable(L, 0, 7);
	const int result = lua_gettop(L);
	for (const auto &field : {std::pair{"get_successes", "successes"},
				 std::pair{"get_attempts", "attempts"},
				 std::pair{"get_mob_count", "mob_count"}}) {
		lua_pushvalue(L, state);
		lua_pushstring(L, field.second);
		lua_pushcclosure(
				L,
				[](lua_State *state) -> int {
					lua_getfield(state, lua_upvalueindex(1),
							lua_tostring(state, lua_upvalueindex(2)));
					return 1;
				},
				2);
		lua_setfield(L, result, field.first);
	}
	lua_pushvalue(L, scheduler);
	lua_pushcclosure(
			L,
			[](lua_State *state) -> int {
				lua_settop(state, 0);
				lua_pushvalue(state, lua_upvalueindex(1));
				return l_native_mob_spawn_scheduler_rejection_snapshot(state);
			},
			1);
	lua_pushvalue(L, -1);
	lua_setfield(L, result, "summarize_rejections");
	lua_setfield(L, result, "get_rejection_snapshot");
	lua_getfield(L, 1, "spawn_storage");
	lua_pushcclosure(
			L,
			[](lua_State *state) -> int {
				lua_settop(state, 0);
				lua_pushvalue(state, lua_upvalueindex(1));
				return l_native_mob_spawn_status_markers(state);
			},
			1);
	lua_setfield(L, result, "summarize_markers");
	lua_pushvalue(L, state);
	lua_pushvalue(L, recent);
	lua_pushcclosure(
			L,
			[](lua_State *state) -> int {
				lua_settop(state, 0);
				lua_pushvalue(state, lua_upvalueindex(1));
				lua_pushvalue(state, lua_upvalueindex(2));
				return l_native_mob_spawn_status_budget(state);
			},
			2);
	lua_setfield(L, result, "summarize_probe_budget");
	return 1;
}
