// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_anchor_selection_common.h"

int ModApiFmMob::l_native_earth_anchor_debug_command(lua_State *L)
{
	luaL_checkstack(L, 32, "Earth anchor debug command stack");
	luaL_checktype(L, 1, LUA_TSTRING);
	const int context = lua_upvalueindex(1);
	auto pushContext = [L, context](const char *name) { lua_getfield(L, context, name); };
	auto fieldString = [L](int table, const char *name) {
		lua_getfield(L, table, name);
		size_t length = 0;
		const char *value = luaL_checklstring(L, -1, &length);
		std::string result(value, length);
		lua_pop(L, 1);
		return result;
	};

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_player_by_name");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Player position unavailable");
		return 2;
	}
	const int player = lua_gettop(L);
	lua_getfield(L, player, "get_pos");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Player position unavailable");
		return 2;
	}
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Player position unavailable");
		return 2;
	}
	const int position = lua_gettop(L);
	const int base = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_anchor_debug_nearest);
	lua_pushvalue(L, position);
	pushContext("batches");
	pushContext("source_counts");
	lua_pushcfunction(L, l_native_earth_mob_anchor_source_key);
	pushContext("nearby_persistent_batches");
	lua_call(L, 5, 4);
	const int nearest = base + 1;
	const int distance2 = base + 2;
	const int conflict = base + 3;
	if (lua_isnil(L, nearest)) {
		if (lua_istable(L, conflict)) {
			const std::string source_type = fieldString(conflict, "source_type");
			const std::string source_id = fieldString(conflict, "source_id");
			const std::string message = "Earth mob anchor source=" + source_type + ":" +
										source_id + " is ambiguous across cached chunks";
			lua_pushboolean(L, true);
			lua_pushlstring(L, message.data(), message.size());
			return 2;
		}
		pushContext("unmapped_pasture_entry");
		lua_pushvalue(L, position);
		lua_call(L, 1, 1);
		if (!lua_istable(L, -1)) {
			lua_pushboolean(L, true);
			lua_pushliteral(L, "No cached Earth mob anchor within 128 nodes");
			return 2;
		}
		const int fallback = lua_gettop(L);
		bool rabbits_enabled = true;
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "settings");
		const int settings = lua_gettop(L);
		lua_getfield(L, settings, "get_bool");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, settings);
			lua_pushliteral(L, "fm_earth_mob_unmapped_rabbits");
			lua_pushboolean(L, 1);
			lua_call(L, 3, 1);
			rabbits_enabled = lua_toboolean(L, -1) != 0;
		}
		lua_settop(L, fallback);
		std::string fallback_status = "unmapped_rabbits_disabled";
		if (rabbits_enabled) {
			pushContext("pasture_spawn_status");
			lua_pushvalue(L, position);
			lua_pushvalue(L, fallback);
			lua_pushliteral(L, "freeminer:rabbit");
			lua_pushliteral(L, "fm_earth_mob_max_rabbits");
			lua_pushinteger(L, 4);
			pushContext("rabbit_ready");
			lua_call(L, 6, 1);
			size_t length = 0;
			const char *value = luaL_checklstring(L, -1, &length);
			fallback_status.assign(value, length);
			lua_pop(L, 1);
		}
		lua_getfield(L, fallback, "anchor");
		lua_getfield(L, -1, "pos");
		const v3opos_t p = check_v3o(L, -1);
		std::ostringstream message;
		message << "No cached Earth mob anchor within 128 nodes; unmapped rabbit candidate="
				<< p.X << ',' << p.Y << ',' << p.Z << " spawn=" << fallback_status;
		const std::string text = message.str();
		lua_pushboolean(L, true);
		lua_pushlstring(L, text.data(), text.size());
		return 2;
	}
	lua_settop(L, distance2);
	lua_pushcfunction(L, l_native_earth_mob_check_site);
	lua_pushvalue(L, nearest);
	lua_pushliteral(L, "");
	lua_call(L, 2, 2);
	const int valid = distance2 + 1;
	const int reason = distance2 + 2;
	lua_pushcfunction(L, l_native_earth_anchor_debug_route_status);
	lua_pushvalue(L, position);
	lua_getfield(L, nearest, "pos");
	lua_pushvalue(L, valid);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_has_ground_path");
	lua_remove(L, -2);
	lua_call(L, 4, 1);
	size_t route_length = 0;
	const char *route_data = luaL_checklstring(L, -1, &route_length);
	const std::string route(route_data, route_length);
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_earth_anchor_debug_spawn_status);
	lua_pushvalue(L, position);
	lua_pushvalue(L, nearest);
	lua_pushvalue(L, valid);
	lua_pushvalue(L, reason);
	lua_pushvalue(L, context);
	lua_call(L, 5, 1);
	size_t spawn_length = 0;
	const char *spawn_data = luaL_checklstring(L, -1, &spawn_length);
	std::string spawn_status(spawn_data, spawn_length);
	lua_pop(L, 1);
	const lua_Integer kind = [&]() {
		lua_getfield(L, nearest, "kind");
		const lua_Integer value = luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		return value;
	}();
	if (kind == 7)
		spawn_status = "workplace_destination_only";
	lua_getfield(L, nearest, "pos");
	const int anchor_pos = lua_gettop(L);
	const v3opos_t anchor = check_v3o(L, anchor_pos);
	lua_getfield(L, nearest, "latitude");
	const bool has_geographic = !lua_isnil(L, -1);
	const double latitude = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, nearest, "longitude");
	const double longitude = lua_tonumber(L, -1);
	lua_pop(L, 1);
	std::string geographic = " geographic_position=unavailable";
	if (has_geographic) {
		std::ostringstream geo;
		geo << " latitude=" << std::fixed << std::setprecision(6) << latitude
			<< " longitude=" << longitude;
		geographic = geo.str();
	}
	std::string workplace;
	if (kind == 7) {
		static constexpr const char *names[] = {"", "office", "retail", "education",
				"healthcare", "food", "civic", "market", "transit", "farm"};
		lua_getfield(L, nearest, "workplace_kind");
		const lua_Integer workplace_kind = lua_tointeger(L, -1);
		lua_pop(L, 1);
		const char *name = workplace_kind >= 1 && workplace_kind <= 9
								   ? names[workplace_kind]
								   : "untyped";
		workplace = std::string(" workplace=") + name;
	}
	const std::string source_type = fieldString(nearest, "source_type");
	const std::string source_id = fieldString(nearest, "source_id");
	const std::string revision = [&]() {
		pushContext("source_revision");
		size_t length = 0;
		const char *value = luaL_checklstring(L, -1, &length);
		std::string text(value, length);
		lua_pop(L, 1);
		return text;
	}();
	const double distance = std::sqrt(lua_tonumber(L, distance2));
	std::string site = "clear";
	if (!lua_toboolean(L, valid)) {
		size_t length = 0;
		const char *value = lua_tolstring(L, reason, &length);
		site = value ? std::string(value, length) : "invalid";
	}
	std::ostringstream message;
	message << "Earth mob anchor kind=" << kind << " source=" << source_type << ':'
			<< source_id << " revision=" << revision << " pos=" << anchor.X << ','
			<< anchor.Y << ',' << anchor.Z << geographic << workplace
			<< " distance=" << std::fixed << std::setprecision(1) << distance
			<< " site=" << site << " route=" << route << " spawn=" << spawn_status;
	const std::string text = message.str();
	lua_pushboolean(L, true);
	lua_pushlstring(L, text.data(), text.size());
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_debug_register_command(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_chatcommand");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "core.register_chatcommand is unavailable");
	lua_pushliteral(L, "earth_mob_anchor_info");
	lua_createtable(L, 0, 3);
	lua_pushliteral(L, "Inspect the nearest cached Earth mob anchor");
	lua_setfield(L, -2, "description");
	lua_newtable(L);
	lua_pushboolean(L, 1);
	lua_setfield(L, -2, "server");
	lua_setfield(L, -2, "privs");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_anchor_debug_command, 1);
	lua_setfield(L, -2, "func");
	lua_call(L, 2, 0);
	lua_pushboolean(L, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_chunk_key(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "x");
	lua_pushliteral(L, ":");
	lua_getfield(L, 1, "y");
	lua_pushliteral(L, ":");
	lua_getfield(L, 1, "z");
	lua_concat(L, 5);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_debug_nearest(lua_State *L)
{
	luaL_checkstack(L, 24, "Earth anchor debug selection stack");
	const v3opos_t center = check_v3o(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	const int base = lua_gettop(L);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 1);
	lua_call(L, 1, 0);
	int nearest_ref = LUA_NOREF;
	int conflict_ref = LUA_NOREF;
	double nearest_distance2 = 128.0 * 128.0;
	double conflict_distance2 = 128.0 * 128.0;
	bool found_nearest = false;
	bool found_conflict = false;
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_istable(L, -1)) {
			const int anchors = lua_gettop(L);
			for (int i = 1, count = lua_objlen(L, anchors); i <= count; ++i) {
				lua_rawgeti(L, anchors, i);
				const int anchor = lua_gettop(L);
				if (lua_istable(L, anchor)) {
					lua_pushvalue(L, 4);
					lua_pushvalue(L, anchor);
					lua_call(L, 1, 1);
					if (lua_type(L, -1) == LUA_TSTRING) {
						const int key = lua_gettop(L);
						lua_pushvalue(L, 3);
						lua_pushvalue(L, key);
						lua_rawget(L, -2);
						const lua_Integer source_count = lua_tointeger(L, -1);
						lua_pop(L, 2);
						if (source_count > 0) {
							lua_getfield(L, anchor, "pos");
							const v3opos_t position = check_v3o(L, -1);
							lua_pop(L, 1);
							const double dx = static_cast<double>(position.X) - center.X;
							const double dy = static_cast<double>(position.Y) - center.Y;
							const double dz = static_cast<double>(position.Z) - center.Z;
							const double distance2 = dx * dx + dy * dy + dz * dz;
							if (distance2 <= 128.0 * 128.0) {
								if (source_count == 1 &&
										(!found_nearest ||
												distance2 < nearest_distance2)) {
									if (found_nearest)
										luaL_unref(L, LUA_REGISTRYINDEX, nearest_ref);
									lua_pushvalue(L, anchor);
									nearest_ref = luaL_ref(L, LUA_REGISTRYINDEX);
									nearest_distance2 = distance2;
									found_nearest = true;
								} else if (source_count > 1 &&
										   (!found_conflict ||
												   distance2 < conflict_distance2)) {
									if (found_conflict)
										luaL_unref(L, LUA_REGISTRYINDEX, conflict_ref);
									lua_pushvalue(L, anchor);
									conflict_ref = luaL_ref(L, LUA_REGISTRYINDEX);
									conflict_distance2 = distance2;
									found_conflict = true;
								}
							}
						}
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
				}
			}
		}
		lua_pop(L, 1);
	}
	lua_settop(L, base);
	if (found_nearest)
		lua_rawgeti(L, LUA_REGISTRYINDEX, nearest_ref);
	else
		lua_pushnil(L);
	if (found_nearest)
		lua_pushnumber(L, nearest_distance2);
	else
		lua_pushnil(L);
	if (found_conflict)
		lua_rawgeti(L, LUA_REGISTRYINDEX, conflict_ref);
	else
		lua_pushnil(L);
	if (found_conflict)
		lua_pushnumber(L, conflict_distance2);
	else
		lua_pushnil(L);
	if (found_nearest)
		luaL_unref(L, LUA_REGISTRYINDEX, nearest_ref);
	if (found_conflict)
		luaL_unref(L, LUA_REGISTRYINDEX, conflict_ref);
	return 4;
}
