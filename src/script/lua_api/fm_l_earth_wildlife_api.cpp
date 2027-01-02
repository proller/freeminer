// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "serverenvironment.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <array>
#include <string>
#include <string_view>
#include <system_error>

namespace
{
void setting(lua_State *L, const char *name, int fallback, int minimum, int maximum)
{
	lua_getfield(L, lua_upvalueindex(1), "settings");
	lua_pushstring(L, name);
	lua_pushinteger(L, fallback);
	lua_pushinteger(L, minimum);
	lua_pushinteger(L, maximum);
	lua_call(L, 4, 1);
}
}

int ModApiFmMob::l_native_earth_wildlife_api_finite(lua_State *L)
{
	lua_pushboolean(
			L, lua_type(L, 1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, 1)));
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_api_climate(lua_State *L)
{
	lua_pushcfunction(L, l_native_earth_wildlife_climate_bounds);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_native_mobs");
	lua_remove(L, -2);
	if (lua_istable(L, -1)) {
		lua_pushvalue(L, 1);
		lua_gettable(L, -2);
		lua_remove(L, -2);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	lua_call(L, 1, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_api_latitude(lua_State *L)
{
	const std::string_view species(luaL_checkstring(L, 2));
	lua_pushcfunction(L, l_native_earth_wildlife_latitude_reason);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (species == "freeminer:snow_hare")
		setting(L, "fm_earth_mob_snow_hare_min_abs_latitude", 45, 0, 90);
	else if (species == "freeminer:dune_hare")
		setting(L, "fm_earth_mob_dune_hare_max_abs_latitude", 25, 0, 90);
	else if (species == "freeminer:desert_fox")
		setting(L, "fm_earth_mob_desert_fox_max_abs_latitude", 30, 0, 90);
	else
		lua_pushinteger(L, 0);
	lua_call(L, 3, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_api_cliff(lua_State *L)
{
	lua_pushcfunction(L, l_native_earth_wildlife_cliff_habitat);
	lua_pushvalue(L, 1);
	setting(L, "fm_earth_mob_cliff_goat_min_elevation", 47, -128, 100000);
	lua_call(L, 2, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_api_pasture(lua_State *L)
{
	const std::string_view species(luaL_checkstring(L, 2));
	lua_pushcfunction(L, l_native_earth_wildlife_pasture_candidates);
	for (int i = 1; i <= 3; ++i)
		lua_pushvalue(L, i);
	lua_getfield(L, lua_upvalueindex(1), "site");
	if (species == "freeminer:cliff_goat")
		setting(L, "fm_earth_mob_cliff_goat_min_elevation", 47, -128, 100000);
	else
		lua_pushinteger(L, 0);
	lua_call(L, 5, 2);
	return 2;
}

int ModApiFmMob::l_native_earth_wildlife_api_spawn(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int mode = lua_tointeger(L, lua_upvalueindex(2));
	lua_pushcfunction(L, l_native_earth_wildlife_spawn);
	lua_pushvalue(L, 1);
	if (mode == 2)
		lua_pushliteral(L, "freeminer:rabbit");
	else if (mode == 3)
		lua_pushliteral(L, "freeminer:sheep");
	else
		lua_pushvalue(L, 2);
	lua_pushboolean(L, mode != 0);
	lua_pushnumber(L, env->getGameTime());
	lua_getfield(L, lua_upvalueindex(1), "retry_seconds");
	setting(L, "fm_earth_mob_wildlife_respawn_seconds", 1800, 60, 604800);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 7, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_api_count(lua_State *L)
{
	lua_pushcfunction(L, l_count_native_mob_species_near);
	lua_pushvalue(L, 1);
	if (lua_toboolean(L, lua_upvalueindex(2)))
		lua_pushliteral(L, "freeminer:rabbit");
	else
		lua_pushvalue(L, 2);
	lua_getfield(L, lua_upvalueindex(1), "radius");
	lua_call(L, 3, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_api_unmapped(lua_State *L)
{
	lua_pushcfunction(L, l_native_earth_wildlife_unmapped_pasture);
	lua_pushvalue(L, 1);
	lua_getfield(L, lua_upvalueindex(1), "nearby");
	lua_call(L, 2, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_newtable(L);
	const int context = lua_gettop(L);
	auto copy = [&](const char *source, const char *target) {
		lua_getfield(L, 1, source);
		lua_setfield(L, context, target);
	};
	copy("POPULATION_RADIUS", "radius");
	copy("WILDLIFE_MARKER_RETRY_SECONDS", "retry_seconds");
	copy("bounded_integer_setting", "settings");
	copy("aquatic_habitat_reason", "aquatic");
	copy("shore_habitat_reason", "shore");
	copy("finalize_wildlife_spawn", "finalize");
	copy("find_native_mob_at_home", "find");
	copy("nearby_anchors", "nearby");
	copy("read_spawn_record", "read");
	copy("write_spawn_record", "write");
	copy("write_wildlife_active_marker", "active");
	lua_getglobal(L, "freeminer_earth_mobs");
	lua_getfield(L, -1, "check_site");
	lua_remove(L, -2);
	lua_setfield(L, context, "site");
	lua_newtable(L);
	const int result = lua_gettop(L);
	auto bind = [&](const char *name, lua_CFunction function, int mode,
						const char *context_name = nullptr) {
		lua_pushvalue(L, context);
		lua_pushinteger(L, mode);
		lua_pushcclosure(L, function, 2);
		if (context_name) {
			lua_pushvalue(L, -1);
			lua_setfield(L, context, context_name);
		}
		lua_setfield(L, result, name);
	};
	auto plain = [&](const char *name, lua_CFunction function) {
		lua_pushcfunction(L, function);
		lua_setfield(L, result, name);
	};
	bind("active_pasture_species_count", l_native_earth_wildlife_api_count, 0);
	bind("active_local_wildlife_count", l_native_earth_wildlife_api_count, 0);
	bind("active_rabbit_count", l_native_earth_wildlife_api_count, 1);
	plain("finite_climate_value", l_native_earth_wildlife_api_finite);
	bind("spawn_climate_bounds", l_native_earth_wildlife_api_climate, 0, "climate");
	plain("spawn_climate_reason", l_native_earth_wildlife_climate_reason);
	bind("wildlife_latitude_reason", l_native_earth_wildlife_api_latitude, 0, "latitude");
	bind("cliff_habitat_reason", l_native_earth_wildlife_api_cliff, 0);
	plain("shore_habitat_reason", l_native_earth_wildlife_shore_habitat);
	plain("is_pasture_floor", l_native_earth_wildlife_pasture_floor);
	bind("pasture_spawn_candidate", l_native_earth_wildlife_api_pasture, 0, "pasture");
	bind("spawn_pasture_species", l_native_earth_wildlife_api_spawn, 1);
	bind("spawn_pasture_rabbit", l_native_earth_wildlife_api_spawn, 2);
	bind("spawn_pasture_sheep", l_native_earth_wildlife_api_spawn, 3);
	bind("spawn_anchor_wildlife", l_native_earth_wildlife_api_spawn, 0);
	bind("unmapped_pasture_entry", l_native_earth_wildlife_api_unmapped, 0);
	auto bind_status = [&](const char *name, int mode) {
		lua_pushvalue(L, context);
		lua_pushvalue(L, result);
		lua_pushinteger(L, mode);
		lua_pushcclosure(L, l_native_earth_wildlife_api_spawn_status, 3);
		lua_setfield(L, result, name);
	};
	bind_status("wildlife_anchor_spawn_status", 0);
	bind_status("pasture_spawn_status", 1);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_api_spawn_status(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);  // Center.
	luaL_checktype(L, 2, LUA_TTABLE);  // Anchor query entry.
	luaL_checktype(L, 3, LUA_TSTRING); // Species.
	const int context = lua_upvalueindex(1);
	const int api = lua_upvalueindex(2);
	const bool pasture = lua_tointeger(L, lua_upvalueindex(3)) != 0;
	const std::string species(lua_tostring(L, 3));
	auto result = [&](const std::string &text) {
		lua_pushlstring(L, text.data(), text.size());
		return 1;
	};
	auto setting_integer = [&](const char *name, lua_Integer fallback, lua_Integer min,
								   lua_Integer max) {
		lua_getfield(L, context, "settings");
		lua_pushstring(L, name);
		lua_pushinteger(L, fallback);
		lua_pushinteger(L, min);
		lua_pushinteger(L, max);
		lua_call(L, 4, 1);
		const lua_Integer value = lua_tointeger(L, -1);
		lua_pop(L, 1);
		return value;
	};
	auto setting_bool = [&](const char *name, bool fallback) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "settings");
		lua_remove(L, -2);
		const int settings = lua_gettop(L);
		lua_getfield(L, settings, "get_bool");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 2);
			return fallback;
		}
		lua_pushvalue(L, settings);
		lua_pushstring(L, name);
		lua_pushboolean(L, fallback);
		lua_call(L, 3, 1);
		const bool value = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		return value;
	};
	auto natural_spawning_enabled = [&]() {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_mob_natural_spawning_enabled");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_call(L, 0, 1);
		const bool value = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return value;
	};
	const lua_Integer default_max = luaL_checkinteger(L, 5);
	const lua_Integer max_count =
			setting_integer(luaL_checkstring(L, 4), default_max, 0, 32);
	if (!lua_toboolean(L, 6))
		return result(pasture ? "pasture_scheduler_unavailable"
							  : "wildlife_scheduler_unavailable");
	if (lua_type(L, 7) == LUA_TSTRING && !setting_bool(lua_tostring(L, 7), true))
		return result("species_disabled");
	if (!setting_bool("fm_earth_mob_wildlife", true))
		return result("wildlife_disabled");
	if (!natural_spawning_enabled())
		return result("natural_spawning_disabled");
	if (max_count == 0)
		return result("wildlife_cap_zero");
	lua_getfield(L, 2, "distance2");
	const double distance2 = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, api,
			pasture ? "active_pasture_species_count" : "active_local_wildlife_count");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 3);
	lua_call(L, 2, 1);
	const lua_Integer active_count = lua_tointeger(L, -1);
	lua_pop(L, 1);
	if (active_count >= max_count)
		return result("wildlife_population_limit");
	const double min_distance2 = pasture ? 20.0 * 20.0 : 16.0 * 16.0;
	const double max_distance2 = pasture ? 32.0 * 32.0 : 36.0 * 36.0;
	if (distance2 < min_distance2 || distance2 > max_distance2)
		return result(pasture ? "outside_pasture_spawn_distance_20_to_32"
							  : "outside_wildlife_spawn_distance_4_to_6");
	lua_getfield(L, 2, "anchor");
	const int anchor = lua_gettop(L);
	if (pasture) {
		lua_getfield(L, api, "wildlife_latitude_reason");
		lua_pushvalue(L, anchor);
		lua_pushvalue(L, 3);
		lua_call(L, 2, 1);
		if (lua_type(L, -1) == LUA_TSTRING) {
			const std::string latitude(lua_tostring(L, -1));
			return result(latitude);
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, api, "spawn_climate_bounds");
	lua_pushvalue(L, 3);
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1))
		return result("climate_definition_unavailable");
	const int climate = lua_gettop(L);
	lua_getfield(L, 2, "key");
	const std::string entry_key = lua_tostring(L, -1);
	lua_pop(L, 1);
	std::string marker_species = species;
	std::replace(marker_species.begin(), marker_species.end(), ':', '_');
	const std::string marker_key = "wildlife:" + marker_species + ":" + entry_key;
	lua_getfield(L, context, "read");
	if (!lua_isfunction(L, -1))
		return result("spawn_marker_unavailable");
	lua_pushlstring(L, marker_key.data(), marker_key.size());
	lua_call(L, 1, 1);
	if (lua_type(L, -1) != LUA_TSTRING)
		return result("spawn_marker_unavailable");
	std::string marker(lua_tostring(L, -1));
	lua_pop(L, 1);
	lua_Integer now = 0;
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_gametime");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_call(L, 0, 1);
		now = static_cast<lua_Integer>(std::floor(lua_tonumber(L, -1)));
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
		lua_getglobal(L, "os");
		lua_getfield(L, -1, "time");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_call(L, 0, 1);
			now = static_cast<lua_Integer>(lua_tonumber(L, -1));
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}
	auto timestamp = [](const std::string &text, const char *prefix, lua_Integer &value) {
		const std::string_view marker_text(text);
		const std::string_view start(prefix);
		if (marker_text.size() <= start.size() ||
				marker_text.substr(0, start.size()) != start)
			return false;
		const std::string_view digits = marker_text.substr(start.size());
		for (unsigned char ch : digits)
			if (ch < '0' || ch > '9')
				return false;
		long long parsed = 0;
		const auto result =
				std::from_chars(digits.data(), digits.data() + digits.size(), parsed);
		if (result.ec != std::errc{} || result.ptr != digits.data() + digits.size())
			return false;
		value = static_cast<lua_Integer>(parsed);
		return true;
	};
	lua_Integer pending_since = 0;
	const bool pending_timestamp = timestamp(marker, "pending:", pending_since);
	lua_getfield(L, context, "retry_seconds");
	const lua_Integer retry_seconds = lua_tointeger(L, -1);
	lua_pop(L, 1);
	if (!pasture && marker.rfind("pending:", 0) == 0) {
		if (pending_timestamp && pending_since <= now &&
				now - pending_since >= retry_seconds)
			marker.clear();
		else
			return result("wildlife_spawn_pending");
	} else if (pasture && marker.rfind("pending:", 0) == 0) {
		if (pending_timestamp && pending_since <= now &&
				now - pending_since < retry_seconds)
			return result("wildlife_spawn_pending");
		marker.clear();
	}
	if (marker == "active" || marker == "1" || marker.rfind("active:", 0) == 0)
		return result("active_marker_starts_empty_site_delay");
	if (!marker.empty()) {
		lua_Integer missing_since = 0;
		if (!timestamp(marker, "missing:", missing_since))
			return result("invalid_marker_starts_empty_site_delay");
		if (now < missing_since)
			return result("clock_rollback_restarts_empty_site_delay");
		const lua_Integer delay = setting_integer(
				"fm_earth_mob_wildlife_respawn_seconds", 1800, 60, 604800);
		if (now - missing_since < delay)
			return result("wildlife_respawn_cooldown");
	}

	if (pasture) {
		lua_getfield(L, api, "pasture_spawn_candidate");
		lua_pushvalue(L, anchor);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, climate);
		lua_call(L, 3, 2);
		if (lua_istable(L, -2))
			return result("eligible_subject_to_insert_checks");
		const int details = lua_istable(L, -1) ? lua_gettop(L) : 0;
		if (!details)
			return result("climate_unavailable");
		lua_getfield(L, details, "saw_site");
		const bool saw_site = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saw_site) {
			lua_getfield(L, details, "site_reason");
			const std::string why = lua_isstring(L, -1) ? lua_tostring(L, -1) : "unknown";
			return result("site_invalid:" + why);
		}
		lua_getfield(L, details, "saw_pasture");
		const bool saw_pasture = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saw_pasture)
			return result("unsuitable_pasture_floor");
		lua_getfield(L, details, "habitat_reason");
		if (lua_isstring(L, -1)) {
			const std::string reason(lua_tostring(L, -1));
			return result("habitat_" + reason);
		}
		lua_pop(L, 1);
		lua_getfield(L, details, "climate_reason");
		const std::string reason =
				lua_isstring(L, -1) ? lua_tostring(L, -1) : "unavailable";
		return result("climate_" + reason);
	}

	const bool aquatic =
			species == "freeminer:reed_fish" || species == "freeminer:clownfish";
	lua_getfield(L, anchor, "pos");
	const int home = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_wildlife_anchor_candidates);
	lua_pushvalue(L, home);
	lua_pushvalue(L, 3);
	lua_pushboolean(L, aquatic);
	lua_call(L, 3, 1);
	const int candidates = lua_gettop(L);
	bool saw_site = false;
	std::string last_site_reason, last_climate_reason, last_habitat_reason;
	for (int i = 1, count = lua_objlen(L, candidates); i <= count; ++i) {
		const int loop_base = lua_gettop(L);
		lua_rawgeti(L, candidates, i);
		const int position = lua_gettop(L);
		std::string habitat_reason;
		bool site_valid = true;
		if (aquatic) {
			lua_getfield(L, context, "aquatic");
			lua_pushvalue(L, 3);
			lua_pushvalue(L, position);
			lua_call(L, 2, 1);
			if (lua_isstring(L, -1))
				habitat_reason = lua_tostring(L, -1);
			lua_pop(L, 1);
		} else {
			lua_getfield(L, context, "site");
			lua_createtable(L, 0, 1);
			lua_pushvalue(L, position);
			lua_setfield(L, -2, "pos");
			lua_pushliteral(L, "");
			lua_pushvalue(L, 3);
			lua_pushvalue(L, position);
			lua_call(L, 4, 3);
			site_valid = lua_toboolean(L, -3) != 0;
			if (lua_isstring(L, -2))
				last_site_reason = lua_tostring(L, -2);
			lua_pop(L, 3);
			if (site_valid &&
					(species == "freeminer:reed_bird" || species == "freeminer:gull")) {
				lua_getfield(L, context, "shore");
				lua_pushvalue(L, position);
				lua_pushvalue(L, 3);
				lua_call(L, 2, 1);
				if (lua_isstring(L, -1))
					habitat_reason = lua_tostring(L, -1);
				lua_pop(L, 1);
			}
		}
		if (site_valid) {
			saw_site = true;
			if (!habitat_reason.empty()) {
				last_habitat_reason = habitat_reason;
			} else {
				lua_pushcfunction(L, l_native_earth_wildlife_climate_reason);
				lua_pushvalue(L, position);
				lua_pushvalue(L, climate);
				lua_call(L, 2, 1);
				if (lua_isstring(L, -1))
					last_climate_reason = lua_tostring(L, -1);
				const bool climate_ok = lua_isnil(L, -1);
				lua_pop(L, 1);
				if (climate_ok)
					return result("eligible_subject_to_insert_checks");
			}
		}
		lua_settop(L, loop_base);
	}
	if (!saw_site)
		return result("site_invalid:" + (last_site_reason.empty() ? std::string("unknown")
																  : last_site_reason));
	if (!last_habitat_reason.empty())
		return result(last_habitat_reason);
	if (!last_climate_reason.empty())
		return result(last_climate_reason);
	return result("climate_unavailable");
}

int ModApiFmMob::l_native_earth_wildlife_register_anchor_spawn_gates(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_on_mods_loaded");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "on-mods-loaded callback registration is unavailable");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_wildlife_anchor_spawn_gates_step, 1);
	lua_call(L, 1, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_wildlife_anchor_spawn_gates_step(lua_State *L)
{
	struct Gate
	{
		const char *species;
		const char *label;
		const char *ready_key;
	};
	static constexpr std::array<Gate, 13> gates{{
			{"freeminer:rat", "street rat", "rat"},
			{"freeminer:rabbit", "pasture rabbit", "rabbit"},
			{"freeminer:snow_hare", "regional snow hare", "snow_hare"},
			{"freeminer:dune_hare", "regional dune hare", "dune_hare"},
			{"freeminer:desert_fox", "regional desert fox", "desert_fox"},
			{"freeminer:cliff_goat", "highland cliff goat", "cliff_goat"},
			{"freeminer:reed_bird", "wetland reed bird", "reed_bird"},
			{"freeminer:gull", "coastal gull", "gull"},
			{"freeminer:reed_fish", "wetland fish", "reed_fish"},
			{"freeminer:clownfish", "coastal clownfish", "clownfish"},
			{"freeminer:sheep", "pasture sheep", "sheep"},
			{"freeminer:cow", "pasture cow", "cow"},
			{"freeminer:bird", "park bird", "bird"},
	}};
	const int base = lua_gettop(L);
	auto log = [&](const char *level, const std::string &message) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "log");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		lua_pushstring(L, level);
		lua_pushlstring(L, message.data(), message.size());
		if (lua_pcall(L, 2, 0, 0) != 0)
			lua_pop(L, 1);
	};
	auto stringValue = [&](int index) {
		const int top = lua_gettop(L);
		lua_getglobal(L, "tostring");
		lua_pushvalue(L, index);
		lua_call(L, 1, 1);
		const char *value = lua_tostring(L, -1);
		std::string result = value ? value : "unknown error";
		lua_settop(L, top);
		return result;
	};
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "get_mapgen_setting");
	if (!lua_isfunction(L, -1)) {
		log("info", "[freeminer_earth_mobs] mapped wildlife anchors are not available "
					"for this Earth projection or Arnis generation mode; generic cow, "
					"rabbit, sheep, hare, desert fox, cliff goat, reed bird, gull, fish, "
					"rat, and bird spawn rules remain enabled");
		return 0;
	}
	lua_pushliteral(L, "mg_earth");
	lua_call(L, 1, 1);
	const int raw_earth = lua_gettop(L);
	lua_getfield(L, core, "parse_json");
	if (lua_type(L, raw_earth) != LUA_TSTRING || !lua_isfunction(L, -1)) {
		log("info", "[freeminer_earth_mobs] mapped wildlife anchors are not available "
					"for this Earth projection or Arnis generation mode; generic cow, "
					"rabbit, sheep, hare, desert fox, cliff goat, reed bird, gull, fish, "
					"rat, and bird spawn rules remain enabled");
		return 0;
	}
	lua_getglobal(L, "pcall");
	lua_insert(L, -2);
	lua_pushvalue(L, raw_earth);
	lua_call(L, 2, 2);
	const bool parsed = lua_toboolean(L, -2) != 0 && lua_istable(L, -1);
	if (!parsed) {
		log("info", "[freeminer_earth_mobs] mapped wildlife anchors are not available "
					"for this Earth projection or Arnis generation mode; generic cow, "
					"rabbit, sheep, hare, desert fox, cliff goat, reed bird, gull, fish, "
					"rat, and bird spawn rules remain enabled");
		return 0;
	}
	const int earth = lua_gettop(L);
	lua_getfield(L, earth, "projection");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "type");
		lua_remove(L, -2);
	}
	const bool projection_ok =
			lua_isnil(L, -1) || (lua_type(L, -1) == LUA_TSTRING &&
										std::string_view(lua_tostring(L, -1)) == "flat");
	lua_pop(L, 1);
	lua_getfield(L, core, "settings");
	const int settings = lua_gettop(L);
	lua_getfield(L, settings, "get");
	lua_pushvalue(L, settings);
	lua_pushliteral(L, "arnis.mode");
	lua_call(L, 2, 1);
	const bool mode_ok =
			lua_isnil(L, -1) ||
			(lua_type(L, -1) == LUA_TSTRING &&
					(std::string_view(lua_tostring(L, -1)).empty() ||
							std::string_view(lua_tostring(L, -1)) == "geo-terrain" ||
							std::string_view(lua_tostring(L, -1)) == "geo-only"));
	lua_pop(L, 1);
	if (!projection_ok || !mode_ok) {
		log("info", "[freeminer_earth_mobs] mapped wildlife anchors are not available "
					"for this Earth projection or Arnis generation mode; generic cow, "
					"rabbit, sheep, hare, desert fox, cliff goat, reed bird, gull, fish, "
					"rat, and bird spawn rules remain enabled");
		return 0;
	}
	lua_getfield(L, core, "set_native_mob_spawn_rule_enabled");
	if (!lua_isfunction(L, -1)) {
		log("error", "[freeminer_earth_mobs] mapped wildlife anchors disabled: "
					 "native spawn-rule policy API is unavailable");
		return 0;
	}
	const int set_rule_enabled = lua_gettop(L);
	const int ready = lua_upvalueindex(1);
	for (const Gate &gate : gates) {
		lua_getglobal(L, "pcall");
		lua_pushvalue(L, set_rule_enabled);
		lua_pushstring(L, gate.species);
		lua_pushboolean(L, false);
		lua_call(L, 3, 3);
		const bool called = lua_toboolean(L, -3) != 0;
		const bool disabled = called && lua_toboolean(L, -2) != 0;
		if (disabled) {
			lua_pushboolean(L, true);
			lua_setfield(L, ready, gate.ready_key);
		} else {
			const int detail_index =
					called && lua_toboolean(L, -1) ? lua_gettop(L) : lua_gettop(L) - 1;
			const std::string detail = stringValue(detail_index);
			log("error",
					std::string("[freeminer_earth_mobs] ") + gate.label +
							" anchors disabled: cannot disable generic spawn rule: " +
							detail);
		}
		lua_settop(L, set_rule_enabled);
	}
	lua_settop(L, base);
	return 0;
}
