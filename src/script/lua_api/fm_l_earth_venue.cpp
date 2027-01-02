// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_converter.h"
#include "server/fm_earth_venue.h"
#include "server/fm_value.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr double pos_min = static_cast<double>(std::numeric_limits<pos_t>::min());
constexpr double pos_max = static_cast<double>(std::numeric_limits<pos_t>::max());

int fail(lua_State *L, const char *error)
{
	lua_pushnil(L);
	lua_pushstring(L, error);
	return 2;
}

bool read_position(lua_State *L, int index, v3pos_t &pos)
{
	if (!lua_istable(L, index))
		return false;
	const char *axes[3] = {"x", "y", "z"};
	std::int32_t values[3] = {0, 0, 0};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, index, axes[i]);
		const bool numeric = lua_type(L, -1) == LUA_TNUMBER;
		const double value = numeric ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (!numeric || !std::isfinite(value) || std::floor(value) != value ||
				value < pos_min || value > pos_max)
			return false;
		values[i] = static_cast<std::int32_t>(value);
	}
	pos = v3pos_t(static_cast<pos_t>(values[0]), static_cast<pos_t>(values[1]),
			static_cast<pos_t>(values[2]));
	return true;
}

bool read_integer(
		lua_State *L, int index, std::int64_t minimum, std::int64_t maximum, int &out)
{
	if (lua_type(L, index) != LUA_TNUMBER)
		return false;
	const double value = lua_tonumber(L, index);
	if (!std::isfinite(value) || std::floor(value) != value ||
			value < static_cast<double>(minimum) || value > static_cast<double>(maximum))
		return false;
	out = static_cast<int>(value);
	return true;
}

bool read_string(lua_State *L, int index, std::size_t limit, std::string &out)
{
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	if (!text || length > limit)
		return false;
	out.assign(text, length);
	return true;
}

bool read_dense_size(lua_State *L, int index, std::size_t limit, std::size_t &count)
{
	if (!lua_istable(L, index))
		return false;
	const std::size_t length = lua_objlen(L, index);
	if (length > limit)
		return false;
	std::size_t seen = 0;
	lua_pushnil(L);
	while (lua_next(L, index) != 0) {
		bool valid_key = false;
		if (lua_type(L, -2) == LUA_TNUMBER) {
			const double key = lua_tonumber(L, -2);
			valid_key = std::isfinite(key) && std::floor(key) == key && key >= 1.0 &&
						key <= static_cast<double>(length);
		}
		lua_pop(L, 1);
		if (!valid_key) {
			lua_pop(L, 1);
			return false;
		}
		if (++seen > length) {
			lua_pop(L, 1);
			return false;
		}
	}
	if (seen != length)
		return false;
	count = length;
	return true;
}

bool read_anchor(
		lua_State *L, int index, fm_earth_venue::Anchor &anchor, const char **error)
{
	if (!lua_istable(L, index)) {
		*error = "entry_not_table";
		return false;
	}
	lua_getfield(L, index, "anchor");
	const bool wrapped = !lua_isnil(L, -1);
	if (wrapped && !lua_istable(L, -1)) {
		lua_pop(L, 1);
		*error = "invalid_anchor";
		return false;
	}
	const int anchor_index = wrapped ? lua_gettop(L) : index;
	if (wrapped) {
		lua_getfield(L, index, "kind");
		const bool direct_kind = !lua_isnil(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, index, "pos");
		const bool direct_pos = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (direct_kind || direct_pos) {
			lua_pop(L, 1);
			*error = "ambiguous_entry";
			return false;
		}
	}

	bool valid = true;
	int kind = 0;
	lua_getfield(L, anchor_index, "kind");
	if (!read_integer(L, lua_gettop(L), 0, fm_earth_venue::max_kind, kind)) {
		*error = "invalid_anchor_kind";
		valid = false;
	}
	lua_pop(L, 1);

	if (valid) {
		lua_getfield(L, anchor_index, "pos");
		if (!read_position(L, lua_gettop(L), anchor.pos)) {
			*error = "invalid_anchor_pos";
			valid = false;
		}
		lua_pop(L, 1);
	}

	if (valid) {
		lua_getfield(L, anchor_index, "route_id");
		if (!lua_isnil(L, -1) &&
				!read_string(L, lua_gettop(L), fm_earth_venue::max_route_id_length,
						anchor.route_id)) {
			*error = "invalid_route_id";
			valid = false;
		}
		lua_pop(L, 1);
	}

	if (valid) {
		lua_getfield(L, anchor_index, "connected_routes");
		if (!lua_isnil(L, -1)) {
			const int routes_index = lua_gettop(L);
			std::size_t routes_count = 0;
			if (!read_dense_size(L, routes_index, fm_earth_venue::max_connected_routes,
						routes_count)) {
				*error = "invalid_connected_routes";
				valid = false;
			} else {
				std::set<std::string> seen;
				for (std::size_t i = 1; valid && i <= routes_count; ++i) {
					lua_rawgeti(L, routes_index, static_cast<lua_Integer>(i));
					std::string route;
					if (!read_string(L, lua_gettop(L),
								fm_earth_venue::max_route_id_length, route)) {
						*error = "invalid_connected_route";
						valid = false;
					} else if (!seen.insert(route).second) {
						*error = "duplicate_connected_route";
						valid = false;
					}
					lua_pop(L, 1);
					if (valid)
						anchor.connected_routes.push_back(std::move(route));
				}
			}
		}
		lua_pop(L, 1);
	}

	if (valid) {
		lua_getfield(L, anchor_index, "opening_hours");
		if (!lua_isnil(L, -1) &&
				!read_string(L, lua_gettop(L), fm_earth_venue::max_opening_hours_length,
						anchor.opening_hours)) {
			*error = "invalid_opening_hours";
			valid = false;
		}
		lua_pop(L, 1);
	}

	if (valid)
		anchor.kind = kind;
	if (wrapped)
		lua_pop(L, 1);
	return valid;
}

bool read_component(
		lua_State *L, int index, fm_earth_venue::Query &query, const char **error)
{
	if (lua_isnoneornil(L, index))
		return true;
	if (!lua_istable(L, index)) {
		*error = "invalid_component";
		return false;
	}
	std::size_t total = 0;
	bool numeric_keys = false;
	bool string_keys = false;
	std::vector<std::size_t> numeric_indices;
	lua_pushnil(L);
	while (lua_next(L, index) != 0) {
		const int key_type = lua_type(L, -2);
		if (key_type == LUA_TNUMBER) {
			numeric_keys = true;
			const double key = lua_tonumber(L, -2);
			if (!std::isfinite(key) || std::floor(key) != key || key < 1.0 ||
					key > static_cast<double>(fm_earth_venue::max_component_routes)) {
				lua_pop(L, 2);
				*error = "invalid_component_key";
				return false;
			}
			numeric_indices.push_back(static_cast<std::size_t>(key));
		} else if (key_type == LUA_TSTRING) {
			string_keys = true;
		} else {
			lua_pop(L, 2);
			*error = "invalid_component_key";
			return false;
		}
		lua_pop(L, 1);
		if (++total > fm_earth_venue::max_component_routes) {
			lua_pop(L, 1);
			*error = "too_many_component_routes";
			return false;
		}
	}
	if (total == 0)
		return true;
	if (numeric_keys && string_keys) {
		*error = "ambiguous_component";
		return false;
	}

	std::set<std::string> seen;
	if (numeric_keys) {
		std::vector<bool> present(total + 1, false);
		for (const std::size_t key : numeric_indices) {
			if (key > total || present[key]) {
				*error = "component_not_dense";
				return false;
			}
			present[key] = true;
		}
		for (std::size_t i = 1; i <= total; ++i) {
			lua_rawgeti(L, index, static_cast<lua_Integer>(i));
			std::string route;
			if (!read_string(
						L, lua_gettop(L), fm_earth_venue::max_route_id_length, route)) {
				lua_pop(L, 1);
				*error = "invalid_component_route";
				return false;
			}
			lua_pop(L, 1);
			if (!seen.insert(route).second) {
				*error = "duplicate_component_route";
				return false;
			}
			query.component.push_back(std::move(route));
		}
	} else {
		lua_pushnil(L);
		while (lua_next(L, index) != 0) {
			std::string route;
			if (!read_string(L, lua_gettop(L) - 1, fm_earth_venue::max_route_id_length,
						route)) {
				lua_pop(L, 2);
				*error = "invalid_component_key";
				return false;
			}
			const bool enabled = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (enabled)
				query.component.push_back(std::move(route));
		}
	}
	query.has_component = !query.component.empty();
	return true;
}
} // namespace

int ModApiFmMob::l_native_earth_mob_assign_venue_leg(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TTABLE);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 3);
	lua_getfield(L, 2, "home");
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 6);
	lua_pushnil(L);
	lua_getfield(L, 2, "failed_venue_legs");
	lua_call(L, 7, 1);
	if (lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1))) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int leg = lua_gettop(L);
	for (int set = 0; set < 2; ++set) {
		lua_pushcfunction(L, l_set_native_mob_task_target);
		lua_pushvalue(L, 1);
		if (set)
			lua_pushvalue(L, leg);
		else
			lua_pushnil(L);
		if (set)
			lua_pushnumber(L, 1.5);
		lua_call(L, set ? 3 : 2, 1);
		const bool ok = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (set && !ok) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_pushvalue(L, leg);
	lua_setfield(L, 2, "destination");
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_venue_routes(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	lua_createtable(L, 0, 3);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_mob_assign_venue_leg, 1);
	lua_setfield(L, -2, "assign");
	lua_pushcfunction(L, l_native_earth_mob_remember_venue_failure);
	lua_setfield(L, -2, "remember_failed");
	return 1;
}

int ModApiFmMob::l_native_earth_mob_remember_route_failure(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const char *field = luaL_checkstring(L, 2);
	if (!lua_istable(L, 3))
		return 0;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, 3, axis);
		if (axis[0] != 'z')
			lua_pushliteral(L, ":");
	}
	lua_concat(L, 5);
	const int key = lua_gettop(L);
	lua_getfield(L, 1, field);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, 1, field);
	}
	const int entries = lua_gettop(L);
	lua_pushvalue(L, key);
	lua_gettable(L, entries);
	const bool exists = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!exists) {
		int count = 0;
		double oldest = 0;
		std::string oldest_key;
		lua_pushnil(L);
		while (lua_next(L, entries)) {
			++count;
			const double expiry = luaL_checknumber(L, -1);
			if (oldest_key.empty() || expiry < oldest) {
				oldest = expiry;
				oldest_key = luaL_checkstring(L, -2);
			}
			lua_pop(L, 1);
		}
		if (count >= 16 && !oldest_key.empty()) {
			lua_pushnil(L);
			lua_setfield(L, entries, oldest_key.c_str());
		}
	}
	lua_pushvalue(L, key);
	lua_pushvalue(L, 4);
	lua_settable(L, entries);
	return 0;
}

int ModApiFmMob::l_native_earth_mob_remember_venue_failure(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (!lua_istable(L, 2))
		return 0;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, 2, axis);
		if (lua_type(L, -1) != LUA_TNUMBER)
			return 0;
		if (axis[0] != 'z')
			lua_pushliteral(L, ":");
	}
	lua_concat(L, 5);
	const int key = lua_gettop(L);
	lua_getfield(L, 1, "failed_venue_legs");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, 1, "failed_venue_legs");
	}
	lua_pushvalue(L, key);
	lua_pushvalue(L, 3);
	lua_settable(L, -3);
	return 0;
}

int ModApiFmMob::l_native_earth_mob_market_seller(lua_State *L)
{
	lua_pushcfunction(L, l_native_earth_mob_market_seller_eligible);
	for (int i = 1; i <= 9; ++i)
		lua_pushvalue(L, i);
	lua_call(L, 9, 1);
	const bool eligible = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!eligible) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushcfunction(L, l_native_earth_mob_market_anchor);
	lua_pushvalue(L, 10);
	lua_getfield(L, 1, "workplace_key");
	lua_getfield(L, 1, "workplace_goal_pos");
	lua_pushvalue(L, 11);
	lua_pushvalue(L, 12);
	lua_call(L, 5, 1);
	if (lua_isnil(L, -1))
		return 1;
	lua_getfield(L, 1, "workplace_key");
	lua_insert(L, -2);
	return 2;
}

int ModApiFmMob::l_native_earth_mob_market_seller_eligible(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const v3opos_t position = check_v3o(L, 2);
	lua_getfield(L, 1, "workplace_kind");
	const bool market = lua_tointeger(L, -1) == 7;
	lua_pop(L, 1);
	lua_getfield(L, 1, "workplace_key");
	const bool has_key = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	const int weekday = luaL_checkinteger(L, 3);
	const int market_day = luaL_checkinteger(L, 4);
	const double time = luaL_checknumber(L, 5);
	const double start = luaL_checknumber(L, 6);
	const char *schedule = lua_tostring(L, 7);
	const bool rain = lua_toboolean(L, 8);
	const bool open = lua_toboolean(L, 9);
	lua_getfield(L, 1, "workplace_goal_pos");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3opos_t goal = check_v3o(L, -1);
	lua_pop(L, 1);
	const double dx = position.X - goal.X, dy = position.Y - goal.Y,
				 dz = position.Z - goal.Z;
	lua_pushboolean(L, market && has_key && weekday == market_day &&
							   (!schedule || std::string_view(schedule) != "home") &&
							   !rain && time >= start && time < 0.541667 && open &&
							   dx * dx + dy * dy + dz * dz <= 2.5 * 2.5);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_market_anchor(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const v3opos_t goal = check_v3o(L, 3);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	lua_pushcfunction(L, l_native_earth_mob_anchor_source_count);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 2);
	lua_call(L, 2, 1);
	const bool unique = lua_tointeger(L, -1) == 1;
	lua_pop(L, 1);
	if (!unique) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		if (lua_istable(L, -1)) {
			const int batch = lua_gettop(L);
			for (std::size_t i = 1; i <= lua_objlen(L, batch); ++i) {
				lua_rawgeti(L, batch, static_cast<int>(i));
				const int anchor = lua_gettop(L);
				lua_pushcfunction(L, l_native_earth_mob_anchor_source_key);
				lua_pushvalue(L, anchor);
				lua_call(L, 1, 1);
				const bool same_key = lua_equal(L, -1, 2);
				lua_pop(L, 1);
				lua_getfield(L, anchor, "kind");
				const bool kind = lua_tointeger(L, -1) == 7;
				lua_pop(L, 1);
				lua_getfield(L, anchor, "workplace_kind");
				const bool market = lua_tointeger(L, -1) == 7;
				lua_pop(L, 1);
				if (same_key && kind && market) {
					lua_getfield(L, anchor, "pos");
					const v3opos_t pos = check_v3o(L, -1);
					lua_pop(L, 1);
					if (pos == goal) {
						lua_pushvalue(L, 5);
						lua_pushvalue(L, anchor);
						lua_pushliteral(L, "");
						lua_call(L, 2, 1);
						const bool safe = lua_toboolean(L, -1);
						lua_pop(L, 1);
						if (safe)
							return 1;
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_nearest_market(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const v3opos_t position = check_v3o(L, 2);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	double nearest_distance = 65.0;
	std::string nearest;
	for (std::size_t i = 1; i <= lua_objlen(L, 1); ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "anchor");
		const int anchor = lua_gettop(L);
		lua_getfield(L, anchor, "workplace_kind");
		const bool market = lua_tointeger(L, -1) == 7;
		lua_pop(L, 1);
		lua_getfield(L, anchor, "pos");
		const v3opos_t target = check_v3o(L, -1);
		lua_pop(L, 1);
		const double dx = target.X - position.X, dy = target.Y - position.Y,
					 dz = target.Z - position.Z;
		const double distance = dx * dx + dy * dy + dz * dz;
		if (market && distance <= 64 && distance < nearest_distance) {
			lua_pushcfunction(L, l_native_earth_mob_anchor_source_count);
			lua_pushvalue(L, 3);
			lua_getfield(L, entry, "key");
			lua_call(L, 2, 1);
			const bool unique = lua_tointeger(L, -1) == 1;
			lua_pop(L, 1);
			if (unique) {
				lua_pushvalue(L, 4);
				lua_pushvalue(L, anchor);
				lua_pushliteral(L, "");
				lua_call(L, 2, 1);
				const bool safe = lua_toboolean(L, -1);
				lua_pop(L, 1);
				if (safe) {
					lua_getfield(L, entry, "key");
					nearest = luaL_checkstring(L, -1);
					lua_pop(L, 1);
					nearest_distance = distance;
				}
			}
		}
		lua_pop(L, 2);
	}
	if (nearest.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, nearest.data(), nearest.size());
	return 1;
}

int ModApiFmMob::l_native_earth_mob_open_venues(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	lua_newtable(L);
	const int result = lua_gettop(L);
	int count = 0;
	for (std::size_t i = 1; i <= lua_objlen(L, 1); ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		const int entry = lua_gettop(L);
		lua_pushvalue(L, 2);
		lua_getfield(L, entry, "anchor");
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 4);
		lua_call(L, 3, 1);
		const bool open = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (open) {
			lua_pushvalue(L, entry);
			lua_rawseti(L, result, ++count);
		}
		lua_pop(L, 1);
	}
	return 1;
}

int ModApiFmMob::l_native_earth_mob_open_workplaces(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	lua_newtable(L);
	const int matches = lua_gettop(L);
	lua_newtable(L);
	const int legacy = lua_gettop(L);
	int match_count = 0, legacy_count = 0;
	bool typed = false;
	for (std::size_t i = 1; i <= lua_objlen(L, 1); ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "anchor");
		const int anchor = lua_gettop(L);
		lua_getfield(L, anchor, "workplace_kind");
		const bool match = lua_equal(L, -1, 2);
		const bool untyped = lua_isnil(L, -1);
		lua_pop(L, 1);
		typed = typed || match;
		if (match || untyped) {
			lua_pushvalue(L, 3);
			lua_pushvalue(L, anchor);
			lua_pushvalue(L, 4);
			lua_pushvalue(L, 5);
			lua_call(L, 3, 1);
			const bool open = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (open) {
				lua_pushvalue(L, entry);
				lua_rawseti(L, match ? matches : legacy,
						match ? ++match_count : ++legacy_count);
			}
		}
		lua_pop(L, 2);
	}
	lua_pushvalue(L, typed ? matches : legacy);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_venue_filter(lua_State *L)
{
	if (!lua_istable(L, 1))
		return fail(L, "entries_not_table");
	if (lua_objlen(L, 1) > static_cast<lua_Integer>(fm_earth_venue::max_entries))
		return fail(L, "too_many_entries");
	std::size_t entry_count = 0;
	if (!read_dense_size(L, 1, fm_earth_venue::max_entries, entry_count))
		return fail(L, "entries_not_dense");

	std::vector<fm_earth_venue::Anchor> anchors;
	anchors.reserve(entry_count);
	for (std::size_t i = 1; i <= entry_count; ++i) {
		lua_rawgeti(L, 1, static_cast<lua_Integer>(i));
		fm_earth_venue::Anchor anchor;
		const char *error = nullptr;
		const bool valid = read_anchor(L, lua_gettop(L), anchor, &error);
		lua_pop(L, 1);
		if (!valid)
			return fail(L, error ? error : "invalid_entry");
		anchors.push_back(std::move(anchor));
	}

	fm_earth_venue::Query query;
	if (!read_integer(L, 2, 0, fm_earth_venue::max_kind, query.kind))
		return fail(L, "invalid_kind");
	if (!read_position(L, 3, query.center))
		return fail(L, "invalid_center");
	if (!read_integer(L, 4, 0, fm_earth_venue::max_radius, query.radius))
		return fail(L, "invalid_radius");
	const char *component_error = nullptr;
	if (!read_component(L, 5, query, &component_error))
		return fail(L, component_error ? component_error : "invalid_component");
	query.check_open = lua_toboolean(L, 6);
	if (!read_integer(L, 7, 0, fm_earth_venue::max_day, query.day))
		return fail(L, "invalid_day");
	if (lua_type(L, 8) != LUA_TNUMBER)
		return fail(L, "invalid_timeofday");
	query.timeofday = lua_tonumber(L, 8);
	if (!std::isfinite(query.timeofday) || query.timeofday < 0.0 || query.timeofday > 1.0)
		return fail(L, "invalid_timeofday");
	if (!read_integer(L, 9, 0, 6, query.weekday_origin))
		return fail(L, "invalid_weekday_origin");

	std::string filter_error;
	const auto matches = fm_earth_venue::filter(anchors, query, &filter_error);
	if (!matches)
		return fail(L, filter_error.c_str());

	lua_createtable(L, static_cast<int>(matches->size()), 0);
	lua_Integer out_index = 1;
	for (const std::size_t index : *matches) {
		lua_pushinteger(L, static_cast<lua_Integer>(index));
		lua_rawseti(L, -2, out_index++);
	}
	return 1;
}

namespace
{
v3opos_t routePosition(lua_State *L, int table)
{
	luaL_checktype(L, table, LUA_TTABLE);
	v3opos_t result;
	for (const auto &[axis, value] : {std::pair{"x", &result.X},
				 std::pair{"y", &result.Y}, std::pair{"z", &result.Z}}) {
		lua_getfield(L, table, axis);
		*value = luaL_checknumber(L, -1);
		lua_pop(L, 1);
	}
	return result;
}

double routeDistanceSquared(const v3opos_t &a, const v3opos_t &b)
{
	const double x = double(a.X) - b.X;
	const double y = double(a.Y) - b.Y;
	const double z = double(a.Z) - b.Z;
	return x * x + y * y + z * z;
}

std::vector<std::string> routeIds(lua_State *L, int anchor)
{
	std::vector<std::string> ids;
	lua_getfield(L, anchor, "route_id");
	if (lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1))
		ids.emplace_back(lua_tostring(L, -1));
	lua_pop(L, 1);
	lua_getfield(L, anchor, "connected_routes");
	if (lua_istable(L, -1)) {
		const int list = lua_gettop(L);
		for (int i = 1, count = lua_objlen(L, list); i <= count; ++i) {
			lua_rawgeti(L, list, i);
			if (lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1)) {
				const std::string id = lua_tostring(L, -1);
				if (std::find(ids.begin(), ids.end(), id) == ids.end())
					ids.push_back(id);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	return ids;
}

bool inRouteComponent(lua_State *L, int component, const std::vector<std::string> &ids)
{
	if (!lua_istable(L, component))
		return false;
	for (const auto &id : ids) {
		lua_getfield(L, component, id.c_str());
		const bool present = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (present)
			return true;
	}
	return false;
}
}

int ModApiFmMob::l_native_earth_mob_route_target(lua_State *L)
{
	// Arguments: origin, entries, excluded key, home, radius, component,
	// game site validation callback, batched native route-cost callback.
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 7, LUA_TFUNCTION);
	luaL_checktype(L, 8, LUA_TFUNCTION);
	const auto origin = routePosition(L, 1);
	const auto home = routePosition(L, 4);
	const double radius = luaL_checknumber(L, 5);
	struct Candidate
	{
		int index;
		double distance;
	};
	std::vector<Candidate> candidates;
	for (int i = 1, count = lua_objlen(L, 2); i <= count && candidates.size() < 128;
			++i) {
		lua_rawgeti(L, 2, i);
		lua_getfield(L, -1, "key");
		const bool excluded = lua_equal(L, -1, 3);
		lua_pop(L, 1);
		lua_getfield(L, -1, "anchor");
		const int anchor = lua_gettop(L);
		lua_getfield(L, anchor, "pos");
		const auto destination = routePosition(L, lua_gettop(L));
		lua_pop(L, 1);
		bool compatible = lua_isnil(L, 6) || destination.Y == home.Y;
		if (!compatible && lua_istable(L, 6)) {
			lua_getfield(L, anchor, "route_id");
			lua_gettable(L, 6);
			compatible = lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		const double distance = routeDistanceSquared(origin, destination);
		if (!excluded && compatible && distance >= 9 && distance <= 1024 &&
				routeDistanceSquared(home, destination) <= radius * radius)
			candidates.push_back({i, distance});
		lua_pop(L, 2);
	}
	std::stable_sort(candidates.begin(), candidates.end(),
			[](const Candidate &a, const Candidate &b) {
				return a.distance < b.distance;
			});
	lua_newtable(L);
	const int targets = lua_gettop(L);
	std::vector<int> checked;
	for (std::size_t i = 0; i < candidates.size() && i < 32 && checked.size() < 8; ++i) {
		lua_rawgeti(L, 2, candidates[i].index);
		lua_getfield(L, -1, "anchor");
		const int anchor = lua_gettop(L);
		lua_pushvalue(L, 7);
		lua_pushvalue(L, anchor);
		lua_pushliteral(L, "");
		lua_call(L, 2, 1);
		const bool valid = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (valid) {
			checked.push_back(candidates[i].index);
			lua_getfield(L, anchor, "pos");
			lua_rawseti(L, targets, checked.size());
		}
		lua_pop(L, 2);
	}
	if (checked.empty())
		return 0;
	lua_pushvalue(L, 8);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, targets);
	lua_call(L, 2, 1);
	const int costs = lua_gettop(L);
	for (std::size_t i = 0; i < checked.size(); ++i) {
		if (lua_istable(L, costs))
			lua_rawgeti(L, costs, i + 1);
		else
			lua_pushnil(L);
		if (lua_isnil(L, -1)) {
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushliteral(L, "route pending");
			return 3;
		}
		const bool reachable = lua_tonumber(L, -1) >= 0;
		lua_pop(L, 1);
		if (reachable) {
			lua_rawgeti(L, 2, checked[i]);
			const int entry = lua_gettop(L);
			lua_getfield(L, entry, "anchor");
			const int anchor = lua_gettop(L);
			lua_getfield(L, anchor, "pos");
			lua_getfield(L, entry, "key");
			lua_pushnil(L);
			lua_getfield(L, anchor, "route_id");
			return 4;
		}
	}
	return 0;
}

int ModApiFmMob::l_native_earth_mob_workplace_leg(lua_State *L)
{
	// Origin, destination, component, failed positions, nearby street entries,
	// site validation, route costs, graph anchors, goal routes and graph limit.
	lua_settop(L, 10);
	const auto origin = routePosition(L, 1);
	const auto destination = routePosition(L, 2);
	luaL_checktype(L, 5, LUA_TTABLE);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	luaL_checktype(L, 7, LUA_TFUNCTION);
	const auto failed = [L](int pos) {
		if (!lua_istable(L, 4))
			return false;
		lua_getfield(L, pos, "x");
		lua_pushliteral(L, ":");
		lua_getfield(L, pos, "y");
		lua_pushliteral(L, ":");
		lua_getfield(L, pos, "z");
		lua_concat(L, 5);
		lua_gettable(L, 4);
		const bool result = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return result;
	};
	const bool direct = std::max({std::abs(double(destination.X) - origin.X),
								std::abs(double(destination.Y) - origin.Y),
								std::abs(double(destination.Z) - origin.Z)}) <= 18 &&
						!failed(2);
	lua_newtable(L);
	const int targets = lua_gettop(L);
	struct Leg
	{
		v3opos_t position;
		std::vector<std::string> routes;
		int target;
	};
	std::vector<Leg> legs;
	int count = 0;
	if (direct) {
		lua_pushvalue(L, 2);
		lua_rawseti(L, targets, ++count);
	}
	for (int i = 1, size = lua_objlen(L, 5); i <= size && count < 16; ++i) {
		lua_rawgeti(L, 5, i);
		lua_getfield(L, -1, "anchor");
		const int anchor = lua_gettop(L);
		auto ids = routeIds(L, anchor);
		lua_getfield(L, anchor, "pos");
		const int pos = lua_gettop(L);
		if (inRouteComponent(L, 3, ids) && !failed(pos)) {
			lua_pushvalue(L, 6);
			lua_pushvalue(L, anchor);
			lua_pushliteral(L, "");
			lua_call(L, 2, 1);
			const bool valid = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (valid) {
				legs.push_back({routePosition(L, pos), std::move(ids), ++count});
				lua_pushvalue(L, pos);
				lua_rawseti(L, targets, count);
			}
		}
		lua_pop(L, 3);
	}
	if (!count)
		return 0;
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, targets);
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1))
		return 0;
	const int costs = lua_gettop(L);
	const auto reachable = [L, costs](int index) {
		lua_rawgeti(L, costs, index);
		const bool result = lua_isnumber(L, -1) && lua_tonumber(L, -1) >= 0;
		lua_pop(L, 1);
		return result;
	};
	if (direct && reachable(1)) {
		lua_pushvalue(L, 2);
		return 1;
	}
	legs.erase(std::remove_if(legs.begin(), legs.end(),
					   [&](const Leg &leg) { return !reachable(leg.target); }),
			legs.end());
	if (legs.empty())
		return 0;
	if (lua_istable(L, 8) && lua_istable(L, 9)) {
		lua_pushcfunction(L, l_native_earth_mob_route_graph_distances);
		lua_pushvalue(L, 8);
		lua_pushvalue(L, 9);
		lua_pushvalue(L, 10);
		lua_call(L, 3, 1);
		if (lua_istable(L, -1)) {
			const int distances = lua_gettop(L);
			const auto route_distance = [L, distances](const std::string &id) {
				lua_getfield(L, distances, id.c_str());
				const double distance = lua_isnumber(L, -1)
												? lua_tonumber(L, -1)
												: std::numeric_limits<double>::infinity();
				lua_pop(L, 1);
				return distance;
			};
			double current = std::numeric_limits<double>::infinity();
			for (const auto &leg : legs)
				for (const auto &id : leg.routes)
					current = std::min(current, route_distance(id));
			if (std::isfinite(current) && current > 0) {
				for (const auto &leg : legs) {
					bool has_current = false, advances = false;
					for (const auto &id : leg.routes) {
						const double distance = route_distance(id);
						has_current |= distance == current;
						advances |= distance < current;
					}
					if (has_current && advances) {
						lua_rawgeti(L, targets, leg.target);
						return 1;
					}
				}
			}
		}
		lua_pop(L, 1);
	}
	const double initial = routeDistanceSquared(origin, destination);
	double best = std::numeric_limits<double>::infinity();
	int selected = 0;
	for (const auto &leg : legs) {
		const double remaining = routeDistanceSquared(leg.position, destination);
		if (remaining + 1 < initial && remaining < best) {
			best = remaining;
			selected = leg.target;
		}
	}
	if (!selected)
		return 0;
	lua_rawgeti(L, targets, selected);
	return 1;
}

namespace
{
std::uint64_t workplaceHash(lua_State *L, int index)
{
	std::size_t size;
	const char *key = luaL_checklstring(L, index, &size);
	std::uint64_t hash = 5381;
	for (std::size_t i = 0; i < size; ++i)
		hash = (hash * 33 + static_cast<unsigned char>(key[i])) % 2147483647;
	return hash;
}

void pushRouteIds(lua_State *L, const std::vector<std::string> &ids)
{
	lua_createtable(L, ids.size(), 0);
	int index = 0;
	for (const auto &id : ids) {
		lua_pushlstring(L, id.data(), id.size());
		lua_rawseti(L, -2, ++index);
	}
}
}

int ModApiFmMob::l_native_earth_mob_route_ids(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	pushRouteIds(L, routeIds(L, 1));
	return 1;
}

int ModApiFmMob::l_native_earth_mob_route_contains(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushboolean(L, inRouteComponent(L, 2, routeIds(L, 1)));
	return 1;
}

int ModApiFmMob::l_native_earth_mob_route_compatible(lua_State *L)
{
	bool compatible = !lua_toboolean(L, 1) || lua_equal(L, 3, 4);
	if (!compatible) {
		lua_pushvalue(L, 2);
		lua_gettable(L, 1);
		compatible = lua_isboolean(L, -1) && lua_toboolean(L, -1);
		lua_pop(L, 1);
	}
	lua_pushboolean(L, compatible);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_work_shift(lua_State *L)
{
	if (lua_gettop(L) >= 4 &&
			(lua_type(L, 3) != LUA_TNUMBER ||
					(lua_tonumber(L, 3) != 2 && lua_tonumber(L, 3) != 5) ||
					!lua_isboolean(L, 4) || !lua_toboolean(L, 4))) {
		lua_pushliteral(L, "day");
		return 1;
	}
	const auto hash = workplaceHash(L, 1);
	const int percent = std::clamp<int>(luaL_checkinteger(L, 2), 0, 100);
	lua_pushstring(L, hash % 100 < static_cast<unsigned>(percent) ? "evening" : "day");
	return 1;
}

int ModApiFmMob::l_native_earth_mob_workplace_kind(lua_State *L)
{
	const auto hash = workplaceHash(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	const bool has_home = lua_istable(L, 3);
	const auto home = has_home ? routePosition(L, 3) : v3opos_t();
	const double saved_value = lua_tonumber(L, 5);
	const int saved =
			saved_value >= 1 && saved_value <= 9 && std::floor(saved_value) == saved_value
					? static_cast<int>(saved_value)
					: 0;
	const bool evening = lua_toboolean(L, 6);
	std::set<int> available;
	for (int i = 1, count = lua_objlen(L, 2); has_home && i <= count; ++i) {
		lua_rawgeti(L, 2, i);
		lua_getfield(L, -1, "anchor");
		const int anchor = lua_gettop(L);
		lua_getfield(L, anchor, "workplace_kind");
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (value >= 1 && value <= 9 && std::floor(value) == value) {
			lua_getfield(L, anchor, "pos");
			const auto pos = routePosition(L, lua_gettop(L));
			lua_pop(L, 1);
			bool compatible = lua_isnil(L, 4) || home.Y == pos.Y;
			if (!compatible && lua_istable(L, 4)) {
				lua_getfield(L, anchor, "route_id");
				lua_gettable(L, 4);
				compatible = lua_toboolean(L, -1);
				lua_pop(L, 1);
			}
			if (compatible)
				available.insert(static_cast<int>(value));
		}
		lua_pop(L, 2);
	}
	int selected = saved;
	bool persist = false;
	if (!(saved && (available.empty() || available.count(saved)) &&
				(!evening || saved == 2 || saved == 5))) {
		if (!available.empty()) {
			std::vector<int> choices;
			if (evening) {
				for (int kind : available)
					if (kind == 2 || kind == 5)
						choices.push_back(kind);
			}
			if (choices.empty())
				choices.assign(available.begin(), available.end());
			selected = choices[hash % choices.size()];
			persist = true;
		} else if (!saved) {
			selected = hash % 6 + 1;
		}
	}
	lua_pushinteger(L, selected);
	lua_pushboolean(L, available.count(selected));
	lua_pushboolean(L, persist);
	return 3;
}

int ModApiFmMob::l_native_earth_mob_find_workplace(lua_State *L)
{
	// Candidate entries, workplace kind, component, opening check, site check,
	// and a route-leg callback accepting destination and goal route IDs.
	luaL_checktype(L, 1, LUA_TTABLE);
	const int kind = luaL_checkinteger(L, 2);
	for (int i = 4; i <= 6; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	struct Entry
	{
		int index;
		std::vector<std::string> routes;
		bool typed;
	};
	std::vector<Entry> candidates;
	bool has_typed = false;
	for (int i = 1, count = lua_objlen(L, 1); i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		lua_getfield(L, -1, "anchor");
		const int anchor = lua_gettop(L);
		lua_getfield(L, anchor, "workplace_kind");
		const bool typed = lua_isnumber(L, -1) && lua_tonumber(L, -1) == kind;
		const bool legacy = lua_isnil(L, -1);
		lua_pop(L, 1);
		if (typed || legacy) {
			auto ids = routeIds(L, anchor);
			if (inRouteComponent(L, 3, ids)) {
				has_typed |= typed;
				candidates.push_back({i, std::move(ids), typed});
			}
		}
		lua_pop(L, 2);
	}
	int considered = 0;
	for (const auto &candidate : candidates) {
		if (considered >= 16)
			break;
		if (candidate.typed != has_typed)
			continue;
		lua_rawgeti(L, 1, candidate.index);
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "anchor");
		const int anchor = lua_gettop(L);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, anchor);
		lua_call(L, 1, 1);
		const bool open = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (open) {
			++considered;
			lua_pushvalue(L, 5);
			lua_pushvalue(L, anchor);
			lua_pushliteral(L, "");
			lua_call(L, 2, 1);
			const bool valid = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (valid) {
				pushRouteIds(L, candidate.routes);
				const int ids = lua_gettop(L);
				lua_pushvalue(L, 6);
				lua_getfield(L, anchor, "pos");
				lua_pushvalue(L, ids);
				lua_call(L, 2, 1);
				if (lua_toboolean(L, -1)) {
					lua_pushvalue(L, entry);
					lua_pushvalue(L, -2);
					lua_pushvalue(L, ids);
					return 3;
				}
				lua_pop(L, 2);
			}
		}
		lua_pop(L, 2);
	}
	return 0;
}

int ModApiFmMob::l_native_earth_mob_route_component(lua_State *L)
{
	// Cache, key, time, identity, route ID, route limit, storage read/write,
	// and anchor collection. Component computation is native.
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::string key = luaL_checkstring(L, 2);
	const double now = luaL_checknumber(L, 3);
	const std::string identity = luaL_checkstring(L, 4);
	const std::string start = luaL_checkstring(L, 5);
	const auto limit =
			static_cast<std::size_t>(std::max<lua_Integer>(0, luaL_checkinteger(L, 6)));
	for (int i = 7; i <= 9; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	lua_getfield(L, 1, key.c_str());
	if (lua_istable(L, -1)) {
		const int cached = lua_gettop(L);
		lua_getfield(L, cached, "expires");
		const bool fresh = lua_tonumber(L, -1) > now;
		lua_pop(L, 1);
		if (fresh) {
			lua_getfield(L, cached, "routes");
			lua_getfield(L, cached, "anchors");
			return 2;
		}
	}
	lua_pop(L, 1);
	lua_pushvalue(L, 9);
	lua_call(L, 0, 1);
	const int anchors = lua_gettop(L);
	luaL_checktype(L, anchors, LUA_TTABLE);
	std::uint64_t hash = 5381;
	const auto add = [L, &hash]() {
		std::size_t size = 0;
		const char *value = lua_tolstring(L, -1, &size);
		for (std::size_t i = 0; value && i < size; ++i)
			hash = (hash * 33 + static_cast<unsigned char>(value[i])) % 2147483647;
		hash = (hash * 33 + 124) % 2147483647;
		lua_pop(L, 1);
	};
	const int anchor_count = lua_objlen(L, anchors);
	for (int i = 1; i <= anchor_count; ++i) {
		lua_rawgeti(L, anchors, i);
		lua_getfield(L, -1, "key");
		add();
		lua_getfield(L, -1, "anchor");
		const int anchor = lua_gettop(L);
		lua_getfield(L, anchor, "pos");
		const int pos = lua_gettop(L);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, pos, axis);
			add();
		}
		lua_pop(L, 1);
		for (const char *field : {"route_id", "route_layer", "source_node_id"}) {
			lua_getfield(L, anchor, field);
			add();
		}
		lua_getfield(L, anchor, "connected_routes");
		if (lua_istable(L, -1)) {
			const int ids = lua_gettop(L);
			for (int j = 1, count = lua_objlen(L, ids); j <= count; ++j) {
				lua_rawgeti(L, ids, j);
				add();
			}
		}
		lua_pop(L, 3);
	}
	const std::string fingerprint =
			std::to_string(anchor_count) + ":" + std::to_string(hash);
	using fm_value::Value;
	std::vector<Value> records;
	lua_pushvalue(L, 7);
	lua_pushliteral(L, "native_anchor_routes");
	if (lua_pcall(L, 1, 1, 0) == 0 && lua_type(L, -1) == LUA_TSTRING) {
		std::size_t size = 0;
		const char *raw = lua_tolstring(L, -1, &size);
		Value saved;
		if (fm_value::decode(std::string_view(raw, size), saved) && saved.isArray() &&
				saved.children().size() == 2 &&
				saved.children()[0].asString() == identity &&
				saved.children()[1].isArray() &&
				saved.children()[1].children().size() <= 64)
			records = saved.children()[1].children();
	}
	lua_pop(L, 1);
	lua_pushnil(L);
	const int routes = lua_gettop(L);
	for (const auto &record : records) {
		const auto &fields = record.children();
		if (!record.isArray() || fields.size() != 3 || fields[0].asString() != key ||
				fields[1].asString() != fingerprint || !fields[2].isArray() ||
				fields[2].children().size() > limit)
			continue;
		std::set<std::string> ids;
		bool valid = true;
		for (const auto &id : fields[2].children()) {
			const auto &value = id.asString();
			if (!id.isString() || value.empty() || value.size() > 20 ||
					value.find_first_not_of("0123456789") != std::string::npos) {
				valid = false;
				break;
			}
			ids.insert(value);
		}
		if (!valid || !ids.count(start))
			continue;
		lua_newtable(L);
		for (const auto &id : ids) {
			lua_pushboolean(L, true);
			lua_setfield(L, -2, id.c_str());
		}
		lua_replace(L, routes);
		break;
	}
	if (lua_isnil(L, routes)) {
		lua_pushcfunction(L, l_native_earth_mob_route_graph_compute);
		lua_pushvalue(L, anchors);
		lua_pushlstring(L, start.data(), start.size());
		lua_pushinteger(L, limit);
		lua_call(L, 3, 1);
		lua_replace(L, routes);
		if (lua_istable(L, routes)) {
			std::vector<Value> ids;
			lua_pushnil(L);
			while (lua_next(L, routes)) {
				if (lua_type(L, -2) == LUA_TSTRING && lua_toboolean(L, -1))
					ids.push_back(Value::text(lua_tostring(L, -2)));
				lua_pop(L, 1);
			}
			records.erase(std::remove_if(records.begin(), records.end(),
								  [&](const Value &record) {
									  return record.isArray() &&
											 !record.children().empty() &&
											 record.children()[0].asString() == key;
								  }),
					records.end());
			records.push_back(Value::array({Value::text(key), Value::text(fingerprint),
					Value::array(std::move(ids))}));
			if (records.size() > 64)
				records.erase(records.begin(), records.end() - 64);
			std::string raw;
			if (fm_value::encode(Value::array({Value::text(identity),
										 Value::array(std::move(records))}),
						raw)) {
				lua_pushvalue(L, 8);
				lua_pushliteral(L, "native_anchor_routes");
				lua_pushlstring(L, raw.data(), raw.size());
				lua_pcall(L, 2, 1, 0);
				lua_pop(L, 1);
			}
		}
	}
	std::vector<std::string> expired;
	std::string oldest;
	double oldest_expiry = std::numeric_limits<double>::infinity();
	int count = 0;
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
			const std::string cache_key = lua_tostring(L, -2);
			lua_getfield(L, -1, "expires");
			const double expiry = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (expiry <= now)
				expired.push_back(cache_key);
			else {
				++count;
				if (expiry < oldest_expiry) {
					oldest_expiry = expiry;
					oldest = cache_key;
				}
			}
		}
		lua_pop(L, 1);
	}
	if (count >= 64 && !oldest.empty())
		expired.push_back(oldest);
	for (const auto &cache_key : expired) {
		lua_pushnil(L);
		lua_setfield(L, 1, cache_key.c_str());
	}
	lua_newtable(L);
	lua_pushvalue(L, routes);
	lua_setfield(L, -2, "routes");
	lua_pushvalue(L, anchors);
	lua_setfield(L, -2, "anchors");
	lua_pushnumber(L, now + 10);
	lua_setfield(L, -2, "expires");
	lua_setfield(L, 1, key.c_str());
	lua_pushvalue(L, routes);
	lua_pushvalue(L, anchors);
	return 2;
}
