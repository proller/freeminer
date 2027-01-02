// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_storage_common.h"

int ModApiFmMob::l_native_mob_spawn_storage_recover_cooldowns(lua_State *L)
{
	auto *context = testContext(L, 1);
	const char *param = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : nullptr;
	if (!context || !param || std::string_view(param) != "quarantine") {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Usage: /mob_spawn_cooldowns_recover quarantine");
		return 2;
	}
	if (context->cooldowns_loaded) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Spawn cooldowns are already loaded; no recovery is needed");
		return 2;
	}
	if (context->cooldown_recovery_raw.empty()) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "No corrupt spawn cooldown data is available to recover");
		return 2;
	}
	double now = 0.0;
	if (!readGametime(L, now)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "World time is unavailable; retry after the server starts");
		return 2;
	}
	const int base = lua_gettop(L);
	bool recovered = false;
	std::string archive_key;
	std::string failure;
	lua_pushcfunction(L, l_native_mob_spawn_cooldown_recover);
	{
		pushRef(L, context->storage_ref);
		lua_pushlstring(L, context->cooldown_recovery_raw.data(),
				context->cooldown_recovery_raw.size());
		lua_pushnumber(L, now);
		if (lua_pcall(L, 3, 3, 0) == 0) {
			recovered = lua_toboolean(L, -3);
			if (recovered && lua_type(L, -2) == LUA_TSTRING) {
				std::size_t length = 0;
				const char *text = lua_tolstring(L, -2, &length);
				archive_key.assign(text, length);
			}
			if (lua_type(L, -1) == LUA_TSTRING) {
				std::size_t length = 0;
				const char *text = lua_tolstring(L, -1, &length);
				failure.assign(text, length);
			}
		}
	}
	lua_settop(L, base);
	if (!recovered) {
		lua_pushboolean(L, false);
		if (failure == "archive_unverified") {
			lua_pushliteral(L, "Could not verify the original cooldown archive; no "
							   "recovery applied");
		} else if (failure == "clear_unverified") {
			lua_pushliteral(L, "Original data archived, but cooldown storage could "
							   "not be cleared");
		} else {
			lua_pushliteral(L, "Could not reserve a unique quarantine archive key");
		}
		return 2;
	}
	if (archive_key.empty()) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Could not reserve a unique quarantine archive key");
		return 2;
	}
	unref(L, context->cooldown_ref);
	context->cooldowns_loaded = false;
	lua_pushcfunction(L, l_native_mob_spawn_cooldown_context);
	{
		if (lua_pcall(L, 0, 1, 0) == 0 && lua_isuserdata(L, -1))
			context->cooldown_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	}
	if (context->cooldown_ref == LUA_NOREF) {
		lua_pushboolean(L, false);
		lua_pushliteral(
				L, "Cooldown recovery succeeded, but native cooldown indexing failed");
		return 2;
	}
	context->cooldowns_loaded = true;
	context->cooldown_recovery_raw.clear();
	context->cooldown_load_warned = false;
	const std::string message =
			"Archived original data as " + archive_key +
			"; cleared invalid legacy cooldowns and resumed natural spawning";
	lua_pushboolean(L, true);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_storage_recover_markers(lua_State *L)
{
	auto *context = testContext(L, 1);
	const char *param = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : nullptr;
	if (!context || !param || std::string_view(param) != "quarantine") {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Usage: /mob_spawn_markers_recover quarantine");
		return 2;
	}
	if (context->markers_loaded) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Spawn markers are already loaded; no recovery is needed");
		return 2;
	}
	if (!context->marker_recovery_ready || context->marker_recovery_raw.empty()) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "No parsed corrupt marker set is available to recover");
		return 2;
	}
	double now = 0.0;
	if (!readGametime(L, now)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "World time is unavailable; retry after the server starts");
		return 2;
	}
	const std::string archive_key =
			"spawn_markers_quarantine_" +
			std::to_string(static_cast<long long>(std::floor(now)));
	std::string existing;
	if (!readStorageString(L, *context, archive_key, existing) ||
			(!existing.empty() && existing != context->marker_recovery_raw)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Could not reserve a unique quarantine archive key");
		return 2;
	}
	if (existing.empty() &&
			!writeStorageString(L, *context, archive_key, context->marker_recovery_raw)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Could not verify the original marker archive; no "
						   "recovery applied");
		return 2;
	}
	if (!readStorageString(L, *context, archive_key, existing) ||
			existing != context->marker_recovery_raw) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Could not verify the original marker archive; no "
						   "recovery applied");
		return 2;
	}
	const lua_Integer accepted = context->marker_recovery_accepted;
	context->markers_loaded = true;
	rebuildIndex(L, *context);
	if (!saveMarkers(L, *context)) {
		context->markers_loaded = false;
		unref(L, context->index_ref);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Original data archived, but recovered markers could not "
						   "be saved");
		return 2;
	}
	context->marker_recovery_raw.clear();
	context->marker_recovery_ready = false;
	context->marker_recovery_accepted = 0;
	context->marker_load_warned = false;
	const std::string message = "Archived original data as " + archive_key +
								"; restored " +
								std::to_string(static_cast<long long>(accepted)) +
								" valid markers and resumed natural spawning";
	lua_pushboolean(L, true);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_storage_step(lua_State *L)
{
	auto *context = testContext(L, 1);
	const double dtime = luaL_checknumber(L, 2);
	if (!context || !std::isfinite(dtime) || dtime < 0.0)
		return 0;
	const double elapsed = std::min(dtime, 1.0);
	context->cooldown_load_retry_elapsed =
			std::min(5.0, context->cooldown_load_retry_elapsed + elapsed);
	context->marker_load_retry_elapsed =
			std::min(5.0, context->marker_load_retry_elapsed + elapsed);
	if (!context->cooldowns_loaded) {
		double now = 0.0;
		if (!readGametime(L, now))
			return 0;
		if (!ensureCooldowns(L, *context, now))
			return 0;
	}
	if (cooldownSaveDue(L, *context, dtime))
		saveCooldowns(L, *context);
	return 0;
}

int ModApiFmMob::l_native_mob_spawn_storage_save_all(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (!context)
		return 0;
	if (context->cooldowns_loaded)
		saveCooldowns(L, *context);
	if (context->markers_loaded)
		saveMarkers(L, *context);
	return 0;
}

int ModApiFmMob::l_native_mob_spawn_storage_enabled(lua_State *L)
{
	auto *context = testContext(L, 1);
	std::string override_value, stored;
	if (!context ||
			!readStorageString(
					L, *context, "natural_spawning_override", override_value) ||
			!readStorageString(L, *context, "natural_spawning", stored)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!override_value.empty() || !stored.empty()) {
		if (override_value.empty())
			writeStorageString(L, *context, "natural_spawning_override", "1");
		char *end = nullptr;
		const long value = std::strtol(stored.c_str(), &end, 10);
		lua_pushboolean(L, end != stored.c_str() && value == 1);
		return 1;
	}
	bool enabled = true;
	g_settings->getBoolNoEx("fm_mob_natural_spawning", enabled);
	lua_pushboolean(L, enabled);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_command(lua_State *L)
{
	auto *context = testContext(L, 1);
	const std::string action = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
	if (!context || (action != "enable" && action != "disable" && action != "default" &&
							action != "status" && !action.empty())) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Usage: /mob_natural_spawning enable|disable|status|default");
		return 2;
	}
	if (action == "enable" || action == "disable" || action == "default") {
		std::string previous_value, previous_override;
		if (!readStorageString(L, *context, "natural_spawning", previous_value) ||
				!readStorageString(
						L, *context, "natural_spawning_override", previous_override)) {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "Could not read natural spawning setting");
			return 2;
		}
		const std::string value = action == "default"  ? ""
								  : action == "enable" ? "1"
													   : "0";
		if (!writeStorageString(L, *context, "natural_spawning", value) ||
				!writeStorageString(L, *context, "natural_spawning_override",
						action == "default" ? "" : "1")) {
			const bool restored_value =
					writeStorageString(L, *context, "natural_spawning", previous_value);
			const bool restored_override = writeStorageString(
					L, *context, "natural_spawning_override", previous_override);
			lua_pushboolean(L, false);
			lua_pushstring(
					L, restored_value && restored_override
							   ? "Could not save natural spawning setting"
							   : "Could not save or restore natural spawning setting");
			return 2;
		}
	}
	l_native_mob_spawn_storage_enabled(L);
	const bool enabled = lua_toboolean(L, -1);
	lua_pop(L, 1);
	std::string message =
			action == "default"
					? "Natural native mob spawning follows the setting and is "
					: "Natural native mob spawning is ";
	message += enabled ? "enabled" : "disabled";
	lua_pushboolean(L, true);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_storage_register_retirement(lua_State *L)
{
	if (!testContext(L, 1) || !lua_isuserdata(L, 2) ||
			!pushCoreFunction(L, "register_on_native_mob_deactivate")) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(
			L,
			[](lua_State *state) -> int {
				if (!lua_toboolean(state, 4) || lua_type(state, 2) != LUA_TSTRING ||
						lua_type(state, 3) != LUA_TSTRING || lua_objlen(state, 3) == 0 ||
						!fmMobIsLandmarkSpawnRule(state, lua_upvalueindex(2), 2))
					return 0;
				double now = 0.0;
				if (!readGametime(state, now))
					return 0;
				lua_pushcfunction(state, l_native_mob_spawn_storage_retire_guid);
				lua_pushvalue(state, lua_upvalueindex(1));
				lua_pushvalue(state, 2);
				lua_pushvalue(state, 3);
				lua_pushnumber(state, now);
				if (lua_pcall(state, 4, 1, 0) != 0)
					warningstream << "[freeminer_mobs] could not retire landmark marker: "
								  << (lua_tostring(state, -1) ? lua_tostring(state, -1)
															  : "unknown error")
								  << std::endl;
				return 0;
			},
			2);
	const bool ok = lua_pcall(L, 1, 0, 0) == 0;
	if (!ok)
		lua_pop(L, 1);
	lua_pushboolean(L, ok);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_storage_register(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (!context) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	const bool periodic = pushCoreFunction(L, "register_native_periodic_step");
	if (periodic) {
		lua_pushnumber(L, 1.0);
		lua_pushvalue(L, 1);
		lua_pushcclosure(
				L,
				[](lua_State *state) -> int {
					lua_pushvalue(state, lua_upvalueindex(1));
					lua_insert(state, 1);
					return ModApiFmMob::l_native_mob_spawn_storage_step(state);
				},
				1);
		lua_pushnumber(L, 1.0);
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		const bool registered = lua_toboolean(L, -1);
		lua_settop(L, base);
		if (!registered)
			goto register_globalstep;
		goto register_shutdown;
	}
	lua_settop(L, base);
register_globalstep:
	if (!pushCoreFunction(L, "register_globalstep")) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushcclosure(
			L,
			[](lua_State *state) -> int {
				lua_pushvalue(state, lua_upvalueindex(1));
				lua_insert(state, 1);
				return ModApiFmMob::l_native_mob_spawn_storage_step(state);
			},
			1);
	if (lua_pcall(L, 1, 0, 0) != 0) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_settop(L, base);
register_shutdown:
	if (!pushCoreFunction(L, "register_on_shutdown")) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushcclosure(
			L,
			[](lua_State *state) -> int {
				lua_settop(state, 0);
				lua_pushvalue(state, lua_upvalueindex(1));
				return ModApiFmMob::l_native_mob_spawn_storage_save_all(state);
			},
			1);
	const bool shutdown_registered = lua_pcall(L, 1, 0, 0) == 0;
	lua_settop(L, base);
	if (shutdown_registered) {
		lua_getglobal(L, "core");
		lua_pushvalue(L, 1);
		lua_pushcclosure(
				L,
				[](lua_State *state) -> int {
					lua_settop(state, 0);
					lua_pushvalue(state, lua_upvalueindex(1));
					return l_native_mob_spawn_storage_enabled(state);
				},
				1);
		lua_setfield(L, -2, "native_mob_natural_spawning_enabled");
		lua_pop(L, 1);
	}
	lua_pushboolean(L, shutdown_registered);
	return 1;
}

int ModApiFmMob::l_native_mob_progression_config(lua_State *L)
{
	const double limit = fm_mob_limits::max_position_nodes;
	double x = 0, z = 0, width = 2048;
	g_settings->getFloatNoEx("fm_mob_progression_center_x", x);
	g_settings->getFloatNoEx("fm_mob_progression_center_z", z);
	g_settings->getFloatNoEx("fm_mob_progression_band_width", width);
	if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(width) ||
			std::floor(x) != x || std::floor(z) != z || std::floor(width) != width ||
			std::abs(x) > limit || std::abs(z) > limit || width < 1 || width > 2 * limit)
		return luaL_error(L, "invalid mob progression settings");
	lua_createtable(L, 0, 2);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
	lua_pushnumber(L, width);
	for (bool band : {false, true}) {
		lua_pushnumber(L, x);
		lua_pushnumber(L, z);
		lua_pushnumber(L, width);
		lua_pushboolean(L, band);
		lua_pushcclosure(
				L,
				[](lua_State *state) -> int {
					luaL_checktype(state, 1, LUA_TTABLE);
					lua_getfield(state, 1, "x");
					lua_getfield(state, 1, "z");
					const double distance =
							std::hypot(luaL_checknumber(state, -2) -
											   lua_tonumber(state, lua_upvalueindex(1)),
									luaL_checknumber(state, -1) -
											lua_tonumber(state, lua_upvalueindex(2)));
					lua_pushnumber(state,
							lua_toboolean(state, lua_upvalueindex(4))
									? std::min(15.0,
											  std::floor(distance /
														 lua_tonumber(state,
																 lua_upvalueindex(3))))
									: distance);
					return 1;
				},
				4);
	}
	return 4;
}
