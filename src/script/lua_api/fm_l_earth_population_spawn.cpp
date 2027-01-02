// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <array>
#include <string>

namespace
{
bool settingEnabled(lua_State *L, const std::string &name, bool fallback)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return fallback;
	}
	lua_getfield(L, -1, "settings");
	const int settings = lua_gettop(L);
	if (!lua_istable(L, settings)) {
		lua_settop(L, base);
		return fallback;
	}
	lua_getfield(L, settings, "get_bool");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return fallback;
	}
	lua_pushvalue(L, settings);
	lua_pushlstring(L, name.data(), name.size());
	lua_pushboolean(L, fallback);
	lua_call(L, 3, 1);
	const bool result = lua_toboolean(L, -1);
	lua_settop(L, base);
	return result;
}

std::string getStringField(lua_State *L, int table, const char *field)
{
	lua_getfield(L, table, field);
	std::string result;
	if (lua_type(L, -1) == LUA_TSTRING) {
		size_t length = 0;
		const char *value = lua_tolstring(L, -1, &length);
		result.assign(value, length);
	}
	lua_pop(L, 1);
	return result;
}

lua_Number getNumberField(lua_State *L, int table, const char *field, lua_Number fallback)
{
	lua_getfield(L, table, field);
	const lua_Number result =
			lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : fallback;
	lua_pop(L, 1);
	return result;
}

bool callNaturalSpawning(lua_State *L, int callback)
{
	if (!lua_isfunction(L, callback))
		return false;
	lua_pushvalue(L, callback);
	lua_call(L, 0, 1);
	const bool enabled = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return enabled;
}

void pushAnchors(
		lua_State *L, int callback, int position, bool with_kind, lua_Integer kind)
{
	lua_pushvalue(L, callback);
	lua_pushvalue(L, position);
	if (with_kind)
		lua_pushinteger(L, kind);
	lua_call(L, with_kind ? 2 : 1, 1);
}

bool spawnProfiles(lua_State *L, int phase, int profiles, int position, int bounded_count,
		int street_anchors, int park_anchors, int shore_anchors, int pasture_anchors,
		int local_count, int pasture_count, int rabbit_count, int anchor_spawn,
		int pasture_spawn, int rabbit_spawn, int unmapped_pasture, int readiness)
{
	const int count = lua_objlen(L, profiles);
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, profiles, i);
		const int profile = lua_gettop(L);
		const std::string profile_phase = getStringField(L, profile, "phase");
		if (profile_phase != (phase == 0 ? "anchor" : "pasture")) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, profile, "ready");
		bool ready = lua_toboolean(L, -1);
		if (lua_type(L, -1) == LUA_TSTRING) {
			const char *key = lua_tostring(L, -1);
			lua_getfield(L, readiness, key);
			ready = lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		const std::string enabled_setting = getStringField(L, profile, "enabled");
		if (!ready ||
				(!enabled_setting.empty() && !settingEnabled(L, enabled_setting, true))) {
			lua_pop(L, 1);
			continue;
		}
		const std::string maximum_setting = getStringField(L, profile, "maximum");
		const lua_Number default_max = getNumberField(L, profile, "default", 0);
		const lua_Number cap = getNumberField(L, profile, "cap", 0);
		lua_pushvalue(L, bounded_count);
		lua_pushlstring(L, maximum_setting.data(), maximum_setting.size());
		lua_pushnumber(L, default_max);
		lua_pushnumber(L, cap);
		lua_call(L, 3, 1);
		const lua_Number maximum = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (maximum <= 0) {
			lua_pop(L, 1);
			continue;
		}
		const std::string species = getStringField(L, profile, "species");
		const std::string count_mode = getStringField(L, profile, "count_mode");
		int count_callback = local_count;
		if (count_mode == "pasture")
			count_callback = pasture_count;
		else if (count_mode == "rabbit")
			count_callback = rabbit_count;
		lua_pushvalue(L, count_callback);
		lua_pushvalue(L, position);
		int count_args = 1;
		if (count_mode != "rabbit") {
			lua_pushlstring(L, species.data(), species.size());
			count_args = 2;
		}
		lua_call(L, count_args, 1);
		const lua_Number active = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (active >= maximum) {
			lua_pop(L, 1);
			continue;
		}
		const std::string area = getStringField(L, profile, "area");
		const lua_Integer kind =
				static_cast<lua_Integer>(getNumberField(L, profile, "kind", 0));
		int anchor_callback = pasture_anchors;
		bool with_kind = false;
		if (area == "street")
			anchor_callback = street_anchors;
		else if (area == "park")
			anchor_callback = park_anchors;
		else if (area == "shore") {
			anchor_callback = shore_anchors;
			with_kind = true;
		}
		pushAnchors(L, anchor_callback, position, with_kind, kind);
		const int entries = lua_gettop(L);
		if (!lua_istable(L, entries)) {
			lua_pop(L, 2);
			continue;
		}
		const std::string spawn_mode = getStringField(L, profile, "spawn_mode");
		const int spawn_callback =
				spawn_mode == "rabbit"
						? rabbit_spawn
						: (spawn_mode == "pasture" ? pasture_spawn : anchor_spawn);
		for (int entry_index = 1, entry_count = lua_objlen(L, entries);
				entry_index <= entry_count; ++entry_index) {
			lua_rawgeti(L, entries, entry_index);
			const int entry = lua_gettop(L);
			lua_pushvalue(L, spawn_callback);
			lua_pushvalue(L, entry);
			int spawn_args = 1;
			if (spawn_mode != "rabbit") {
				lua_pushlstring(L, species.data(), species.size());
				spawn_args = 2;
			}
			lua_call(L, spawn_args, 1);
			const bool spawned = lua_toboolean(L, -1);
			lua_pop(L, 2);
			if (spawned) {
				lua_pop(L, 2); // Entries and profile.
				return true;
			}
		}
		if (spawn_mode == "rabbit" && lua_objlen(L, entries) == 0) {
			const std::string unmapped_setting =
					getStringField(L, profile, "unmapped_setting");
			if (!unmapped_setting.empty() && settingEnabled(L, unmapped_setting, true)) {
				lua_pushvalue(L, unmapped_pasture);
				lua_pushvalue(L, position);
				lua_call(L, 1, 1);
				const int entry = lua_gettop(L);
				if (!lua_isnil(L, entry)) {
					lua_pushvalue(L, rabbit_spawn);
					lua_pushvalue(L, entry);
					lua_call(L, 1, 1);
					const bool spawned = lua_toboolean(L, -1);
					lua_pop(L, 1);
					if (spawned) {
						lua_pop(L, 3); // Fallback entry, entries and profile.
						return true;
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 2); // Entries and profile.
	}
	return false;
}
} // namespace

int ModApiFmMob::l_native_earth_mob_population_spawn_profiles(lua_State *L)
{
	struct Profile
	{
		const char *phase;
		const char *area;
		int kind;
		const char *count_mode;
		const char *spawn_mode;
		const char *species;
		const char *ready;
		bool ready_default;
		const char *enabled;
		const char *maximum;
		int default_max;
		int cap;
		const char *unmapped_setting;
	};
	static constexpr std::array<Profile, 14> profiles{{
			{"anchor", "street", 0, "wildlife", "anchor", "freeminer:cat", nullptr, true,
					"fm_earth_mob_cats", "fm_earth_mob_max_cats", 6, 32, nullptr},
			{"anchor", "street", 0, "wildlife", "anchor", "freeminer:rat", "rat", false,
					"fm_earth_mob_rats", "fm_earth_mob_max_rats", 8, 32, nullptr},
			{"anchor", "park", 0, "wildlife", "anchor", "freeminer:bird", "bird", false,
					"fm_earth_mob_birds", "fm_earth_mob_max_birds", 6, 32, nullptr},
			{"anchor", "shore", 8, "wildlife", "anchor", "freeminer:reed_bird",
					"reed_bird", false, "fm_earth_mob_reed_birds",
					"fm_earth_mob_max_reed_birds", 4, 16, nullptr},
			{"anchor", "shore", 9, "wildlife", "anchor", "freeminer:gull", "gull", false,
					"fm_earth_mob_gulls", "fm_earth_mob_max_gulls", 3, 16, nullptr},
			{"anchor", "shore", 8, "wildlife", "anchor", "freeminer:reed_fish",
					"reed_fish", false, "fm_earth_mob_reed_fish",
					"fm_earth_mob_max_reed_fish", 3, 16, nullptr},
			{"anchor", "shore", 9, "wildlife", "anchor", "freeminer:clownfish",
					"clownfish", false, "fm_earth_mob_clownfish",
					"fm_earth_mob_max_clownfish", 2, 16, nullptr},
			{"pasture", "pasture", 0, "rabbit", "rabbit", "freeminer:rabbit", "rabbit",
					false, nullptr, "fm_earth_mob_max_rabbits", 4, 32,
					"fm_earth_mob_unmapped_rabbits"},
			{"pasture", "pasture", 0, "pasture", "pasture", "freeminer:snow_hare",
					"snow_hare", false, "fm_earth_mob_snow_hares",
					"fm_earth_mob_max_snow_hares", 2, 16, nullptr},
			{"pasture", "pasture", 0, "pasture", "pasture", "freeminer:dune_hare",
					"dune_hare", false, "fm_earth_mob_dune_hares",
					"fm_earth_mob_max_dune_hares", 2, 16, nullptr},
			{"pasture", "pasture", 0, "pasture", "pasture", "freeminer:desert_fox",
					"desert_fox", false, "fm_earth_mob_desert_foxes",
					"fm_earth_mob_max_desert_foxes", 1, 16, nullptr},
			{"pasture", "pasture", 0, "pasture", "pasture", "freeminer:cliff_goat",
					"cliff_goat", false, "fm_earth_mob_cliff_goats",
					"fm_earth_mob_max_cliff_goats", 2, 16, nullptr},
			{"pasture", "pasture", 0, "pasture", "pasture", "freeminer:sheep", "sheep",
					false, "fm_earth_mob_sheep", "fm_earth_mob_max_sheep", 3, 16,
					nullptr},
			{"pasture", "pasture", 0, "pasture", "pasture", "freeminer:cow", "cow", false,
					"fm_earth_mob_cows", "fm_earth_mob_max_cows", 3, 16, nullptr},
	}};
	auto setString = [&](const char *key, const char *value) {
		if (!value)
			return;
		lua_pushstring(L, value);
		lua_setfield(L, -2, key);
	};
	lua_createtable(L, static_cast<int>(profiles.size()), 0);
	for (size_t i = 0; i < profiles.size(); ++i) {
		const Profile &profile = profiles[i];
		lua_createtable(L, 0, 12);
		setString("phase", profile.phase);
		setString("area", profile.area);
		lua_pushinteger(L, profile.kind);
		lua_setfield(L, -2, "kind");
		setString("count_mode", profile.count_mode);
		setString("spawn_mode", profile.spawn_mode);
		setString("species", profile.species);
		if (profile.ready) {
			setString("ready", profile.ready);
		} else {
			lua_pushboolean(L, profile.ready_default);
			lua_setfield(L, -2, "ready");
		}
		setString("enabled", profile.enabled);
		setString("maximum", profile.maximum);
		lua_pushinteger(L, profile.default_max);
		lua_setfield(L, -2, "default");
		lua_pushinteger(L, profile.cap);
		lua_setfield(L, -2, "cap");
		setString("unmapped_setting", profile.unmapped_setting);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	return 1;
}

int ModApiFmMob::l_native_earth_mob_population_spawn_step(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);  // Player position.
	luaL_checktype(L, 20, LUA_TTABLE); // Species profiles.
	luaL_checktype(L, 21, LUA_TTABLE); // Live scheduler readiness state.
	if (lua_toboolean(L, 2)) {
		pushAnchors(L, 5, 1, false, 0);
		const int anchors = lua_gettop(L);
		if (lua_istable(L, anchors) && lua_objlen(L, anchors) > 0) {
			lua_pushvalue(L, 6);
			lua_pushvalue(L, 1);
			lua_pushvalue(L, anchors);
			lua_call(L, 2, 1);
			const lua_Number target = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (target > 0) {
				lua_pushvalue(L, 7);
				lua_pushvalue(L, 1);
				lua_pushvalue(L, anchors);
				lua_call(L, 2, 1);
				const lua_Number active = lua_tonumber(L, -1);
				lua_pop(L, 1);
				if (active < target) {
					for (int i = 1, count = lua_objlen(L, anchors); i <= count; ++i) {
						lua_rawgeti(L, anchors, i);
						const int entry = lua_gettop(L);
						lua_pushvalue(L, 8);
						lua_pushvalue(L, entry);
						lua_pushvalue(L, anchors);
						lua_call(L, 2, 1);
						const bool spawned = lua_toboolean(L, -1);
						lua_pop(L, 2); // Result and entry.
						if (spawned) {
							lua_pop(L, 1); // Anchors.
							lua_pushboolean(L, true);
							return 1;
						}
					}
				}
			}
		}
		lua_pop(L, 1); // Anchors.
	}
	if (lua_toboolean(L, 3)) {
		if (callNaturalSpawning(L, 4) && spawnProfiles(L, 0, 20, 1, 19, 5, 9, 10, 11, 12,
												 13, 14, 15, 16, 17, 18, 21)) {
			lua_pushboolean(L, true);
			return 1;
		}
		if (callNaturalSpawning(L, 4) && spawnProfiles(L, 1, 20, 1, 19, 5, 9, 10, 11, 12,
												 13, 14, 15, 16, 17, 18, 21)) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_population_spawn_tick(lua_State *L)
{
	luaL_checkstack(L, 32, "Earth population spawn tick stack");
	luaL_checktype(L, 1, LUA_TTABLE); // Persistent population tick state.
	luaL_checktype(L, 2, LUA_TTABLE); // Spawn dependencies and species profiles.
	const int state = 1;
	const int deps = 2;
	const bool citizens_enabled = settingEnabled(L, "fm_earth_mob_citizens", true);
	const bool wildlife_enabled = settingEnabled(L, "fm_earth_mob_wildlife", true);
	if (!citizens_enabled && !wildlife_enabled) {
		lua_pushboolean(L, false);
		return 1;
	}

	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "get_connected_players");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_call(L, 0, 1);
	const int players = lua_gettop(L);
	if (!lua_istable(L, players) || lua_objlen(L, players) == 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int count = static_cast<int>(lua_objlen(L, players));
	lua_getfield(L, state, "player_cursor");
	const int previous = static_cast<int>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	const int cursor = previous % count + 1;
	lua_pushinteger(L, cursor);
	lua_setfield(L, state, "player_cursor");
	lua_rawgeti(L, players, cursor);
	const int player = lua_gettop(L);
	if (lua_isnil(L, player)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, player, "get_pos");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	const int position = lua_gettop(L);
	if (!lua_istable(L, position)) {
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushcfunction(L, l_native_earth_mob_population_spawn_step);
	lua_pushvalue(L, position);
	lua_pushboolean(L, citizens_enabled);
	lua_pushboolean(L, wildlife_enabled);
	lua_getfield(L, core, "native_mob_natural_spawning_enabled");
	for (const char *field : {"nearby_street_anchors", "citizen_population_target",
				 "active_pedestrian_count", "spawn_pedestrian", "nearby_parks",
				 "nearby_shore_anchors", "nearby_pasture_anchors",
				 "active_local_wildlife_count", "active_pasture_species_count",
				 "active_rabbit_count", "spawn_anchor_wildlife", "spawn_pasture_species",
				 "spawn_pasture_rabbit", "unmapped_pasture_entry",
				 "bounded_count_setting", "profiles", "scheduler_ready"})
		lua_getfield(L, deps, field);
	lua_call(L, 21, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_population_spawn_periodic(lua_State *L)
{
	lua_settop(L, 0);
	lua_pushcfunction(L, l_native_earth_mob_population_spawn_tick);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, lua_upvalueindex(2));
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_population_spawn_register(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Persistent population tick state.
	luaL_checktype(L, 2, LUA_TTABLE); // Spawn dependencies and species profiles.
	const lua_Number interval = luaL_optnumber(L, 3, 10.0);
	const lua_Number max_dtime = luaL_optnumber(L, 4, 10.0);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_native_periodic_step");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushnumber(L, interval);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_earth_mob_population_spawn_periodic, 2);
	lua_pushnumber(L, max_dtime);
	lua_call(L, 3, 1);
	return 1;
}
