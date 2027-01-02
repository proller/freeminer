// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "log.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

int ModApiFmMob::l_native_earth_anchor_clear_batch(lua_State *L)
{
	for (int i = 2; i <= 4; ++i)
		luaL_checktype(L, i, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_gettable(L, 2);
	if (!lua_toboolean(L, -1))
		return 0;
	const int anchors = lua_gettop(L);
	for (int i = 1, count = lua_objlen(L, anchors); i <= count; ++i) {
		lua_pushcfunction(L, l_native_earth_mob_anchor_source_count_adjust);
		lua_pushvalue(L, 4);
		lua_pushcfunction(L, l_native_earth_mob_anchor_source_key);
		lua_rawgeti(L, anchors, i);
		lua_call(L, 1, 1);
		lua_pushinteger(L, -1);
		lua_call(L, 3, 0);
	}
	lua_pushvalue(L, 1);
	lua_pushnil(L);
	lua_settable(L, 2);
	const int count = lua_objlen(L, 3);
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, 3, i);
		const bool match = lua_equal(L, -1, 1);
		lua_pop(L, 1);
		if (!match)
			continue;
		for (int j = i; j < count; ++j) {
			lua_rawgeti(L, 3, j + 1);
			lua_rawseti(L, 3, j);
		}
		lua_pushnil(L);
		lua_rawseti(L, 3, count);
		break;
	}
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_add_batch(lua_State *L)
{
	for (int i = 2; i <= 5; ++i)
		luaL_checktype(L, i, LUA_TTABLE);
	const lua_Integer limit = luaL_checkinteger(L, 6);
	if (limit < 0)
		return luaL_error(L, "invalid Earth anchor memory cache limit");
	lua_pushcfunction(L, l_native_earth_anchor_clear_batch);
	lua_pushvalue(L, 1);
	for (int i = 3; i <= 5; ++i)
		lua_pushvalue(L, i);
	lua_call(L, 4, 0);
	lua_pushvalue(L, 1);
	lua_rawseti(L, 4, lua_objlen(L, 4) + 1);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_settable(L, 3);
	for (int i = 1, count = lua_objlen(L, 2); i <= count; ++i) {
		lua_pushcfunction(L, l_native_earth_mob_anchor_source_count_adjust);
		lua_pushvalue(L, 5);
		lua_pushcfunction(L, l_native_earth_mob_anchor_source_key);
		lua_rawgeti(L, 2, i);
		lua_call(L, 1, 1);
		lua_pushinteger(L, 1);
		lua_call(L, 3, 0);
	}
	while (lua_objlen(L, 4) > limit) {
		const auto before = lua_objlen(L, 4);
		lua_pushcfunction(L, l_native_earth_anchor_clear_batch);
		lua_rawgeti(L, 4, 1);
		for (int i = 3; i <= 5; ++i)
			lua_pushvalue(L, i);
		lua_call(L, 4, 0);
		if (lua_objlen(L, 4) >= before)
			return luaL_error(L, "inconsistent Earth anchor memory cache order");
	}
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_chunk_query_factory(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_earth_anchor_chunk_query, 2);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_chunk_query(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, 1, axis);
		const bool numeric = lua_type(L, -1) == LUA_TNUMBER;
		lua_pop(L, 1);
		if (!numeric) {
			lua_pushnil(L);
			return 1;
		}
	}
	lua_pushcfunction(L, l_native_earth_anchor_chunk_key);
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	lua_gettable(L, lua_upvalueindex(1));
	if (!lua_toboolean(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int anchors = lua_gettop(L);
	lua_newtable(L);
	const int result = lua_gettop(L);
	int output = 0;
	for (int i = 1, count = lua_objlen(L, anchors); i <= count; ++i) {
		lua_rawgeti(L, anchors, i);
		const int anchor = lua_gettop(L);
		lua_pushcfunction(L, l_native_earth_mob_anchor_source_count);
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_pushcfunction(L, l_native_earth_mob_anchor_source_key);
		lua_pushvalue(L, anchor);
		lua_call(L, 1, 1);
		lua_call(L, 2, 1);
		const bool unique = lua_tointeger(L, -1) == 1;
		lua_pop(L, 1);
		if (unique) {
			lua_newtable(L);
			const int copy = lua_gettop(L);
			for (const char *field : {"kind", "source_type", "source_id", "latitude",
						 "longitude", "opening_hours", "route_id", "route_layer",
						 "workplace_kind"}) {
				lua_getfield(L, anchor, field);
				lua_setfield(L, copy, field);
			}
			lua_getfield(L, anchor, "pos");
			const int pos = lua_gettop(L);
			lua_newtable(L);
			for (const char *axis : {"x", "y", "z"}) {
				lua_getfield(L, pos, axis);
				lua_setfield(L, -2, axis);
			}
			lua_setfield(L, copy, "pos");
			lua_pop(L, 1);
			lua_getfield(L, anchor, "connected_routes");
			if (lua_istable(L, -1)) {
				const int routes = lua_gettop(L);
				lua_newtable(L);
				for (int j = 1, n = lua_objlen(L, routes); j <= n; ++j) {
					lua_rawgeti(L, routes, j);
					lua_rawseti(L, -2, j);
				}
				lua_setfield(L, copy, "connected_routes");
			}
			lua_pop(L, 1);
			lua_rawseti(L, result, ++output);
		}
		lua_pop(L, 1);
	}
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_accept_batch(lua_State *L)
{
	luaL_checkstack(L, 24, "anchor batch acceptance stack");
	lua_settop(L, 8);
	for (int i = 5; i <= 8; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	if (!lua_toboolean(L, 4)) {
		lua_pushcfunction(L, l_native_earth_anchor_chunk_key);
		lua_pushvalue(L, 1);
		lua_call(L, 1, 1);
		lua_replace(L, 4);
	}
	if (!lua_istable(L, 3)) {
		lua_createtable(L, 0, 2);
		lua_pushinteger(L, 1);
		lua_setfield(L, -2, "version");
		lua_newtable(L);
		lua_setfield(L, -2, "anchors");
		lua_replace(L, 3);
	}
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 3, 1);
	const int anchors = lua_gettop(L);
	if (!lua_toboolean(L, anchors)) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "log");
		lua_pushliteral(L, "warning");
		lua_pushliteral(L, "[freeminer_earth_mobs] invalid anchor batch");
		lua_call(L, 2, 0);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid anchor batch");
		return 2;
	}
	lua_pushvalue(L, 6);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, anchors);
	lua_call(L, 4, 1);
	const bool saved = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!saved) {
		lua_pushvalue(L, 7);
		lua_pushvalue(L, 4);
		lua_call(L, 1, 0);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "anchor storage write failed");
		return 2;
	}
	lua_pushvalue(L, 8);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, anchors);
	lua_call(L, 2, 0);
	lua_pushboolean(L, true);
	lua_pushinteger(L, lua_objlen(L, anchors));
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_validate_batch(lua_State *L)
{
	luaL_checkstack(L, 24, "Earth anchor batch validation stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	auto reject = [&]() {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	};
	const int batch = 1, minp = 2, maxp = 3;
	lua_getfield(L, batch, "version");
	const bool has_version = lua_type(L, -1) == LUA_TNUMBER;
	const lua_Number version = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!has_version || (version != 1.0 && version != 2.0 && version != 3.0 &&
								version != 4.0 && version != 5.0))
		return reject();
	lua_getfield(L, batch, "anchors");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return reject();
	}
	const int anchors = lua_gettop(L);
	const int count = static_cast<int>(lua_objlen(L, anchors));
	if (count > 256)
		return reject();
	lua_pushnil(L);
	while (lua_next(L, anchors) != 0) {
		const bool valid_index = lua_type(L, -2) == LUA_TNUMBER &&
								 lua_tonumber(L, -2) >= 1.0 &&
								 lua_tonumber(L, -2) <= count &&
								 std::floor(lua_tonumber(L, -2)) == lua_tonumber(L, -2);
		lua_pop(L, 1);
		if (!valid_index) {
			lua_pop(L, 1);
			return reject();
		}
	}
	auto read_number = [&](int table, const char *field, double &value, bool &present) {
		lua_getfield(L, table, field);
		present = !lua_isnil(L, -1);
		const bool numeric = lua_type(L, -1) == LUA_TNUMBER;
		value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return !present || numeric;
	};
	auto read_string = [&](int table, const char *field, std::string &value,
							   bool &present) {
		lua_getfield(L, table, field);
		present = !lua_isnil(L, -1);
		if (present && lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return false;
		}
		if (present) {
			size_t length = 0;
			const char *data = lua_tolstring(L, -1, &length);
			value.assign(data, length);
		}
		lua_pop(L, 1);
		return true;
	};
	auto valid_osm_id = [](const std::string &value) {
		if (value.empty() || value.size() > 20 ||
				(value.size() > 1 && value.front() == '0'))
			return false;
		for (unsigned char ch : value) {
			if (ch < '0' || ch > '9')
				return false;
		}
		return value.size() < 20 || value <= "18446744073709551615";
	};
	auto integer_in = [](double value, double minimum, double maximum) {
		return std::isfinite(value) && std::floor(value) == value && value >= minimum &&
			   value <= maximum;
	};
	lua_createtable(L, count, 0);
	const int output = lua_gettop(L);
	std::unordered_set<std::string> seen;
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, anchors, i);
		const int anchor = lua_gettop(L);
		if (!lua_istable(L, anchor))
			return reject();
		double kind_value = 0.0;
		bool has_kind = false;
		if (!read_number(anchor, "kind", kind_value, has_kind) || !has_kind ||
				!integer_in(kind_value, 1.0, 9.0))
			return reject();
		const int kind = static_cast<int>(kind_value);
		std::string source_type, source_id;
		bool has_source_type = false, has_source_id = false;
		if (!read_string(anchor, "source_type", source_type, has_source_type) ||
				!read_string(anchor, "source_id", source_id, has_source_id) ||
				!has_source_id || !valid_osm_id(source_id) || !has_source_type ||
				(source_type != "n" && source_type != "w" && source_type != "r" &&
						source_type != "f"))
			return reject();
		lua_getfield(L, anchor, "pos");
		if (!lua_istable(L, -1))
			return reject();
		const int pos = lua_gettop(L);
		std::array<double, 3> coordinates{};
		const char *axes[] = {"x", "y", "z"};
		for (std::size_t axis = 0; axis < coordinates.size(); ++axis) {
			lua_getfield(L, pos, axes[axis]);
			const bool numeric = lua_type(L, -1) == LUA_TNUMBER;
			coordinates[axis] = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, minp, axes[axis]);
			const double minimum = lua_tonumber(L, -1);
			const bool min_numeric = lua_type(L, -1) == LUA_TNUMBER;
			lua_pop(L, 1);
			lua_getfield(L, maxp, axes[axis]);
			const double maximum = lua_tonumber(L, -1);
			const bool max_numeric = lua_type(L, -1) == LUA_TNUMBER;
			lua_pop(L, 1);
			if (!numeric || !min_numeric || !max_numeric ||
					!integer_in(coordinates[axis], minimum, maximum))
				return reject();
		}
		double latitude = 0.0, longitude = 0.0;
		bool has_latitude = false, has_longitude = false;
		if (!read_number(anchor, "latitude", latitude, has_latitude) ||
				!read_number(anchor, "longitude", longitude, has_longitude) ||
				has_latitude != has_longitude ||
				(has_latitude && (!std::isfinite(latitude) || latitude < -90.0 ||
										 latitude > 90.0 || !std::isfinite(longitude) ||
										 longitude < -180.0 || longitude > 180.0)))
			return reject();
		std::string opening_hours;
		bool has_opening_hours = false;
		if (!read_string(anchor, "opening_hours", opening_hours, has_opening_hours))
			return reject();
		if (has_opening_hours) {
			if ((kind != 3 && kind != 6 && kind != 7) || opening_hours.size() > 128)
				return reject();
			for (unsigned char ch : opening_hours) {
				if (ch != ' ' && (ch < 33 || ch > 126))
					return reject();
			}
		}
		std::string route_id;
		bool has_route_id = false;
		if (!read_string(anchor, "route_id", route_id, has_route_id))
			return reject();
		if (has_route_id) {
			if (route_id.empty() || route_id.size() > 20 ||
					!std::all_of(route_id.begin(), route_id.end(),
							[](unsigned char ch) { return ch >= '0' && ch <= '9'; }))
				return reject();
		}
		double route_layer = 0.0, workplace_kind = 0.0;
		bool has_route_layer = false, has_workplace_kind = false;
		if (!read_number(anchor, "route_layer", route_layer, has_route_layer) ||
				(has_route_layer && (kind != 1 || !integer_in(route_layer, -5.0, 5.0))) ||
				(version >= 3.0 && kind == 1 && !has_route_layer) ||
				!read_number(
						anchor, "workplace_kind", workplace_kind, has_workplace_kind) ||
				(has_workplace_kind &&
						(kind != 7 || !integer_in(workplace_kind, 1.0, 9.0))))
			return reject();
		std::string source_node_id;
		bool has_source_node_id = false;
		if (!read_string(anchor, "source_node_id", source_node_id, has_source_node_id) ||
				(has_source_node_id && (kind != 1 || !valid_osm_id(source_node_id))) ||
				(version == 4.0 && kind == 1 && !has_source_node_id))
			return reject();
		std::vector<std::string> connected_routes;
		lua_getfield(L, anchor, "connected_routes");
		const bool has_connected_routes = !lua_isnil(L, -1);
		if (has_connected_routes) {
			if (kind != 1 || !lua_istable(L, -1))
				return reject();
			const int routes = lua_gettop(L);
			const int route_count = static_cast<int>(lua_objlen(L, routes));
			if (route_count < 1 || route_count > 8)
				return reject();
			std::unordered_set<std::string> route_seen;
			for (int route_index = 1; route_index <= route_count; ++route_index) {
				lua_rawgeti(L, routes, route_index);
				std::string connected_route;
				if (lua_type(L, -1) == LUA_TSTRING) {
					size_t length = 0;
					const char *data = lua_tolstring(L, -1, &length);
					connected_route.assign(data, length);
				}
				lua_pop(L, 1);
				if (!valid_osm_id(connected_route) ||
						!route_seen.insert(connected_route).second)
					return reject();
				connected_routes.push_back(std::move(connected_route));
			}
			lua_pushnil(L);
			while (lua_next(L, routes) != 0) {
				const bool valid_index =
						lua_type(L, -2) == LUA_TNUMBER && lua_tonumber(L, -2) >= 1.0 &&
						lua_tonumber(L, -2) <= route_count &&
						std::floor(lua_tonumber(L, -2)) == lua_tonumber(L, -2);
				lua_pop(L, 1);
				if (!valid_index) {
					lua_pop(L, 1);
					return reject();
				}
			}
			if (has_route_id && !route_seen.count(route_id))
				return reject();
			lua_pop(L, 1);
		}
		lua_pushcfunction(L, l_native_earth_mob_anchor_source_key);
		lua_pushvalue(L, anchor);
		lua_call(L, 1, 1);
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return reject();
		}
		const std::string key(lua_tostring(L, -1));
		lua_pop(L, 1);
		if (!seen.insert(key).second)
			return reject();

		lua_createtable(L, 0, 12);
		const int checked = lua_gettop(L);
		lua_pushinteger(L, kind);
		lua_setfield(L, checked, "kind");
		lua_pushlstring(L, source_type.data(), source_type.size());
		lua_setfield(L, checked, "source_type");
		lua_pushlstring(L, source_id.data(), source_id.size());
		lua_setfield(L, checked, "source_id");
		lua_createtable(L, 0, 3);
		for (std::size_t axis = 0; axis < coordinates.size(); ++axis) {
			lua_pushnumber(L, coordinates[axis]);
			lua_setfield(L, -2, axes[axis]);
		}
		lua_setfield(L, checked, "pos");
		if (has_latitude) {
			lua_pushnumber(L, latitude);
			lua_setfield(L, checked, "latitude");
			lua_pushnumber(L, longitude);
			lua_setfield(L, checked, "longitude");
		}
		if (has_opening_hours) {
			lua_pushlstring(L, opening_hours.data(), opening_hours.size());
			lua_setfield(L, checked, "opening_hours");
		}
		if (has_route_id) {
			lua_pushlstring(L, route_id.data(), route_id.size());
			lua_setfield(L, checked, "route_id");
		}
		if (has_route_layer) {
			lua_pushnumber(L, route_layer);
			lua_setfield(L, checked, "route_layer");
		}
		if (has_source_node_id) {
			lua_pushlstring(L, source_node_id.data(), source_node_id.size());
			lua_setfield(L, checked, "source_node_id");
		}
		if (has_connected_routes) {
			lua_createtable(L, static_cast<int>(connected_routes.size()), 0);
			for (std::size_t route_index = 0; route_index < connected_routes.size();
					++route_index) {
				lua_pushlstring(L, connected_routes[route_index].data(),
						connected_routes[route_index].size());
				lua_rawseti(L, -2, static_cast<int>(route_index + 1));
			}
			lua_setfield(L, checked, "connected_routes");
		}
		if (has_workplace_kind) {
			lua_pushnumber(L, workplace_kind);
			lua_setfield(L, checked, "workplace_kind");
		}
		lua_rawseti(L, output, i);
		lua_pop(L, 2); // Position and source anchor.
	}
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_background_enqueue(lua_State *L)
{
	luaL_checkstack(L, 32, "Earth anchor background enqueue stack");
	luaL_checktype(L, 1, LUA_TTABLE); // Connected players.
	luaL_checktype(L, 2, LUA_TTABLE); // Background rebuild state.
	const lua_Integer cursor = luaL_checkinteger(L, 3);
	const lua_Integer chunksize = luaL_checkinteger(L, 4);
	const lua_Integer radius = luaL_checkinteger(L, 5);
	const double now = luaL_checknumber(L, 6);
	luaL_checktype(L, 7, LUA_TFUNCTION); // Cached chunk query.
	luaL_checktype(L, 8, LUA_TFUNCTION); // State persistence callback.
	const int state = 2;
	auto push_cursor = [&](lua_Integer value) {
		lua_pushinteger(L, value);
		return 1;
	};
	lua_getfield(L, state, "background_rebuild_retry_queue");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int previous_retries = lua_gettop(L);
	lua_createtable(L, lua_objlen(L, 1), 0);
	const int positions = lua_gettop(L);
	int position_count = 0;
	for (int i = 1, count = lua_objlen(L, 1); i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		const int player = lua_gettop(L);
		lua_getfield(L, player, "get_pos");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, player);
			lua_call(L, 1, 1);
			if (lua_istable(L, -1))
				lua_rawseti(L, positions, ++position_count);
			else
				lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (position_count == 0)
		return push_cursor(cursor);
	lua_pushcfunction(L, l_native_earth_anchor_background_queue);
	lua_pushvalue(L, positions);
	lua_pushinteger(L, cursor);
	lua_pushinteger(L, chunksize);
	lua_pushinteger(L, radius);
	lua_pushvalue(L, previous_retries);
	lua_pushvalue(L, 7);
	lua_pushnumber(L, now);
	lua_call(L, 7, 3);
	if (!lua_istable(L, -3))
		return push_cursor(cursor);
	const int queue = lua_gettop(L) - 2;
	const int remaining_retries = lua_gettop(L) - 1;
	const lua_Integer next_cursor = lua_tointeger(L, -1);
	const bool has_queue = lua_objlen(L, queue) > 0;
	const int previous_retry_count = static_cast<int>(lua_objlen(L, previous_retries));
	const int remaining_retry_count = static_cast<int>(lua_objlen(L, remaining_retries));
	if (!has_queue) {
		if (remaining_retry_count != previous_retry_count) {
			lua_pushvalue(L, state);
			lua_pushvalue(L, remaining_retries);
			lua_setfield(L, -2, "background_rebuild_retry_queue");
			lua_pop(L, 1);
			lua_createtable(L, 0, 4);
			const int empty_batch = lua_gettop(L);
			lua_newtable(L);
			lua_setfield(L, empty_batch, "queue");
			lua_pushinteger(L, 1);
			lua_setfield(L, empty_batch, "next_index");
			lua_pushinteger(L, 0);
			lua_setfield(L, empty_batch, "completed");
			lua_pushinteger(L, 0);
			lua_setfield(L, empty_batch, "failed");
			lua_pushvalue(L, 8);
			lua_pushvalue(L, empty_batch);
			lua_call(L, 1, 1);
			const bool saved = lua_toboolean(L, -1) != 0;
			lua_pop(L, 2);
			if (!saved) {
				lua_pushvalue(L, state);
				lua_pushvalue(L, previous_retries);
				lua_setfield(L, -2, "background_rebuild_retry_queue");
				lua_pop(L, 1);
				warningstream << "[freeminer_earth_mobs] could not persist pruned "
								 "background anchor retries"
							  << std::endl;
			}
		}
		return push_cursor(next_cursor);
	}
	lua_pushvalue(L, state);
	lua_pushvalue(L, remaining_retries);
	lua_setfield(L, -2, "background_rebuild_retry_queue");
	lua_pop(L, 1);
	lua_createtable(L, 0, 4);
	const int batch = lua_gettop(L);
	lua_pushvalue(L, queue);
	lua_setfield(L, batch, "queue");
	lua_pushinteger(L, 1);
	lua_setfield(L, batch, "next_index");
	lua_pushinteger(L, 0);
	lua_setfield(L, batch, "completed");
	lua_pushinteger(L, 0);
	lua_setfield(L, batch, "failed");
	lua_pushvalue(L, 8);
	lua_pushvalue(L, batch);
	lua_call(L, 1, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_pushvalue(L, state);
		lua_pushvalue(L, previous_retries);
		lua_setfield(L, -2, "background_rebuild_retry_queue");
		lua_pop(L, 1);
		warningstream << "[freeminer_earth_mobs] could not persist background "
						 "anchor rebuild queue"
					  << std::endl;
		return push_cursor(next_cursor);
	}
	lua_pushvalue(L, state);
	lua_pushvalue(L, batch);
	lua_setfield(L, -2, "background_rebuild_batch");
	lua_pop(L, 1);
	return push_cursor(next_cursor);
}

int ModApiFmMob::l_native_earth_anchor_background_enqueue_if_enabled(lua_State *L)
{
	auto skip = [&]() {
		lua_pushboolean(L, false);
		return 1;
	};
	luaL_checktype(L, 1, LUA_TTABLE);	 // Connected players.
	luaL_checktype(L, 2, LUA_TTABLE);	 // Background rebuild state.
	luaL_checktype(L, 3, LUA_TFUNCTION); // Admin rebuild check.
	luaL_checktype(L, 4, LUA_TFUNCTION); // Cached chunk query.
	luaL_checktype(L, 5, LUA_TFUNCTION); // State persistence callback.

	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int core = lua_gettop(L);
	lua_getfield(L, core, "settings");
	const int settings = lua_gettop(L);
	if (!lua_istable(L, settings)) {
		lua_pop(L, 2);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, settings, "get_bool");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 3);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, settings);
	lua_pushliteral(L, "fm_earth_mob_anchor_background_rebuild");
	lua_pushboolean(L, false);
	lua_call(L, 3, 1);
	const bool enabled = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!enabled) {
		return skip();
	}

	lua_getfield(L, 2, "background_rebuild_restore_failed");
	const bool restore_failed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, 2, "background_rebuild_batch");
	const bool has_batch = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (restore_failed || has_batch)
		return skip();
	lua_pushvalue(L, 3);
	lua_call(L, 0, 1);
	if (lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return skip();
	}
	lua_pop(L, 1);
	lua_getfield(L, core, "request_earth_mob_anchor_rebuild");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return skip();
	}
	lua_pop(L, 1);
	lua_getfield(L, core, "get_mapgen_setting");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "mapgen setting API is unavailable");
	lua_pushliteral(L, "chunksize");
	lua_call(L, 1, 1);
	const lua_Number chunksize_number = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(chunksize_number) || chunksize_number < 1 ||
			chunksize_number > 64 || std::floor(chunksize_number) != chunksize_number)
		return skip();
	const lua_Integer chunksize = static_cast<lua_Integer>(chunksize_number);

	lua_getfield(L, core, "native_mob_bounded_integer_setting");
	lua_Integer radius = 3;
	if (lua_isfunction(L, -1)) {
		lua_pushliteral(L, "fm_earth_mob_anchor_background_radius");
		lua_pushinteger(L, 3);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 10);
		lua_call(L, 4, 1);
		radius = lua_tointeger(L, -1);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}

	lua_getglobal(L, "os");
	lua_getfield(L, -1, "time");
	lua_remove(L, -2);
	double now = 0;
	if (lua_isfunction(L, -1)) {
		lua_call(L, 0, 1);
		now = lua_tonumber(L, -1);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, 2, "background_rebuild_player_cursor");
	const lua_Integer cursor = lua_tointeger(L, -1);
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_earth_anchor_background_enqueue);
	for (int index : {1, 2})
		lua_pushvalue(L, index);
	lua_pushinteger(L, cursor);
	lua_pushinteger(L, chunksize);
	lua_pushinteger(L, radius);
	lua_pushnumber(L, now);
	for (int index : {4, 5})
		lua_pushvalue(L, index);
	lua_call(L, 8, 1);
	const lua_Integer next_cursor = lua_tointeger(L, -1);
	lua_pop(L, 1);
	lua_pushinteger(L, next_cursor);
	lua_setfield(L, 2, "background_rebuild_player_cursor");
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_background_step_current(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Background state.
	luaL_checkany(L, 2);			  // Mod storage.
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checktype(L, 4, LUA_TFUNCTION);  // Accept-anchor callback.
	luaL_checkany(L, 5);				  // Optional poll callback.
	luaL_checkany(L, 6);				  // Optional cancel callback.
	luaL_checkany(L, 7);				  // Optional request callback.
	luaL_checktype(L, 8, LUA_TFUNCTION);  // Admin rebuild check.
	luaL_checktype(L, 9, LUA_TFUNCTION);  // Cached chunk query.
	luaL_checktype(L, 10, LUA_TFUNCTION); // State persistence callback.
	luaL_checktype(L, 11, LUA_TFUNCTION); // State clear callback.

	double chunksize = 0;
	lua_getglobal(L, "core");
	if (lua_istable(L, -1)) {
		const int core = lua_gettop(L);
		lua_getfield(L, core, "get_mapgen_setting");
		if (lua_isfunction(L, -1)) {
			lua_pushliteral(L, "chunksize");
			lua_call(L, 1, 1);
			chunksize = lua_tonumber(L, -1);
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	if (!std::isfinite(chunksize) || chunksize < 1 || chunksize > 64 ||
			std::floor(chunksize) != chunksize)
		chunksize = 0;

	double now = 0;
	lua_getglobal(L, "os");
	lua_getfield(L, -1, "time");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_call(L, 0, 1);
		now = lua_tonumber(L, -1);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}

	lua_pushvalue(L, 8);
	lua_call(L, 0, 1);
	const bool admin_active = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	bool enabled = false;
	lua_getglobal(L, "core");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "settings");
		if (lua_istable(L, -1)) {
			const int settings = lua_gettop(L);
			lua_getfield(L, settings, "get_bool");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, settings);
				lua_pushliteral(L, "fm_earth_mob_anchor_background_rebuild");
				lua_pushboolean(L, false);
				lua_call(L, 3, 1);
				enabled = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	lua_pushcfunction(L, l_native_earth_anchor_background_step);
	for (int index : {1, 2, 3})
		lua_pushvalue(L, index);
	lua_pushnumber(L, chunksize);
	for (int index : {4, 5, 6, 7})
		lua_pushvalue(L, index);
	lua_pushnumber(L, now);
	lua_pushboolean(L, admin_active);
	lua_pushboolean(L, enabled);
	for (int index : {9, 10, 11})
		lua_pushvalue(L, index);
	lua_call(L, 14, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_background_enqueue_current(lua_State *L)
{
	lua_settop(L, 0);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, 0);
		return 0;
	}
	lua_getfield(L, -1, "get_connected_players");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return 0;
	lua_call(L, 0, 1);
	if (!lua_istable(L, -1))
		return 0;
	const int players = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_anchor_background_enqueue_if_enabled);
	lua_pushvalue(L, players);
	for (int index = 1; index <= 4; ++index)
		lua_pushvalue(L, lua_upvalueindex(index));
	lua_call(L, 5, 1);
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_background_register_enqueue(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);	 // Background rebuild state.
	luaL_checktype(L, 2, LUA_TFUNCTION); // Admin rebuild check.
	luaL_checktype(L, 3, LUA_TFUNCTION); // Cached chunk query.
	luaL_checktype(L, 4, LUA_TFUNCTION); // State persistence callback.
	const lua_Number interval = luaL_optnumber(L, 5, 30.0);
	const lua_Number max_dtime = luaL_optnumber(L, 6, 10.0);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_pushcclosure(L, l_native_earth_anchor_background_enqueue_current, 4);
	const int callback = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "register_native_periodic_step");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushnumber(L, interval);
	lua_pushvalue(L, callback);
	lua_pushnumber(L, max_dtime);
	lua_call(L, 3, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_background_step(lua_State *L)
{
	luaL_checkstack(L, 40, "Earth anchor background rebuild step stack");
	luaL_checktype(L, 1, LUA_TTABLE); // Background state.
	luaL_checkany(L, 2);			  // Mod storage.
	luaL_checktype(L, 3, LUA_TSTRING);
	const lua_Integer chunksize = luaL_checkinteger(L, 4);
	luaL_checktype(L, 5, LUA_TFUNCTION); // Accept-anchor callback.
	luaL_checkany(L, 6);				 // Optional poll callback.
	luaL_checkany(L, 7);				 // Optional cancel callback.
	luaL_checkany(L, 8);				 // Optional request callback.
	const double now = luaL_checknumber(L, 9);
	const bool admin_active = lua_toboolean(L, 10) != 0;
	const bool enabled = lua_toboolean(L, 11) != 0;
	luaL_checktype(L, 12, LUA_TFUNCTION); // Cached chunk query.
	luaL_checktype(L, 13, LUA_TFUNCTION); // State persistence callback.
	luaL_checktype(L, 14, LUA_TFUNCTION); // State clear callback.
	const int state = 1;
	const int storage = 2;
	const int identity = 3;
	const int accept = 5;
	const int poll = 6;
	const int cancel = 7;
	const int request = 8;
	const int cached = 12;
	const int save = 13;
	const int clear = 14;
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
	auto detail_text = [&](int index) {
		const char *value =
				lua_type(L, index) == LUA_TSTRING ? lua_tostring(L, index) : nullptr;
		return value ? std::string(value) : std::string("unknown error");
	};
	auto save_dirty_batch = [&](int batch) {
		lua_getfield(L, batch, "persist_dirty");
		const bool dirty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!dirty)
			return true;
		lua_pushvalue(L, save);
		lua_pushvalue(L, batch);
		lua_call(L, 1, 1);
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saved) {
			lua_pushnumber(L, now + 2.0);
			lua_setfield(L, batch, "next_attempt");
			return false;
		}
		lua_pushnil(L);
		lua_setfield(L, batch, "persist_dirty");
		return true;
	};
	lua_getfield(L, state, "background_rebuild_restore_checked");
	const bool restore_checked = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!restore_checked) {
		lua_pushboolean(L, true);
		lua_setfield(L, state, "background_rebuild_restore_checked");
		lua_getglobal(L, "pcall");
		lua_getfield(L, storage, "get_string");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 2);
			lua_pushboolean(L, false);
			lua_pushnil(L);
		} else {
			lua_pushvalue(L, storage);
			lua_pushliteral(L, "anchor_background_rebuild:state");
			lua_call(L, 3, 2);
		}
		const bool read_ok = lua_toboolean(L, -2) != 0;
		const int raw = lua_gettop(L);
		if (read_ok && lua_type(L, raw) == LUA_TSTRING &&
				lua_tostring(L, raw)[0] != '\0') {
			lua_getglobal(L, "pcall");
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "deserialize");
			lua_remove(L, -2);
			lua_pushvalue(L, raw);
			lua_pushboolean(L, true);
			lua_call(L, 3, 2);
			const bool decoded = lua_toboolean(L, -2) != 0 && lua_istable(L, -1);
			const int saved_state = lua_gettop(L);
			bool restored_valid = false;
			if (decoded) {
				lua_pushcfunction(L, l_native_earth_anchor_background_restore);
				lua_pushvalue(L, saved_state);
				lua_pushvalue(L, identity);
				lua_pushinteger(L, chunksize);
				lua_pushnumber(L, now);
				lua_call(L, 4, 2);
				const int restored = lua_gettop(L) - 1;
				const int retries = lua_gettop(L);
				restored_valid = lua_istable(L, retries);
				if (restored_valid) {
					lua_pushvalue(L, state);
					lua_pushvalue(L, retries);
					lua_setfield(L, -2, "background_rebuild_retry_queue");
					lua_pushvalue(L, restored);
					lua_setfield(L, -2, "background_rebuild_batch");
					lua_pop(L, 1);
					if (lua_istable(L, restored)) {
						lua_getfield(L, restored, "next_index");
						const lua_Integer next_index = lua_tointeger(L, -1);
						lua_pop(L, 1);
						lua_getfield(L, restored, "queue");
						const lua_Integer total = lua_objlen(L, -1);
						lua_pop(L, 1);
						std::ostringstream message;
						message << "[freeminer_earth_mobs] resuming saved background anchor "
								   "rebuild at chunk "
								<< std::min<lua_Integer>(next_index, total + 1) << "/"
								<< total;
						log("action", message.str());
					}
				} else {
					log("warning", "[freeminer_earth_mobs] discarding invalid background "
								   "anchor rebuild state");
					lua_pushvalue(L, clear);
					lua_call(L, 0, 1);
					const bool cleared = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					if (!cleared) {
						lua_pushboolean(L, true);
						lua_setfield(L, state, "background_rebuild_restore_failed");
						log("warning",
								"[freeminer_earth_mobs] could not clear invalid "
								"background anchor rebuild state; automatic resume is "
								"disabled");
					}
				}
			}
			lua_settop(L, 14);
			if (!read_ok) {
				lua_pushboolean(L, true);
				lua_setfield(L, state, "background_rebuild_restore_failed");
				log("warning",
						"[freeminer_earth_mobs] cannot read background anchor "
						"rebuild state; automatic resume is disabled for this session");
			}
		}
	}
		lua_getfield(L, state, "background_rebuild_batch");
		if (!lua_istable(L, -1))
			return 0;
		const int batch = lua_gettop(L);
		lua_getfield(L, batch, "active");
		const bool active = lua_istable(L, -1);
		lua_pop(L, 1);
		if (active) {
			lua_pushcfunction(L, l_native_earth_anchor_background_poll);
			lua_pushvalue(L, batch);
			lua_pushvalue(L, poll);
			lua_call(L, 2, 2);
			const bool poll_ok = lua_toboolean(L, -2) != 0;
			const int result = lua_gettop(L);
			if (!poll_ok) {
				log("warning", "[freeminer_earth_mobs] background anchor rebuild poll "
							   "failed: " +
									   detail_text(result));
				lua_pop(L, 1);
				lua_pushnil(L);
			}
			const int worker_result = lua_gettop(L);
			if (lua_toboolean(L, worker_result)) {
				lua_pushcfunction(L, l_native_earth_anchor_background_result);
				lua_pushvalue(L, batch);
				lua_pushvalue(L, worker_result);
				lua_pushinteger(L, chunksize);
				lua_pushvalue(L, accept);
				lua_pushnumber(L, now);
				lua_call(L, 5, 2);
				const int result_status = lua_gettop(L) - 1;
				const int result_detail = lua_gettop(L);
				const char *status_ptr = lua_tostring(L, result_status);
				const std::string status = status_ptr ? status_ptr : "";
				if (status == "storage_retry") {
					log("warning", "[freeminer_earth_mobs] anchor storage write failed; "
								   "retrying the same rebuild chunk");
				} else if (status == "failed") {
					log("warning", "[freeminer_earth_mobs] background anchor rebuild "
								   "failed: " +
										   detail_text(result_detail));
					lua_pushcfunction(L, l_native_earth_anchor_background_fail);
					lua_pushvalue(L, batch);
					lua_getfield(L, state, "background_rebuild_retry_queue");
					lua_pushnumber(L, now);
					lua_pushinteger(L, 3);
					lua_pushnumber(L, 3600.0);
					lua_pushinteger(L, 64);
					lua_call(L, 6, 1);
					const int fail_result = lua_gettop(L);
					if (!lua_isnil(L, fail_result)) {
						const std::string evicted = detail_text(fail_result);
						lua_getfield(L, batch, "queue");
						lua_getfield(L, batch, "next_index");
						const int previous = static_cast<int>(lua_tointeger(L, -1)) - 1;
						lua_pop(L, 1);
						lua_rawgeti(L, -1, previous);
						lua_pushcfunction(L, l_native_earth_anchor_chunk_key);
						lua_insert(L, -2);
						lua_call(L, 1, 1);
						const std::string replacement = detail_text(lua_gettop(L));
						log("warning",
								"[freeminer_earth_mobs] background anchor retry queue "
								"full; replaced deferred chunk " +
										evicted + " with " + replacement);
					}
				}
				lua_settop(L, worker_result - 1);
			} else {
				lua_pop(L, 1);
				lua_pushcfunction(L, l_native_earth_anchor_background_timeout);
				lua_pushvalue(L, batch);
				lua_pushnumber(L, now);
				lua_pushnumber(L, 300.0);
				lua_pushvalue(L, cancel);
				lua_call(L, 4, 1);
				const bool timed_out = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (timed_out) {
					log("warning",
							"[freeminer_earth_mobs] background anchor rebuild timed "
							"out; applying the bounded retry policy");
					lua_pushcfunction(L, l_native_earth_anchor_background_fail);
					lua_pushvalue(L, batch);
					lua_getfield(L, state, "background_rebuild_retry_queue");
					lua_pushnumber(L, now);
					lua_pushinteger(L, 3);
					lua_pushnumber(L, 3600.0);
					lua_pushinteger(L, 64);
					lua_call(L, 6, 1);
					const int fail_result = lua_gettop(L);
					if (!lua_isnil(L, -1)) {
						const std::string evicted = detail_text(lua_gettop(L));
						lua_getfield(L, batch, "queue");
						lua_getfield(L, batch, "next_index");
						const int previous = static_cast<int>(lua_tointeger(L, -1)) - 1;
						lua_pop(L, 1);
						lua_rawgeti(L, -1, previous);
						lua_pushcfunction(L, l_native_earth_anchor_chunk_key);
						lua_insert(L, -2);
						lua_call(L, 1, 1);
						const std::string replacement = detail_text(lua_gettop(L));
						log("warning",
								"[freeminer_earth_mobs] background anchor retry queue "
								"full; replaced deferred chunk " +
										evicted + " with " + replacement);
					}
					lua_settop(L, fail_result - 1);
				}
			}
		}
		lua_getfield(L, batch, "active");
		if (lua_istable(L, -1))
			return 0;
		lua_pop(L, 1);
		if (!save_dirty_batch(batch))
			return 0;
		lua_pushcfunction(L, l_native_earth_anchor_background_finish);
		lua_pushvalue(L, batch);
		lua_getfield(L, state, "background_rebuild_retry_queue");
		lua_pushvalue(L, save);
		lua_pushvalue(L, clear);
		lua_call(L, 4, 2);
		const bool finish_handled = lua_toboolean(L, -2) != 0;
		const bool release_batch = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		if (finish_handled) {
			if (release_batch) {
				lua_pushnil(L);
				lua_setfield(L, state, "background_rebuild_batch");
			}
			return 0;
		}
		if (!enabled || admin_active)
			return 0;
		lua_getfield(L, batch, "next_attempt");
		const double next_attempt = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (now < next_attempt)
			return 0;
		lua_pushcfunction(L, l_native_earth_anchor_background_skip_cached);
		lua_pushvalue(L, batch);
		lua_pushvalue(L, cached);
		lua_call(L, 2, 1);
		lua_pop(L, 1);
		if (!save_dirty_batch(batch))
			return 0;
		lua_getfield(L, batch, "queue");
		const int queue_count = static_cast<int>(lua_objlen(L, -1));
		lua_pop(L, 1);
		lua_getfield(L, batch, "next_index");
		const int next_index = static_cast<int>(lua_tointeger(L, -1));
		lua_pop(L, 1);
		if (next_index > queue_count)
			return 0;
		lua_pushcfunction(L, l_native_earth_anchor_background_request);
		lua_pushvalue(L, batch);
		lua_pushnumber(L, now);
		lua_pushvalue(L, request);
		lua_call(L, 3, 2);
		const char *request_status = lua_tostring(L, -2);
		if (request_status && std::string_view(request_status) == "error") {
			const std::string detail = detail_text(lua_gettop(L));
			log("warning", "[freeminer_earth_mobs] background anchor rebuild request "
						   "failed: " +
								   detail);
		}
		return 0;
	}

	int ModApiFmMob::l_native_earth_anchor_generated(lua_State * L)
	{
		lua_getglobal(L, "core");
		const int core = lua_gettop(L);
		lua_getfield(L, core, "get_mapgen_object");
		lua_pushliteral(L, "gennotify");
		lua_call(L, 1, 1);
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "custom");
			if (lua_istable(L, -1))
				lua_getfield(L, -1, "freeminer:earth_mob_anchors");
			else
				lua_pushnil(L);
		} else {
			lua_pushnil(L);
		}
		const int batch = lua_gettop(L);
		const bool has_batch = lua_toboolean(L, batch);
		lua_pushcfunction(L, l_native_earth_anchor_chunk_key);
		lua_pushvalue(L, 1);
		lua_call(L, 1, 1);
		const int key = lua_gettop(L);
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, batch);
		lua_pushvalue(L, key);
		lua_call(L, 4, 2);
		if (has_batch && !lua_toboolean(L, -2) && lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == "anchor storage write failed") {
			lua_getfield(L, core, "log");
			lua_pushliteral(L, "warning");
			lua_pushliteral(L,
					"[freeminer_earth_mobs] failed to persist generated anchor batch ");
			lua_pushvalue(L, key);
			lua_concat(L, 2);
			lua_call(L, 2, 0);
		}
		return 0;
	}

	int ModApiFmMob::l_native_earth_anchor_generated_register(lua_State * L)
	{
		luaL_checktype(L, 1, LUA_TFUNCTION);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_on_generated");
		lua_pushvalue(L, 1);
		lua_pushcclosure(L, l_native_earth_anchor_generated, 1);
		lua_call(L, 1, 0);
		return 0;
	}

	int ModApiFmMob::l_native_earth_anchor_chunk_cached(lua_State * L)
	{
		luaL_checktype(L, 2, LUA_TTABLE);
		luaL_checktype(L, 3, LUA_TTABLE);
		luaL_checktype(L, 4, LUA_TFUNCTION);
		luaL_checktype(L, 5, LUA_TFUNCTION);
		lua_pushvalue(L, 1);
		lua_gettable(L, 2);
		const bool cached = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (cached) {
			lua_pushboolean(L, true);
			return 1;
		}
		for (int i = 1, count = lua_objlen(L, 3); i <= count; ++i) {
			lua_rawgeti(L, 3, i);
			const int entry = lua_gettop(L);
			lua_getfield(L, entry, "key");
			const bool match = lua_equal(L, -1, 1);
			lua_pop(L, 1);
			if (!match) {
				lua_pop(L, 1);
				continue;
			}
			lua_pushvalue(L, 4);
			lua_pushvalue(L, entry);
			lua_call(L, 1, 1);
			const bool loaded = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (loaded) {
				lua_pushboolean(L, true);
				return 1;
			}
			lua_pushvalue(L, 5);
			lua_pushvalue(L, 1);
			lua_call(L, 1, 1);
			if (!lua_toboolean(L, -1))
				warningstream
						<< "[freeminer_earth_mobs] failed to remove damaged anchor cache entry "
						<< lua_tostring(L, 1) << "; background rebuild will replace it"
						<< std::endl;
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushboolean(L, false);
		return 1;
	}
