// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_converter.h"
#include "gamedef.h"
#include "log.h"
#include "server/fm_mob_limits.h"
#include "serverenvironment.h"
#include "servermap.h"
#include "scripting_server.h"
#include "util/numeric.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <string>
#include <string_view>

namespace
{
bool number_field(lua_State *L, int table, const char *name, double &value,
		bool optional = false, double fallback = 0)
{
	lua_getfield(L, table, name);
	if (optional &&
			(lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1)))) {
		value = fallback;
		lua_pop(L, 1);
		return true;
	}
	const bool valid =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
	if (valid)
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid;
}

int reason(lua_State *L, const char *message)
{
	if (message)
		lua_pushstring(L, message);
	else
		lua_pushnil(L);
	return 1;
}
}

int ModApiFmMob::l_native_earth_wildlife_climate_bounds(lua_State *L)
{
	if (!lua_istable(L, 1))
		return reason(L, nullptr);
	double min_temp, max_temp, min_humidity, max_humidity;
	if (!number_field(L, 1, "spawn_min_temperature", min_temp) ||
			!number_field(L, 1, "spawn_max_temperature", max_temp) ||
			!number_field(L, 1, "spawn_min_humidity", min_humidity, true, 0) ||
			!number_field(L, 1, "spawn_max_humidity", max_humidity, true, 100) ||
			min_temp > max_temp || min_humidity < 0 || max_humidity > 100 ||
			min_humidity > max_humidity)
		return reason(L, nullptr);
	lua_createtable(L, 0, 4);
	lua_pushnumber(L, min_temp);
	lua_setfield(L, -2, "min_temperature");
	lua_pushnumber(L, max_temp);
	lua_setfield(L, -2, "max_temperature");
	lua_pushnumber(L, min_humidity);
	lua_setfield(L, -2, "min_humidity");
	lua_pushnumber(L, max_humidity);
	lua_setfield(L, -2, "max_humidity");
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_climate_reason(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TTABLE);
	double min_temp, max_temp, min_humidity, max_humidity;
	if (!number_field(L, 2, "min_temperature", min_temp) ||
			!number_field(L, 2, "max_temperature", max_temp) ||
			!number_field(L, 2, "min_humidity", min_humidity) ||
			!number_field(L, 2, "max_humidity", max_humidity))
		return reason(L, "invalid_climate_bounds");
	lua_pushcfunction(L, l_get_native_mob_heat);
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	const bool valid_heat =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
	const double heat = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!valid_heat)
		return reason(L, "temperature_unavailable");
	if (heat < min_temp || heat > max_temp)
		return reason(L, "temperature_outside_species_range");
	if (min_humidity > 0 || max_humidity < 100) {
		lua_pushcfunction(L, l_get_native_mob_humidity);
		lua_pushvalue(L, 1);
		lua_call(L, 1, 1);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		const double humidity = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return reason(L, "humidity_unavailable");
		if (humidity < min_humidity || humidity > max_humidity)
			return reason(L, "humidity_outside_species_range");
	}
	return reason(L, nullptr);
}

int ModApiFmMob::l_native_earth_wildlife_latitude_reason(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::string_view species(luaL_checkstring(L, 2));
	if (species != "freeminer:cliff_goat" && species != "freeminer:snow_hare" &&
			species != "freeminer:dune_hare" && species != "freeminer:desert_fox")
		return reason(L, nullptr);
	double latitude, longitude;
	const bool valid_lat =
			number_field(L, 1, "latitude", latitude) && latitude >= -90 && latitude <= 90;
	if (species == "freeminer:cliff_goat") {
		const bool valid_lon = number_field(L, 1, "longitude", longitude) &&
							   longitude >= -180 && longitude <= 180;
		return reason(L,
				valid_lat && valid_lon ? nullptr : "geographic_coordinates_unavailable");
	}
	if (!valid_lat)
		return reason(L, "geographic_latitude_unavailable");
	const double limit = luaL_checknumber(L, 3);
	const double absolute = std::abs(latitude);
	if (species == "freeminer:snow_hare" && absolute < limit)
		return reason(L, "outside_cold_latitude_range");
	if (species == "freeminer:dune_hare" && absolute > limit)
		return reason(L, "outside_dune_latitude_range");
	if (species == "freeminer:desert_fox" && absolute > limit)
		return reason(L, "outside_desert_fox_region");
	return reason(L, nullptr);
}

int ModApiFmMob::l_native_earth_wildlife_pasture_candidates(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::string_view species(luaL_checkstring(L, 2));
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	luaL_checknumber(L, 5);
	lua_getfield(L, 1, "pos");
	const v3opos_t origin = check_v3o(L, -1);
	lua_pop(L, 1);
	lua_newtable(L);
	const int candidates = lua_gettop(L);
	lua_newtable(L);
	const int failures = lua_gettop(L);
	constexpr int offsets[][2] = {
			{0, 0}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}, {2, 2}, {-2, 2}, {2, -2}, {-2, -2}};
	int count = 0;
	for (const auto &offset : offsets) {
		lua_createtable(L, 0, 3);
		const int candidate = lua_gettop(L);
		lua_pushnumber(L, origin.X + offset[0]);
		lua_setfield(L, candidate, "x");
		lua_pushnumber(L, origin.Y);
		lua_setfield(L, candidate, "y");
		lua_pushnumber(L, origin.Z + offset[1]);
		lua_setfield(L, candidate, "z");
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 1);
		lua_pushliteral(L, "");
		lua_pushvalue(L, 2);
		lua_pushvalue(L, candidate);
		lua_call(L, 4, 2);
		const bool clear = lua_toboolean(L, -2);
		if (!clear) {
			lua_setfield(L, failures, "site_reason");
			lua_pop(L, 2); // clear and candidate
			continue;
		}
		lua_pop(L, 2);
		lua_pushboolean(L, true);
		lua_setfield(L, failures, "saw_site");
		lua_pushcfunction(L, l_native_earth_wildlife_pasture_floor);
		lua_pushvalue(L, candidate);
		lua_call(L, 1, 1);
		const bool pasture = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!pasture) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushboolean(L, true);
		lua_setfield(L, failures, "saw_pasture");
		if (species == "freeminer:cliff_goat") {
			lua_pushcfunction(L, l_native_earth_wildlife_cliff_habitat);
			lua_pushvalue(L, candidate);
			lua_pushvalue(L, 5);
			lua_call(L, 2, 1);
			if (lua_toboolean(L, -1)) {
				lua_setfield(L, failures, "habitat_reason");
				lua_pop(L, 1);
				continue;
			}
			lua_pop(L, 1);
		}
		lua_pushcfunction(L, l_native_earth_wildlife_climate_reason);
		lua_pushvalue(L, candidate);
		lua_pushvalue(L, 3);
		lua_call(L, 2, 1);
		if (lua_toboolean(L, -1)) {
			lua_setfield(L, failures, "climate_reason");
			lua_pop(L, 1);
			continue;
		}
		lua_pop(L, 1);
		lua_rawseti(L, candidates, ++count); // consumes candidate
	}
	if (count) {
		lua_pushvalue(L, candidates);
		return 1;
	}
	lua_pushnil(L);
	lua_pushvalue(L, failures);
	return 2;
}

int ModApiFmMob::l_native_earth_wildlife_pasture_floor(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	const v3opos_t position = check_v3o(L, 1);
	const double limit = fm_mob_limits::max_position_nodes - 2;
	if (!env || !std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit ||
			std::abs(position.Y) > limit || std::abs(position.Z) > limit) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t floor_pos = oposToPos(position * BS, BS) - v3pos_t(0, 1, 0);
	const MapNode node = env->getMap().getNodeTry(floor_pos);
	if (node.getContent() == CONTENT_IGNORE) {
		lua_pushboolean(L, false);
		return 1;
	}
	const ContentFeatures &features = env->getGameDef()->ndef()->get(node);
	lua_pushboolean(L, features.name.find("grass") != std::string::npos ||
							   features.getGroup("mob_forage") > 0 ||
							   features.getGroup("spreading_dirt_type") > 0 ||
							   features.getGroup("earth_pasture") > 0);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_cliff_habitat(lua_State *L)
{
	const v3opos_t position = check_v3o(L, 1);
	const double minimum = luaL_checknumber(L, 2);
	if (position.Y < minimum)
		return reason(L, "below_cliff_goat_minimum_elevation");
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	const double limit = fm_mob_limits::max_position_nodes - 2;
	if (!env || !std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit ||
			std::abs(position.Y) > limit || std::abs(position.Z) > limit)
		return reason(L, "cliff_slope_probe_unavailable");
	lua_pushcfunction(L, l_native_mob_spawn_surface_slope);
	lua_pushvalue(L, 1);
	lua_pushnumber(L, 1);
	lua_pushnumber(L, 3);
	lua_newtable(L);
	if (lua_pcall(L, 4, 1, 0) != 0 || !lua_isboolean(L, -1)) {
		lua_pop(L, 1);
		return reason(L, "cliff_slope_probe_unavailable");
	}
	const bool suitable = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!suitable)
		return reason(L, "unsuitable_cliff_surface_slope");
	const v3pos_t center = oposToPos(position * BS, BS);
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	constexpr int offsets[][2] = {
			{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
	bool unloaded = false;
	for (const auto &offset : offsets) {
		for (pos_t dy = -1; dy <= 1; ++dy) {
			const v3pos_t probe = center + v3pos_t(offset[0], dy, offset[1]);
			const MapNode node = env->getMap().getNodeTry(probe);
			if (node.getContent() == CONTENT_IGNORE ||
					node.getContent() == CONTENT_UNKNOWN) {
				unloaded = true;
				continue;
			}
			const ContentFeatures &features = ndef->get(node);
			const std::string &name = features.name;
			const bool rock = features.getGroup("mob_natural_stone") > 0 ||
							  features.getGroup("stone") > 0 || name == "default:stone" ||
							  name == "default:desert_stone" ||
							  name == "default:sandstone" ||
							  name == "default:desert_sandstone" ||
							  name == "default:silver_sandstone" ||
							  name.rfind("default:stone_with_", 0) == 0;
			if (features.walkable && features.liquid_type == LIQUID_NONE &&
					features.damage_per_second <= 0 && rock &&
					!env->getScriptIface()->fm_mob_IsProtected(probe))
				return reason(L, nullptr);
		}
	}
	return reason(L, unloaded ? "cliff_rock_unloaded" : "no_exposed_cliff_rock");
}

int ModApiFmMob::l_native_earth_wildlife_marker_ready(lua_State *L)
{
	size_t length = 0;
	const char *marker_data = luaL_checklstring(L, 1, &length);
	const std::string_view marker(marker_data, length);
	const double now = luaL_checknumber(L, 2);
	const double retry = luaL_checknumber(L, 3);
	const double delay = luaL_checknumber(L, 4);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	luaL_checktype(L, 6, LUA_TSTRING);
	auto timestamp = [](std::string_view value, std::string_view prefix, double &out) {
		if (value.substr(0, prefix.size()) != prefix || value.size() == prefix.size())
			return false;
		value.remove_prefix(prefix.size());
		for (char c : value) {
			if (c < '0' || c > '9')
				return false;
		}
		const std::string digits(value);
		out = std::strtod(digits.c_str(), nullptr);
		return true;
	};
	auto write_marker = [&](bool missing) {
		lua_pushvalue(L, 5);
		lua_pushvalue(L, 6);
		if (missing) {
			lua_pushliteral(L, "missing:");
			lua_pushvalue(L, 2);
			lua_concat(L, 2);
		} else {
			lua_pushliteral(L, "");
		}
		lua_call(L, 2, 1);
		const bool ok = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return ok;
	};
	double since;
	if (timestamp(marker, "pending:", since)) {
		if (since <= now && now - since < retry) {
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushboolean(L, write_marker(false));
		return 1;
	}
	if (marker.empty()) {
		lua_pushboolean(L, true);
		return 1;
	}
	if (marker == "active" || marker == "1" || marker.substr(0, 7) == "active:" ||
			!timestamp(marker, "missing:", since) || now < since) {
		write_marker(true);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, now - since >= delay);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_anchor_candidates(lua_State *L)
{
	const v3opos_t origin = check_v3o(L, 1);
	const std::string_view species(luaL_checkstring(L, 2));
	const bool aquatic = lua_toboolean(L, 3);
	constexpr int offsets[][2] = {
			{0, 0}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}, {2, 2}, {-2, 2}, {2, -2}, {-2, -2}};
	lua_newtable(L);
	const int result = lua_gettop(L);
	int count = 0;
	auto add = [&](int dx, int dy, int dz) {
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, origin.X + dx);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, origin.Y + dy);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, origin.Z + dz);
		lua_setfield(L, -2, "z");
		lua_rawseti(L, result, ++count);
	};
	if (species == "freeminer:rat") {
		add(2, 0, 0);
		add(-2, 0, 0);
		add(0, 0, 2);
		add(0, 0, -2);
	} else if (aquatic) {
		for (const auto &offset : offsets)
			for (int dy = 0; dy >= -2; --dy)
				add(offset[0], dy, offset[1]);
	} else {
		add(0, 0, 0);
	}
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_unmapped_pasture(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || !lua_istable(L, 1))
		return reason(L, nullptr);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	double center_x, center_y, center_z;
	if (!number_field(L, 1, "x", center_x) || !number_field(L, 1, "y", center_y) ||
			!number_field(L, 1, "z", center_z))
		return reason(L, nullptr);
	const double cell_x = std::floor(center_x / 64);
	const double cell_z = std::floor(center_z / 64);
	const double x = cell_x * 64 + 32, z = cell_z * 64 + 32;
	const double limit = fm_mob_limits::max_position_nodes;
	if (std::abs(x) >= limit - 3 || std::abs(z) >= limit - 3)
		return reason(L, nullptr);
	const double dx = x - center_x, dz = z - center_z;
	const double distance2 = dx * dx + dz * dz;
	if (distance2 < 20 * 20 || distance2 > 32 * 32)
		return reason(L, nullptr);
	const double top = std::min(std::floor(center_y + 8), limit - 2);
	const double bottom = std::max(std::floor(center_y - 32), -limit + 2);
	if (top < bottom || top < -limit + 2 || bottom > limit - 2)
		return reason(L, nullptr);
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	v3pos_t point;
	bool found = false;
	for (pos_t y = static_cast<pos_t>(top); y >= static_cast<pos_t>(bottom); --y) {
		const v3pos_t floor(static_cast<pos_t>(x), y, static_cast<pos_t>(z));
		const v3pos_t above = floor + v3pos_t(0, 1, 0);
		const MapNode node = env->getMap().getNodeTry(floor);
		const MapNode air = env->getMap().getNodeTry(above);
		if (node.getContent() == CONTENT_IGNORE || node.getContent() == CONTENT_UNKNOWN ||
				air.getContent() != CONTENT_AIR)
			continue;
		const ContentFeatures &features = ndef->get(node);
		const bool pasture = features.name.find("grass") != std::string::npos ||
							 features.getGroup("mob_forage") > 0 ||
							 features.getGroup("spreading_dirt_type") > 0 ||
							 features.getGroup("earth_pasture") > 0;
		if (!features.walkable || features.liquid_type != LIQUID_NONE || !pasture ||
				env->getScriptIface()->fm_mob_IsProtected(floor) ||
				env->getScriptIface()->fm_mob_IsProtected(above))
			continue;
		point = above;
		found = true;
		break;
	}
	if (!found)
		return reason(L, nullptr);
	lua_pushvalue(L, 2);
	push_v3pos(L, point);
	lua_pushinteger(L, 5);
	lua_pushinteger(L, 96);
	lua_pushinteger(L, 128);
	lua_call(L, 4, 1);
	if (!lua_istable(L, -1) || lua_objlen(L, -1) > 0)
		return reason(L, nullptr);
	lua_pop(L, 1);
	lua_createtable(L, 0, 3);
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, 5);
	lua_setfield(L, -2, "kind");
	push_v3pos(L, point);
	lua_setfield(L, -2, "pos");
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "terrain_fallback");
	lua_setfield(L, -2, "anchor");
	const std::string key = "terrain_" + std::to_string(static_cast<int>(cell_x)) + "_" +
							std::to_string(static_cast<int>(cell_z));
	lua_pushlstring(L, key.data(), key.size());
	lua_setfield(L, -2, "key");
	lua_pushnumber(L, distance2);
	lua_setfield(L, -2, "distance2");
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_shore_habitat(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	const v3opos_t position = check_v3o(L, 1);
	const std::string_view species(luaL_checkstring(L, 2));
	const double limit = fm_mob_limits::max_position_nodes - 2;
	if (!env || !std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit ||
			std::abs(position.Y) > limit || std::abs(position.Z) > limit)
		return reason(L, "shore_floor_unloaded");
	const v3pos_t floor = oposToPos(position * BS, BS) - v3pos_t(0, 1, 0);
	const MapNode node = env->getMap().getNodeTry(floor);
	if (node.getContent() == CONTENT_IGNORE || node.getContent() == CONTENT_UNKNOWN)
		return reason(L, "shore_floor_unloaded");
	const ContentFeatures &features = env->getGameDef()->ndef()->get(node);
	if (species == "freeminer:reed_bird") {
		if (features.getGroup("soil") <= 0)
			return reason(L, "unsuitable_reed_shore_soil");
	} else if (species == "freeminer:gull") {
		if (features.name != "default:gravel" && features.name != "default:sand" &&
				features.getGroup("sand") <= 0)
			return reason(L, "unsuitable_gull_shore_substrate");
	} else {
		return reason(L, "shore_species_mismatch");
	}
	lua_pushcfunction(L, l_native_mob_spawn_geometry);
	lua_pushvalue(L, 1);
	push_v3pos(L, floor);
	lua_pushboolean(L, true);
	lua_pushboolean(L, false);
	lua_pushinteger(L, 0);
	lua_pushinteger(L, 0);
	if (lua_pcall(L, 6, 1, 0) != 0 || !lua_isboolean(L, -1)) {
		lua_pop(L, 1);
		return reason(L, "shore_water_probe_unavailable");
	}
	const bool water = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return reason(L, water ? nullptr : "no_adjacent_shore_water");
}

int ModApiFmMob::l_native_earth_wildlife_spawn_candidates(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const char *species = luaL_checkstring(L, 2);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TSTRING);
	const char *anchor_key = luaL_checkstring(L, 5);
	luaL_checknumber(L, 6);
	const char *kind = luaL_checkstring(L, 7);
	for (int i = 8; i <= 10; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	lua_pushliteral(L, "pending:");
	lua_pushvalue(L, 6);
	lua_concat(L, 2);
	const int pending = lua_gettop(L);
	lua_pushvalue(L, 8);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, pending);
	lua_call(L, 2, 1);
	const bool reserved = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!reserved) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int count = lua_objlen(L, 1);
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		const int position = lua_gettop(L);
		lua_pushcfunction(L, l_add_native_mob);
		lua_pushvalue(L, position);
		lua_pushvalue(L, 2);
		lua_createtable(L, 0, 2);
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "wild");
		lua_pushvalue(L, 3);
		lua_setfield(L, -2, "home");
		if (lua_pcall(L, 3, 2, 0) != 0) {
			warningstream << "[freeminer_earth_mobs] uncertain " << kind << " spawn for "
						  << species << " at anchor " << anchor_key
						  << "; retaining pending marker" << std::endl;
			lua_pushboolean(L, false);
			return 1;
		}
		if (lua_toboolean(L, -2)) {
			lua_pushvalue(L, 10);
			lua_pushvalue(L, 4);
			lua_pushvalue(L, -4); // inserted object
			lua_pushvalue(L, 2);
			lua_pushvalue(L, 5);
			lua_call(L, 4, 1);
			const bool finalized = lua_toboolean(L, -1);
			if (finalized)
				actionstream << "[freeminer_earth_mobs] spawned " << species << " from "
							 << kind << " anchor " << anchor_key << std::endl;
			lua_pushboolean(L, finalized);
			return 1;
		}
		const char *failure = lua_tostring(L, -1);
		const bool retry =
				failure && std::string_view(failure) == "active_object_insertion_failed";
		lua_pop(L, 3); // candidate, object, reason
		if (!retry)
			break;
	}
	lua_pushvalue(L, 9);
	lua_pushvalue(L, 4);
	lua_call(L, 1, 1);
	const bool unchanged = lua_equal(L, -1, pending);
	lua_pop(L, 1);
	if (unchanged) {
		lua_pushvalue(L, 8);
		lua_pushvalue(L, 4);
		lua_pushliteral(L, "");
		lua_call(L, 2, 1);
		if (!lua_toboolean(L, -1))
			warningstream << "[freeminer_earth_mobs] could not clear rejected " << kind
						  << " spawn marker for " << species << " at anchor "
						  << anchor_key << std::endl;
		lua_pop(L, 1);
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_filter_candidates(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::string_view species(luaL_checkstring(L, 2));
	luaL_checktype(L, 3, LUA_TTABLE);
	const bool aquatic = lua_toboolean(L, 4);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	if (aquatic)
		luaL_checktype(L, 6, LUA_TFUNCTION);
	lua_newtable(L);
	const int result = lua_gettop(L);
	int accepted = 0;
	for (int i = 1, count = lua_objlen(L, 1); i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		const int candidate = lua_gettop(L);
		bool valid = true, rejected = false;
		if (aquatic) {
			lua_pushvalue(L, 6);
			lua_pushvalue(L, 2);
			lua_pushvalue(L, candidate);
			lua_call(L, 2, 1);
			rejected = lua_toboolean(L, -1);
			lua_pop(L, 1);
		} else {
			lua_pushvalue(L, 5);
			lua_createtable(L, 0, 1);
			lua_pushvalue(L, candidate);
			lua_setfield(L, -2, "pos");
			lua_pushliteral(L, "");
			lua_pushvalue(L, 2);
			lua_pushvalue(L, candidate);
			lua_call(L, 4, 1);
			valid = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (species == "freeminer:reed_bird" || species == "freeminer:gull") {
				lua_pushcfunction(L, l_native_earth_wildlife_shore_habitat);
				lua_pushvalue(L, candidate);
				lua_pushvalue(L, 2);
				lua_call(L, 2, 1);
				rejected = lua_toboolean(L, -1);
				lua_pop(L, 1);
			}
		}
		if (valid && !rejected) {
			lua_pushcfunction(L, l_native_earth_wildlife_climate_reason);
			lua_pushvalue(L, candidate);
			lua_pushvalue(L, 3);
			lua_call(L, 2, 1);
			rejected = lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		if (valid && !rejected)
			lua_rawseti(L, result, ++accepted);
		else
			lua_pop(L, 1);
	}
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_aquatic_habitat(lua_State *L)
{
	const std::string_view species(luaL_checkstring(L, 1));
	luaL_checktype(L, 2, LUA_TTABLE);
	lua_pushcfunction(L, l_native_earth_mob_aquatic_site);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 2, 2);
	if (!lua_toboolean(L, -2)) {
		lua_pushvalue(L, -1);
		return 1;
	}
	lua_pop(L, 2);
	lua_pushcfunction(L, l_native_mob_spawn_water_depth);
	lua_pushvalue(L, 2);
	lua_pushinteger(L, 1);
	lua_pushinteger(L, species == "freeminer:reed_fish" ? 5 : 8);
	lua_newtable(L);
	if (lua_pcall(L, 4, 1, 0) != 0 || !lua_isboolean(L, -1)) {
		lua_pop(L, 1);
		return reason(L, "water_depth_probe_unavailable");
	}
	const bool suitable = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return reason(L, suitable ? nullptr : "unsuitable_water_depth_or_floor");
}

int ModApiFmMob::l_native_earth_wildlife_prepare_spawn(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::string species(luaL_checkstring(L, 2));
	const bool pasture = lua_toboolean(L, 3);
	luaL_checknumber(L, 4);
	luaL_checknumber(L, 5);
	luaL_checknumber(L, 6);
	for (int i = 7; i <= 10; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	lua_getfield(L, 1, "distance2");
	const double distance = luaL_checknumber(L, -1);
	lua_pop(L, 1);
	const double minimum = pasture ? 20 * 20 : 16 * 16;
	const double maximum = pasture ? 32 * 32 : 36 * 36;
	if (distance < minimum || distance > maximum)
		return reason(L, nullptr);
	lua_getfield(L, 1, "anchor");
	luaL_checktype(L, -1, LUA_TTABLE);
	const int anchor = lua_gettop(L);
	lua_getfield(L, anchor, "pos");
	luaL_checktype(L, -1, LUA_TTABLE);
	const int home = lua_gettop(L);
	lua_getfield(L, 1, "key");
	const char *anchor_key = luaL_checkstring(L, -1);
	std::string key = "wildlife:" + species + ":" + anchor_key;
	std::replace(key.begin() + 9, key.begin() + 9 + species.size(), ':', '_');
	lua_pop(L, 1);
	lua_pushlstring(L, key.data(), key.size());
	const int marker_key = lua_gettop(L);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, marker_key);
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1))
		return reason(L, nullptr);
	const int marker = lua_gettop(L);
	size_t length = 0;
	const char *data = luaL_checklstring(L, marker, &length);
	const std::string_view value(data, length);
	lua_pushvalue(L, 9);
	lua_pushvalue(L, home);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, home);
	if (pasture)
		lua_getfield(L, anchor, "terrain_fallback");
	else
		lua_pushnil(L);
	if (value.size() > 7 && value.substr(0, 7) == "active:")
		lua_pushlstring(L, value.data() + 7, value.size() - 7);
	else
		lua_pushnil(L);
	lua_call(L, 5, 1);
	if (lua_isnil(L, -1))
		return reason(L, nullptr);
	if (lua_toboolean(L, -1)) {
		lua_pushvalue(L, 10);
		lua_pushvalue(L, marker_key);
		lua_pushvalue(L, -3);
		lua_call(L, 2, 0);
		return reason(L, nullptr);
	}
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_earth_wildlife_marker_ready);
	lua_pushvalue(L, marker);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 6);
	lua_pushvalue(L, 8);
	lua_pushvalue(L, marker_key);
	lua_call(L, 6, 1);
	if (!lua_toboolean(L, -1))
		return reason(L, nullptr);
	lua_pushvalue(L, marker_key);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_spawn(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::string_view species(luaL_checkstring(L, 2));
	const bool pasture = lua_toboolean(L, 3);
	for (int i = 4; i <= 6; ++i)
		luaL_checknumber(L, i);
	luaL_checktype(L, 7, LUA_TTABLE);
	lua_getfield(L, 1, "anchor");
	luaL_checktype(L, -1, LUA_TTABLE);
	const int anchor = lua_gettop(L);
	lua_getfield(L, anchor, "pos");
	luaL_checktype(L, -1, LUA_TTABLE);
	const int home = lua_gettop(L);
	lua_getfield(L, 1, "key");
	luaL_checktype(L, -1, LUA_TSTRING);
	const int key = lua_gettop(L);
	bool aquatic = false;
	if (pasture) {
		lua_getfield(L, 7, "latitude");
		lua_pushvalue(L, anchor);
		lua_pushvalue(L, 2);
		lua_call(L, 2, 1);
		const bool rejected = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (rejected) {
			lua_pushboolean(L, false);
			return 1;
		}
	} else {
		lua_getfield(L, anchor, "kind");
		const int kind = lua_tointeger(L, -1);
		lua_pop(L, 1);
		aquatic = (species == "freeminer:reed_fish" && kind == 8) ||
				  (species == "freeminer:clownfish" && kind == 9);
		if (((species == "freeminer:reed_fish" || species == "freeminer:clownfish") &&
					!aquatic) ||
				(species == "freeminer:reed_bird" && kind != 8) ||
				(species == "freeminer:gull" && kind != 9)) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_getfield(L, 7, "climate");
	lua_pushvalue(L, 2);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int climate = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_wildlife_prepare_spawn);
	for (int i = 1; i <= 6; ++i)
		lua_pushvalue(L, i);
	lua_getfield(L, 7, "read");
	lua_getfield(L, 7, "write");
	lua_getfield(L, 7, "find");
	lua_getfield(L, 7, "active");
	lua_call(L, 10, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int marker = lua_gettop(L);
	if (pasture) {
		lua_getfield(L, 7, "pasture");
		lua_pushvalue(L, anchor);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, climate);
		lua_call(L, 3, 1);
		if (!lua_istable(L, -1)) {
			lua_pushboolean(L, false);
			return 1;
		}
	} else {
		lua_pushcfunction(L, l_native_earth_wildlife_anchor_candidates);
		lua_pushvalue(L, home);
		lua_pushvalue(L, 2);
		lua_pushboolean(L, aquatic);
		lua_call(L, 3, 1);
		const int candidates = lua_gettop(L);
		lua_pushcfunction(L, l_native_earth_wildlife_filter_candidates);
		lua_pushvalue(L, candidates);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, climate);
		lua_pushboolean(L, aquatic);
		lua_getfield(L, 7, "site");
		lua_getfield(L, 7, "aquatic");
		lua_call(L, 6, 1);
		if (lua_objlen(L, -1) == 0) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	const int positions = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_wildlife_spawn_candidates);
	lua_pushvalue(L, positions);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, home);
	lua_pushvalue(L, marker);
	lua_pushvalue(L, key);
	lua_pushvalue(L, 4);
	lua_pushstring(L, pasture ? "pasture" : "street");
	lua_getfield(L, 7, "write");
	lua_getfield(L, 7, "read");
	lua_getfield(L, 7, "finalize");
	lua_call(L, 10, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_write_active(lua_State *L)
{
	const std::string marker_key(luaL_checkstring(L, 1));
	luaL_checktype(L, 3, LUA_TFUNCTION);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	auto read = [&](const std::string &key, std::string &out) {
		lua_pushvalue(L, 3);
		lua_pushlstring(L, key.data(), key.size());
		lua_call(L, 1, 1);
		const bool is_string = lua_type(L, -1) == LUA_TSTRING;
		if (is_string) {
			size_t length;
			const char *value = lua_tolstring(L, -1, &length);
			out.assign(value, length);
		}
		lua_pop(L, 1);
		return is_string;
	};
	auto write = [&](const std::string &key, const std::string &value) {
		lua_pushvalue(L, 4);
		lua_pushlstring(L, key.data(), key.size());
		lua_pushlstring(L, value.data(), value.size());
		lua_call(L, 2, 1);
		const bool ok = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return ok;
	};
	std::string previous, guid;
	read(marker_key, previous);
	if (lua_istable(L, 2)) {
		lua_getfield(L, 2, "guid");
		if (lua_type(L, -1) == LUA_TSTRING) {
			size_t length;
			const char *value = lua_tolstring(L, -1, &length);
			guid.assign(value, length);
		}
		lua_pop(L, 1);
	}
	std::string marker = "active";
	std::string guid_key;
	if (!guid.empty() && guid.size() <= 128) {
		guid_key = "wildlife_guid:" + guid;
		std::string previous_key;
		if (read(guid_key, previous_key) &&
				(previous_key.empty() || previous_key == marker_key) &&
				write(guid_key, marker_key))
			marker += ":" + guid;
		else
			guid_key.clear();
	}
	if (write(marker_key, marker)) {
		if (previous.size() > 7 && previous.compare(0, 7, "active:") == 0) {
			const std::string old_guid = previous.substr(7);
			if (old_guid != guid && old_guid.size() <= 128) {
				const std::string old_key = "wildlife_guid:" + old_guid;
				std::string mapped;
				if (read(old_key, mapped) && mapped == marker_key)
					write(old_key, "");
			}
		}
		lua_pushlstring(L, marker.data(), marker.size());
		return 1;
	}
	if (!guid_key.empty())
		write(guid_key, "");
	return reason(L, nullptr);
}

int ModApiFmMob::l_native_earth_wildlife_finalize(lua_State *L)
{
	const char *species = luaL_checkstring(L, 3);
	const char *anchor_key = luaL_checkstring(L, 4);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	lua_pushcfunction(L, l_get_native_mob_identity);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	const int info = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_wildlife_write_active);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, info);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 6);
	lua_call(L, 4, 1);
	if (lua_toboolean(L, -1)) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, 2, "remove");
	lua_pushvalue(L, 2);
	const bool removed = lua_pcall(L, 1, 0, 0) == 0;
	if (!removed)
		lua_pop(L, 1);
	bool absent = false;
	if (removed) {
		lua_getfield(L, 2, "get_pos");
		lua_pushvalue(L, 2);
		if (lua_pcall(L, 1, 1, 0) == 0)
			absent = lua_isnil(L, -1);
		lua_pop(L, 1);
	}
	bool cleared = false;
	if (absent) {
		lua_pushvalue(L, 6);
		lua_pushvalue(L, 1);
		lua_pushliteral(L, "");
		lua_call(L, 2, 1);
		cleared = lua_toboolean(L, -1);
		lua_pop(L, 1);
	}
	errorstream
			<< "[freeminer_earth_mobs] failed to persist active wildlife marker for "
			<< species << " at anchor " << anchor_key
			<< (!absent ? "; mob removal was not confirmed, retaining pending marker"
					   : !cleared
							   ? "; removed the uncommitted mob but could not clear pending marker"
							   : "; removed the uncommitted mob and cleared pending marker")
			<< std::endl;
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_find_at_home(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TTABLE);
	const bool ignore_y = lua_toboolean(L, 4);
	auto matches = [&](int info, bool check_guid, bool &invalid) {
		invalid = false;
		if (lua_isnil(L, info))
			return false;
		if (!lua_istable(L, info)) {
			invalid = true;
			return false;
		}
		lua_getfield(L, info, "home");
		if (!lua_istable(L, -1)) {
			invalid = !lua_isnil(L, -1) || check_guid;
			lua_pop(L, 1);
			return false;
		}
		const int saved_home = lua_gettop(L);
		bool same_home = true;
		for (const char *axis : {"x", "y", "z"}) {
			if (ignore_y && axis[0] == 'y')
				continue;
			lua_getfield(L, saved_home, axis);
			lua_getfield(L, 3, axis);
			const bool same = lua_equal(L, -1, -2);
			lua_pop(L, 2);
			if (!same) {
				same_home = false;
				break;
			}
		}
		lua_pop(L, 1);
		lua_getfield(L, info, "name");
		const bool same_species = lua_equal(L, -1, 2);
		lua_pop(L, 1);
		bool same_guid = true;
		if (check_guid) {
			lua_getfield(L, info, "guid");
			same_guid = lua_equal(L, -1, 5);
			lua_pop(L, 1);
		}
		return same_home && same_species && same_guid;
	};
	if (lua_type(L, 5) == LUA_TSTRING) {
		size_t length;
		lua_tolstring(L, 5, &length);
		if (length > 0 && length <= 128) {
			lua_pushcfunction(L, l_find_native_mob_by_guid);
			lua_pushvalue(L, 5);
			if (lua_pcall(L, 1, 1, 0) != 0)
				return reason(L, nullptr);
			if (lua_toboolean(L, -1)) {
				lua_pushcfunction(L, l_get_native_mob_identity);
				lua_pushvalue(L, -2);
				if (lua_pcall(L, 1, 1, 0) != 0)
					return reason(L, nullptr);
				bool invalid;
				if (matches(lua_gettop(L), true, invalid))
					return 1;
				return reason(L, nullptr);
			}
			lua_pop(L, 1);
		}
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_objects_inside_radius");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_pushinteger(L, 64);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1) || lua_objlen(L, -1) > 128)
		return reason(L, nullptr);
	const int objects = lua_gettop(L);
	for (int i = 1, count = lua_objlen(L, objects); i <= count; ++i) {
		lua_rawgeti(L, objects, i);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		lua_pushcfunction(L, l_get_native_mob_identity);
		lua_pushvalue(L, -2);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return reason(L, nullptr);
		bool invalid;
		if (matches(lua_gettop(L), false, invalid))
			return 1;
		if (invalid)
			return reason(L, nullptr);
		lua_pop(L, 2);
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_earth_wildlife_deactivate(lua_State *L)
{
	if (!lua_toboolean(L, 4) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING)
		return 0;
	size_t species_length, guid_length;
	const char *species_data = lua_tolstring(L, 2, &species_length);
	const char *guid_data = lua_tolstring(L, 3, &guid_length);
	const std::string_view species(species_data, species_length);
	if (guid_length == 0 || guid_length > 128)
		return 0;
	constexpr std::string_view allowed[] = {"freeminer:rat", "freeminer:rabbit",
			"freeminer:snow_hare", "freeminer:dune_hare", "freeminer:desert_fox",
			"freeminer:cliff_goat", "freeminer:sheep", "freeminer:cow", "freeminer:cat",
			"freeminer:bird", "freeminer:reed_bird", "freeminer:gull",
			"freeminer:reed_fish", "freeminer:clownfish"};
	if (std::find(std::begin(allowed), std::end(allowed), species) == std::end(allowed))
		return 0;
	const std::string guid(guid_data, guid_length);
	const std::string guid_key = "wildlife_guid:" + guid;
	auto read = [&](const std::string &key, std::string &out) {
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushlstring(L, key.data(), key.size());
		lua_call(L, 1, 1);
		const bool is_string = lua_type(L, -1) == LUA_TSTRING;
		if (is_string) {
			size_t length;
			const char *value = lua_tolstring(L, -1, &length);
			out.assign(value, length);
		}
		lua_pop(L, 1);
		return is_string;
	};
	auto write = [&](const std::string &key, const std::string &value) {
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_pushlstring(L, key.data(), key.size());
		lua_pushlstring(L, value.data(), value.size());
		lua_call(L, 2, 1);
		const bool ok = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return ok;
	};
	std::string marker_key;
	if (!read(guid_key, marker_key) || marker_key.size() > 512 ||
			marker_key.compare(0, 9, "wildlife:") != 0)
		return 0;
	const size_t end = marker_key.find(':', 9);
	if (end == std::string::npos || end == 9)
		return 0;
	for (size_t i = 9; i < end; ++i) {
		const unsigned char ch = marker_key[i];
		if (!std::isalnum(ch) && ch != '_')
			return 0;
	}
	for (unsigned char ch : marker_key) {
		if (std::iscntrl(ch))
			return 0;
	}
	std::string marker;
	if (!read(marker_key, marker) || marker != "active:" + guid)
		return 0;
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env)
		return 0;
	if (write(marker_key, "missing:" + std::to_string(env->getGameTime()))) {
		write(guid_key, "");
		return 0;
	}
	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(3));
	const bool warned = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!warned) {
		lua_pushvalue(L, 2);
		lua_pushboolean(L, true);
		lua_rawset(L, lua_upvalueindex(3));
		warningstream
				<< "[freeminer_earth_mobs] could not retire removed wildlife marker for "
				<< species << std::endl;
	}
	return 0;
}

int ModApiFmMob::l_native_earth_wildlife_register_deactivation(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	lua_pushcfunction(L, l_register_on_native_mob_deactivate);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_newtable(L);
	lua_pushcclosure(L, l_native_earth_wildlife_deactivate, 3);
	lua_call(L, 1, 0);
	return 0;
}
