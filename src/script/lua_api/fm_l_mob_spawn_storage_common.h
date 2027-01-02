#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_select.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <new>
#include <string>
#include <string_view>

#include "log.h"
#include "settings.h"
#include "server/fm_mob_limits.h"

namespace
{
constexpr const char *FM_MOB_SPAWN_STORAGE_METATABLE =
		"freeminer.native_mob_spawn_storage";
constexpr double FM_MOB_SPAWN_MARKER_RETRY_SECONDS = 30.0;
constexpr lua_Integer FM_MOB_SPAWN_COOLDOWN_CAPACITY = 4096;
constexpr std::size_t FM_MOB_SPAWN_STORAGE_MAX_BYTES = 1048576;

struct FmMobSpawnStorageContext
{
	lua_State *L = nullptr;
	int storage_ref = LUA_NOREF;
	int markers_ref = LUA_NOREF;
	int index_ref = LUA_NOREF;
	int cooldown_ref = LUA_NOREF;
	bool cooldowns_loaded = false;
	bool cooldown_load_warned = false;
	bool cooldown_save_warned = false;
	std::string cooldown_recovery_raw;
	double cooldown_load_retry_elapsed = 5.0;
	bool markers_loaded = false;
	bool marker_load_warned = false;
	bool marker_scan_warned = false;
	double marker_load_retry_elapsed = 5.0;
	std::string marker_recovery_raw;
	bool marker_recovery_ready = false;
	lua_Integer marker_recovery_accepted = 0;
	double position_limit = 0.0;
	double mapblock_limit = 0.0;
};

void unref(lua_State *L, int &ref)
{
	if (ref != LUA_NOREF) {
		luaL_unref(L, LUA_REGISTRYINDEX, ref);
		ref = LUA_NOREF;
	}
}

FmMobSpawnStorageContext *testContext(lua_State *L, int index)
{
	return static_cast<FmMobSpawnStorageContext *>(
			luaL_testudata(L, index, FM_MOB_SPAWN_STORAGE_METATABLE));
}

void pushRef(lua_State *L, int ref)
{
	if (ref == LUA_NOREF)
		lua_pushnil(L);
	else
		lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
}

void assignRef(lua_State *L, int &ref, int index)
{
	unref(L, ref);
	lua_pushvalue(L, index);
	ref = luaL_ref(L, LUA_REGISTRYINDEX);
}

bool validGametime(double now)
{
	return std::isfinite(now);
}

bool readGametime(lua_State *L, double &now)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "get_gametime");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	if (lua_pcall(L, 0, 1, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	now = lua_tonumber(L, -1);
	lua_settop(L, base);
	return validGametime(now);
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

bool readBlockAxes(
		lua_State *L, int index, lua_Integer &x, lua_Integer &y, lua_Integer &z)
{
	if (!lua_istable(L, index))
		return false;
	const char *fields[] = {"x", "y", "z"};
	lua_Integer *values[] = {&x, &y, &z};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, index, fields[i]);
		const lua_Number number = lua_tonumber(L, -1);
		const long double wide = number;
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(number) &&
				std::floor(number) == number &&
				wide >= static_cast<long double>(
								std::numeric_limits<lua_Integer>::min()) &&
				wide <= static_cast<long double>(std::numeric_limits<lua_Integer>::max());
		if (valid)
			*values[i] = static_cast<lua_Integer>(number);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

bool blockKey(lua_State *L, int index, std::string &key)
{
	lua_Integer x = 0, y = 0, z = 0;
	if (!readBlockAxes(L, index, x, y, z))
		return false;
	key = std::to_string(static_cast<long long>(x)) + ":" +
		  std::to_string(static_cast<long long>(y)) + ":" +
		  std::to_string(static_cast<long long>(z));
	return true;
}

bool spawnKey(
		lua_State *L, int species_index, int block_index, int key_index, std::string &key)
{
	if (key_index > 0 && !lua_isnoneornil(L, key_index)) {
		if (lua_type(L, key_index) != LUA_TSTRING)
			return false;
		std::size_t length = 0;
		const char *text = lua_tolstring(L, key_index, &length);
		key.assign(text, length);
		return true;
	}
	if (lua_type(L, species_index) != LUA_TSTRING)
		return false;
	std::size_t species_length = 0;
	const char *species = lua_tolstring(L, species_index, &species_length);
	std::string block;
	if (!blockKey(L, block_index, block))
		return false;
	key.assign(species, species_length);
	key.push_back('@');
	key += block;
	return true;
}

bool readStorageString(lua_State *L, FmMobSpawnStorageContext &context,
		const std::string &key, std::string &value)
{
	const int base = lua_gettop(L);
	pushRef(L, context.storage_ref);
	if (lua_isnoneornil(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	const int storage = lua_gettop(L);
	lua_getfield(L, storage, "get_string");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, storage);
	lua_pushlstring(L, key.data(), key.size());
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return false;
	}
	std::size_t length = 0;
	const char *text = lua_tolstring(L, -1, &length);
	value.assign(text, length);
	lua_settop(L, base);
	return true;
}

bool writeStorageString(lua_State *L, FmMobSpawnStorageContext &context,
		const std::string &key, const std::string &value)
{
	const int base = lua_gettop(L);
	pushRef(L, context.storage_ref);
	if (lua_isnoneornil(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	const int storage = lua_gettop(L);
	lua_getfield(L, storage, "set_string");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, storage);
	lua_pushlstring(L, key.data(), key.size());
	lua_pushlstring(L, value.data(), value.size());
	const bool call_ok = lua_pcall(L, 3, 1, 0) == 0;
	const bool accepted = call_ok && !(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
	lua_settop(L, base);
	return accepted;
}

void rebuildIndex(lua_State *L, FmMobSpawnStorageContext &context)
{
	unref(L, context.index_ref);
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_marker_index")) {
		lua_settop(L, base);
		return;
	}
	pushRef(L, context.markers_ref);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return;
	}
	if (lua_pcall(L, 1, 1, 0) == 0 && lua_isuserdata(L, -1))
		context.index_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_settop(L, base);
}

bool saveMarkers(lua_State *L, FmMobSpawnStorageContext &context,
		std::string *failure_out = nullptr)
{
	if (!context.markers_loaded) {
		if (failure_out)
			*failure_out = "storage_unverified";
		return false;
	}
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_marker_save_verified")) {
		lua_settop(L, base);
		if (failure_out)
			*failure_out = "storage_unverified";
		return false;
	}
	pushRef(L, context.storage_ref);
	pushRef(L, context.markers_ref);
	if (lua_pcall(L, 2, 2, 0) != 0) {
		lua_settop(L, base);
		if (failure_out)
			*failure_out = "storage_unverified";
		return false;
	}
	const bool saved = lua_toboolean(L, -2);
	std::string failure;
	if (lua_type(L, -1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		failure.assign(text, length);
	}
	lua_settop(L, base);
	if (failure_out)
		*failure_out = failure;
	if (saved)
		return true;
	if (failure == "oversized") {
		warningstream << "[freeminer_mobs] spawn marker storage exceeds size limit"
					  << std::endl;
	} else if (failure == "storage_unverified") {
		context.markers_loaded = false;
		warningstream << "[freeminer_mobs] spawn marker write could not be verified; "
						 "natural spawning paused until storage is reloaded"
					  << std::endl;
	} else if (!context.marker_scan_warned) {
		errorstream << "[freeminer_mobs] native marker serialization failed; "
					   "natural spawning paused"
					<< std::endl;
		context.marker_scan_warned = true;
	}
	return false;
}

bool saveCooldowns(lua_State *L, FmMobSpawnStorageContext &context)
{
	if (!context.cooldowns_loaded)
		return false;
	const int base = lua_gettop(L);
	bool saved = false;
	std::string failure;
	if (pushCoreFunction(L, "native_mob_spawn_cooldown_save")) {
		pushRef(L, context.storage_ref);
		pushRef(L, context.cooldown_ref);
		if (lua_pcall(L, 2, 2, 0) == 0) {
			saved = lua_toboolean(L, -2);
			if (!saved && lua_type(L, -1) == LUA_TSTRING) {
				std::size_t length = 0;
				const char *text = lua_tolstring(L, -1, &length);
				failure.assign(text, length);
			}
		}
	}
	lua_settop(L, base);
	if (saved) {
		context.cooldown_save_warned = false;
		return true;
	}
	if (!context.cooldown_save_warned) {
		warningstream << "[freeminer_mobs] failed to save spawn cooldowns: "
					  << (failure.empty() ? "storage rejected the write" : failure)
					  << std::endl;
		context.cooldown_save_warned = true;
	}
	return false;
}

void applyMutationFailure(FmMobSpawnStorageContext &context, lua_State *L,
		bool rolled_back, const std::string &failure)
{
	if (!rolled_back) {
		unref(L, context.index_ref);
		context.markers_loaded = false;
	}
	if (failure == "storage_unverified" || failure == "mutation_failed" ||
			failure == "invalid_journal")
		context.markers_loaded = false;
}

bool tryMarkerMutation(lua_State *L, FmMobSpawnStorageContext &context,
		const std::string &key, const char *operation, int arguments_index)
{
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_marker_mutate_and_save")) {
		lua_settop(L, base);
		unref(L, context.index_ref);
		context.markers_loaded = false;
		return false;
	}
	pushRef(L, context.storage_ref);
	pushRef(L, context.markers_ref);
	lua_pushlstring(L, key.data(), key.size());
	lua_pushstring(L, operation);
	lua_pushvalue(L, arguments_index);
	pushRef(L, context.index_ref);
	if (lua_pcall(L, 6, 3, 0) != 0) {
		lua_settop(L, base);
		unref(L, context.index_ref);
		context.markers_loaded = false;
		return false;
	}
	const bool committed = lua_toboolean(L, -3);
	const bool rolled_back = lua_toboolean(L, -2);
	std::string failure;
	if (lua_type(L, -1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		failure.assign(text, length);
	}
	lua_settop(L, base);
	if (committed)
		return true;
	applyMutationFailure(context, L, rolled_back, failure);
	return false;
}

int saveTrampoline(lua_State *L)
{
	auto *context = testContext(L, lua_upvalueindex(1));
	lua_pushboolean(L, context ? saveMarkers(L, *context) : false);
	return 1;
}

int failedTrampoline(lua_State *L)
{
	auto *context = testContext(L, lua_upvalueindex(1));
	if (!context) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool rolled_back = lua_toboolean(L, 2);
	std::string failure;
	if (lua_type(L, 3) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, 3, &length);
		failure.assign(text, length);
	}
	applyMutationFailure(*context, L, rolled_back, failure);
	lua_pushboolean(L, context->markers_loaded);
	return 1;
}

void pushSaveClosure(lua_State *L, int context_index)
{
	lua_pushvalue(L, context_index);
	lua_pushcclosure(L, saveTrampoline, 1);
}

void pushFailedClosure(lua_State *L, int context_index)
{
	lua_pushvalue(L, context_index);
	lua_pushcclosure(L, failedTrampoline, 1);
}

void pushTransaction(lua_State *L, FmMobSpawnStorageContext &context,
		const std::string &key, int context_index)
{
	lua_createtable(L, 0, 6);
	pushRef(L, context.storage_ref);
	lua_setfield(L, -2, "storage");
	pushRef(L, context.markers_ref);
	lua_setfield(L, -2, "markers");
	lua_pushlstring(L, key.data(), key.size());
	lua_setfield(L, -2, "key");
	pushRef(L, context.index_ref);
	lua_setfield(L, -2, "index");
	pushSaveClosure(L, context_index);
	lua_setfield(L, -2, "save");
	pushFailedClosure(L, context_index);
	lua_setfield(L, -2, "failed");
}

bool loadMarkers(lua_State *L, FmMobSpawnStorageContext &context, double now)
{
	if (!validGametime(now))
		return false;
	lua_newtable(L);
	assignRef(L, context.markers_ref, lua_gettop(L));
	lua_pop(L, 1);
	unref(L, context.index_ref);
	context.marker_recovery_raw.clear();
	context.marker_recovery_ready = false;
	context.marker_recovery_accepted = 0;

	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_marker_load")) {
		lua_settop(L, base);
		if (!context.marker_load_warned) {
			warningstream << "[freeminer_mobs] could not read spawn marker storage"
						  << std::endl;
			context.marker_load_warned = true;
		}
		return false;
	}
	pushRef(L, context.storage_ref);
	lua_pushnumber(L, now);
	lua_pushnumber(L, context.position_limit);
	lua_pushnumber(L, context.mapblock_limit);
	const bool call_ok = lua_pcall(L, 4, 6, 0) == 0;
	const int result = base + 1;
	const bool has_markers = call_ok && lua_istable(L, result);
	const bool has_counts = call_ok && lua_isnumber(L, result + 1) &&
							lua_isnumber(L, result + 2) && lua_isnumber(L, result + 3);
	const lua_Integer loaded = has_counts ? lua_tointeger(L, result + 1) : 0;
	const lua_Integer rejected = has_counts ? lua_tointeger(L, result + 2) : 0;
	const lua_Integer expired = has_counts ? lua_tointeger(L, result + 3) : 0;
	std::string raw;
	if (call_ok && lua_type(L, result + 4) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, result + 4, &length);
		raw.assign(text, length);
	}
	std::string failure;
	if (call_ok && lua_type(L, result + 5) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, result + 5, &length);
		failure.assign(text, length);
	}
	if (!call_ok)
		failure = "storage_read_failed";
	if (!failure.empty()) {
		lua_settop(L, base);
		if (failure == "oversized") {
			if (!context.marker_load_warned) {
				warningstream
						<< "[freeminer_mobs] ignoring oversized spawn marker storage"
						<< std::endl;
				context.marker_load_warned = true;
			}
		} else if (failure == "storage_read_failed" || failure == "invalid_storage") {
			if (!context.marker_load_warned) {
				warningstream << "[freeminer_mobs] could not read spawn marker storage"
							  << std::endl;
				context.marker_load_warned = true;
			}
		} else if (!context.marker_scan_warned) {
			errorstream << "[freeminer_mobs] native marker deserialization failed; "
						   "natural spawning paused"
						<< std::endl;
			context.marker_scan_warned = true;
		}
		return false;
	}
	if (raw.empty()) {
		lua_settop(L, base);
		context.marker_load_warned = false;
		context.marker_recovery_raw.clear();
		context.marker_recovery_ready = false;
		rebuildIndex(L, context);
		return true;
	}
	if (raw.size() > FM_MOB_SPAWN_STORAGE_MAX_BYTES) {
		lua_settop(L, base);
		if (!context.marker_load_warned) {
			warningstream << "[freeminer_mobs] ignoring oversized spawn marker storage"
						  << std::endl;
			context.marker_load_warned = true;
		}
		return false;
	}
	if (!has_markers || !has_counts) {
		lua_settop(L, base);
		if (!context.marker_scan_warned) {
			errorstream << "[freeminer_mobs] native marker deserialization failed; "
						   "natural spawning paused"
						<< std::endl;
			context.marker_scan_warned = true;
		}
		return false;
	}
	assignRef(L, context.markers_ref, result);
	lua_settop(L, base);
	if (rejected > 0) {
		context.marker_recovery_raw = raw;
		context.marker_recovery_ready = true;
		context.marker_recovery_accepted = loaded;
		if (!context.marker_load_warned) {
			warningstream << "[freeminer_mobs] found " << rejected
						  << " invalid, expired, or over-limit spawn markers; "
							 "natural spawning paused"
						  << std::endl;
			context.marker_load_warned = true;
		}
		return false;
	}
	context.marker_load_warned = false;
	context.markers_loaded = true;
	rebuildIndex(L, context);
	if (expired > 0 && !saveMarkers(L, context)) {
		warningstream << "[freeminer_mobs] could not save expired spawn marker cleanup"
					  << std::endl;
		return false;
	}
	return true;
}

void loadCooldowns(
		lua_State *L, FmMobSpawnStorageContext &context, double now, bool &loaded_ok)
{
	loaded_ok = false;
	if (!validGametime(now))
		return;
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_cooldown_load")) {
		lua_settop(L, base);
		if (!context.cooldown_load_warned) {
			warningstream << "[freeminer_mobs] native spawn cooldown loading failed; "
							 "natural spawning paused"
						  << std::endl;
			context.cooldown_load_warned = true;
		}
		return;
	}
	pushRef(L, context.storage_ref);
	lua_pushnumber(L, now);
	lua_pushinteger(L, FM_MOB_SPAWN_COOLDOWN_CAPACITY);
	const bool call_ok = lua_pcall(L, 3, 5, 0) == 0;
	const int result = base + 1;
	const bool has_context = call_ok && lua_isuserdata(L, result);
	const bool has_counts =
			call_ok && lua_isnumber(L, result + 1) && lua_isnumber(L, result + 2);
	const lua_Integer rejected = has_counts ? lua_tointeger(L, result + 2) : 0;
	std::string raw;
	if (call_ok && lua_type(L, result + 3) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, result + 3, &length);
		raw.assign(text, length);
	}
	std::string failure;
	if (call_ok && lua_type(L, result + 4) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, result + 4, &length);
		failure.assign(text, length);
	}
	if (!call_ok)
		failure = "storage_read_failed";
	if (!failure.empty()) {
		if (failure == "oversized" || failure == "malformed")
			context.cooldown_recovery_raw = raw;
		if (!context.cooldown_load_warned) {
			const char *level = failure == "filter_failed" ? "error" : "warning";
			std::string message;
			if (failure == "storage_read_failed")
				message = "could not read spawn cooldown storage; natural spawning "
						  "paused";
			else if (failure == "invalid_storage")
				message = "invalid spawn cooldown storage; natural spawning paused";
			else if (failure == "oversized")
				message = "oversized spawn cooldown storage; natural spawning paused";
			else if (failure == "malformed")
				message = "malformed spawn cooldown storage; natural spawning paused";
			else
				message = "native spawn cooldown loading failed; natural spawning "
						  "paused";
			if (level[0] == 'e')
				errorstream << "[freeminer_mobs] " << message << std::endl;
			else
				warningstream << "[freeminer_mobs] " << message << std::endl;
			context.cooldown_load_warned = true;
		}
		lua_settop(L, base);
		return;
	}
	if (!has_context || !has_counts) {
		lua_settop(L, base);
		if (!context.cooldown_load_warned) {
			errorstream << "[freeminer_mobs] native spawn cooldown filtering failed; "
						   "natural spawning paused"
						<< std::endl;
			context.cooldown_load_warned = true;
		}
		return;
	}
	assignRef(L, context.cooldown_ref, result);
	lua_settop(L, base);
	context.cooldown_load_warned = false;
	context.cooldowns_loaded = true;
	if (rejected > 0) {
		warningstream << "[freeminer_mobs] ignored " << rejected
					  << " invalid, expired, or over-limit spawn cooldown entries"
					  << std::endl;
	}
	loaded_ok = true;
}

bool ensureCooldowns(lua_State *L, FmMobSpawnStorageContext &context, double now)
{
	if (context.cooldowns_loaded)
		return true;
	if (context.cooldown_load_retry_elapsed < 5.0)
		return false;
	context.cooldown_load_retry_elapsed = 0.0;
	bool loaded = false;
	loadCooldowns(L, context, now, loaded);
	context.cooldowns_loaded = loaded;
	return loaded;
}

bool ensureMarkers(lua_State *L, FmMobSpawnStorageContext &context, double now)
{
	if (context.markers_loaded)
		return true;
	if (context.marker_load_retry_elapsed < 5.0)
		return false;
	context.marker_load_retry_elapsed = 0.0;
	context.markers_loaded = loadMarkers(L, context, now);
	return context.markers_loaded;
}

bool cooldownSaveDue(lua_State *L, FmMobSpawnStorageContext &context, double dtime)
{
	const int base = lua_gettop(L);
	bool due = false;
	if (pushCoreFunction(L, "native_mob_spawn_cooldown_save_due")) {
		pushRef(L, context.cooldown_ref);
		lua_pushnumber(L, dtime);
		if (lua_pcall(L, 2, 1, 0) == 0)
			due = lua_toboolean(L, -1);
	}
	lua_settop(L, base);
	return due;
}

void pruneCooldowns(
		lua_State *L, FmMobSpawnStorageContext &context, double now, bool &removed_any)
{
	removed_any = false;
	if (!validGametime(now) || context.cooldown_ref == LUA_NOREF)
		return;
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_cooldown_prune")) {
		lua_settop(L, base);
		return;
	}
	pushRef(L, context.cooldown_ref);
	lua_pushnumber(L, now);
	if (lua_pcall(L, 2, 2, 0) == 0 && lua_isnumber(L, -2) && lua_isnumber(L, -1))
		removed_any = lua_tointeger(L, -2) > 0;
	lua_settop(L, base);
}

void pruneMarkers(lua_State *L, FmMobSpawnStorageContext &context, double now)
{
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_marker_prune_and_save")) {
		lua_settop(L, base);
		context.markers_loaded = false;
		if (!context.marker_scan_warned) {
			errorstream << "[freeminer_mobs] native marker prune transaction "
						   "unavailable; natural spawning paused"
						<< std::endl;
			context.marker_scan_warned = true;
		}
		return;
	}
	pushRef(L, context.storage_ref);
	pushRef(L, context.markers_ref);
	lua_pushnumber(L, now);
	pushRef(L, context.index_ref);
	if (lua_pcall(L, 4, 5, 0) != 0 || !lua_isboolean(L, -5)) {
		lua_settop(L, base);
		context.markers_loaded = false;
		if (!context.marker_scan_warned) {
			errorstream << "[freeminer_mobs] native marker pruning failed; natural "
						   "spawning paused"
						<< std::endl;
			context.marker_scan_warned = true;
		}
		return;
	}
	const bool transaction_ok = lua_toboolean(L, -5);
	const lua_Integer count = lua_isnumber(L, -3) ? lua_tointeger(L, -3) : 0;
	const bool rolled_back = lua_toboolean(L, -2);
	std::string failure;
	if (lua_type(L, -1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		failure.assign(text, length);
	}
	if (!transaction_ok) {
		if (failure == "storage_unverified")
			context.markers_loaded = false;
		if (!rolled_back)
			context.markers_loaded = false;
		if (!context.marker_scan_warned) {
			warningstream << "[freeminer_mobs] marker prune failed ("
						  << (failure.empty() ? "unknown" : failure)
						  << "); changes rolled back" << std::endl;
			context.marker_scan_warned = true;
		}
		lua_settop(L, base);
		return;
	}
	const bool valid_result = lua_istable(L, -4) && count >= 0 &&
							  static_cast<std::size_t>(count) <= lua_objlen(L, -4);
	if (!valid_result) {
		lua_settop(L, base);
		context.markers_loaded = false;
		return;
	}
	lua_settop(L, base);
}

bool resolveMarker(lua_State *L, FmMobSpawnStorageContext &context,
		const std::string &key, const std::string &species, double now)
{
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_marker_resolve_and_save")) {
		lua_settop(L, base);
		context.markers_loaded = false;
		return true;
	}
	pushRef(L, context.markers_ref);
	lua_pushlstring(L, key.data(), key.size());
	lua_pushlstring(L, species.data(), species.size());
	lua_pushnumber(L, now);
	lua_pushnumber(L, FM_MOB_SPAWN_MARKER_RETRY_SECONDS);
	pushRef(L, context.index_ref);
	pushSaveClosure(L, 1);
	if (lua_pcall(L, 7, 2, 0) != 0 || !lua_isboolean(L, -2) || !lua_isboolean(L, -1)) {
		lua_settop(L, base);
		context.markers_loaded = false;
		return true;
	}
	const bool blocked = lua_toboolean(L, -2);
	const bool rolled_back = lua_toboolean(L, -1);
	lua_settop(L, base);
	if (!rolled_back) {
		unref(L, context.index_ref);
		context.markers_loaded = false;
	}
	context.marker_scan_warned = false;
	return blocked;
}

bool retireGuid(lua_State *L, FmMobSpawnStorageContext &context,
		const std::string &species, const std::string &guid, double now)
{
	if (!context.markers_loaded || species.empty() || guid.empty() || guid.size() > 128 ||
			!validGametime(now))
		return false;
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_marker_retire_and_save")) {
		lua_settop(L, base);
		context.markers_loaded = false;
		return false;
	}
	pushRef(L, context.storage_ref);
	pushRef(L, context.markers_ref);
	lua_pushlstring(L, species.data(), species.size());
	lua_pushlstring(L, guid.data(), guid.size());
	lua_pushnumber(L, now);
	lua_pushnumber(L, FM_MOB_SPAWN_MARKER_RETRY_SECONDS);
	if (lua_pcall(L, 6, 4, 0) != 0 || !lua_isboolean(L, -4) || !lua_isnumber(L, -3) ||
			!lua_isboolean(L, -2)) {
		lua_settop(L, base);
		context.markers_loaded = false;
		return false;
	}
	const bool retired = lua_toboolean(L, -4);
	const lua_Integer count = lua_tointeger(L, -3);
	const bool rolled_back = lua_toboolean(L, -2);
	std::string failure;
	if (lua_type(L, -1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		failure.assign(text, length);
	}
	lua_settop(L, base);
	if (!retired && (failure == "storage_unverified" || !rolled_back))
		context.markers_loaded = false;
	return retired && count > 0;
}

bool beginMarker(lua_State *L, FmMobSpawnStorageContext &context, const std::string &key,
		double now, double cooldown, double landmark_cell_size,
		const std::string &species)
{
	if (context.index_ref == LUA_NOREF)
		return false;
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_spawn_marker_begin_and_save")) {
		lua_settop(L, base);
		unref(L, context.index_ref);
		context.markers_loaded = false;
		return false;
	}
	pushRef(L, context.storage_ref);
	pushRef(L, context.markers_ref);
	lua_pushlstring(L, key.data(), key.size());
	pushRef(L, context.index_ref);
	lua_pushnumber(L, now);
	lua_pushnumber(L, std::max(0.0, cooldown));
	lua_pushnumber(L, landmark_cell_size);
	lua_pushlstring(L, species.data(), species.size());
	if (lua_pcall(L, 8, 3, 0) != 0 || !lua_isboolean(L, -3) || !lua_isboolean(L, -2)) {
		lua_settop(L, base);
		unref(L, context.index_ref);
		context.markers_loaded = false;
		return false;
	}
	const bool begun = lua_toboolean(L, -3);
	const bool rolled_back = lua_toboolean(L, -2);
	std::string failure;
	if (lua_type(L, -1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		failure.assign(text, length);
	}
	lua_settop(L, base);
	if (!begun)
		applyMutationFailure(context, L, rolled_back, failure);
	return begun;
}

} // namespace
