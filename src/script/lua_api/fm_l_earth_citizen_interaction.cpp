// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
struct CitizenDestination
{
	std::string label;
	double distance;
	double dx;
	double dy;
	double dz;
};

bool readCoordinate(lua_State *L, int table, const char *name, double &value)
{
	lua_getfield(L, table, name);
	const bool valid = lua_type(L, -1) == LUA_TNUMBER;
	if (valid)
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid && std::isfinite(value);
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_interaction_candidates(lua_State *L)
{
	luaL_checkstack(L, 24, "Earth citizen interaction candidates stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	for (int index = 2; index <= 5; ++index)
		luaL_checktype(L, index, LUA_TFUNCTION);
	double ox, oy, oz;
	if (!readCoordinate(L, 1, "x", ox) || !readCoordinate(L, 1, "y", oy) ||
			!readCoordinate(L, 1, "z", oz)) {
		lua_newtable(L);
		return 1;
	}
	lua_newtable(L);
	const int result = lua_gettop(L);
	std::size_t candidate_count = 0;
	auto append = [&](int query, const char *fixed_label, bool workplace_only) {
		lua_pushvalue(L, query);
		lua_pushvalue(L, 1);
		lua_pushinteger(L, 128);
		lua_pushinteger(L, 24);
		lua_pushinteger(L, 4);
		lua_call(L, 4, 1);
		luaL_checktype(L, -1, LUA_TTABLE);
		const int entries = lua_gettop(L);
		const std::size_t entry_count = lua_objlen(L, entries);
		for (std::size_t i = 1; i <= entry_count; ++i) {
			lua_rawgeti(L, entries, static_cast<int>(i));
			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				break;
			}
			const int entry = lua_gettop(L);
			if (!lua_istable(L, entry)) {
				lua_settop(L, entries);
				continue;
			}
			lua_getfield(L, entry, "anchor");
			const int anchor = lua_gettop(L);
			if (!lua_istable(L, anchor)) {
				lua_settop(L, entries);
				continue;
			}
			std::string label = fixed_label ? fixed_label : "";
			if (workplace_only) {
				lua_getfield(L, anchor, "workplace_kind");
				const lua_Number workplace =
						lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
				lua_pop(L, 1);
				if (workplace == 2)
					label = "shop";
				else if (workplace == 7)
					label = "market";
				else if (workplace == 8)
					label = "station";
				else if (workplace == 9)
					label = "field";
				else {
					lua_settop(L, entries);
					continue;
				}
			}
			lua_pushvalue(L, 5);
			lua_pushvalue(L, anchor);
			lua_pushliteral(L, "");
			lua_call(L, 2, 1);
			const bool site_valid = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!site_valid) {
				lua_settop(L, entries);
				continue;
			}
			lua_getfield(L, anchor, "pos");
			const int position = lua_gettop(L);
			double x, y, z;
			if (!lua_istable(L, position) || !readCoordinate(L, position, "x", x) ||
					!readCoordinate(L, position, "y", y) ||
					!readCoordinate(L, position, "z", z) || std::abs(x - ox) > 24 ||
					std::abs(y - oy) > 24 || std::abs(z - oz) > 24) {
				lua_settop(L, entries);
				continue;
			}
			lua_createtable(L, 0, 2);
			lua_pushlstring(L, label.data(), label.size());
			lua_setfield(L, -2, "label");
			lua_pushvalue(L, position);
			lua_setfield(L, -2, "position");
			lua_rawseti(L, result, static_cast<int>(++candidate_count));
			lua_settop(L, entries);
		}
		lua_settop(L, result);
	};
	append(2, "park", false);
	append(3, "food place", false);
	append(4, nullptr, true);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_interaction_reply(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);  // origin
	luaL_checktype(L, 2, LUA_TTABLE);  // reachable site candidates
	luaL_checktype(L, 3, LUA_TSTRING); // player name
	luaL_checktype(L, 4, LUA_TSTRING); // citizen name
	luaL_checktype(L, 5, LUA_TTABLE);  // route actor
	const lua_Integer market_day = luaL_checkinteger(L, 6);
	const bool schedule_enabled = lua_toboolean(L, 7) != 0;
	double ox, oy, oz;
	if (!readCoordinate(L, 1, "x", ox) || !readCoordinate(L, 1, "y", oy) ||
			!readCoordinate(L, 1, "z", oz))
		return 0;

	std::vector<int> candidate_refs;
	std::vector<int> target_refs;
	std::vector<CitizenDestination> destinations;
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_istable(L, -1)) {
			const int candidate = lua_gettop(L);
			double x, y, z;
			lua_getfield(L, candidate, "position");
			const int position = lua_gettop(L);
			if (lua_istable(L, position) && readCoordinate(L, position, "x", x) &&
					readCoordinate(L, position, "y", y) &&
					readCoordinate(L, position, "z", z)) {
				const double dx = x - ox, dy = y - oy, dz = z - oz;
				if (std::abs(dx) <= 24 && std::abs(dy) <= 24 && std::abs(dz) <= 24) {
					lua_pushvalue(L, candidate);
					candidate_refs.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
					lua_pushvalue(L, position);
					target_refs.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}

	std::vector<bool> reachable(candidate_refs.size(), false);
	if (!target_refs.empty()) {
		bool batch_ok = false;
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_mob_has_ground_paths");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, 1);
			lua_createtable(L, static_cast<int>(target_refs.size()), 0);
			for (size_t i = 0; i < target_refs.size(); ++i) {
				lua_rawgeti(L, LUA_REGISTRYINDEX, target_refs[i]);
				lua_rawseti(L, -2, static_cast<int>(i + 1));
			}
			lua_pushinteger(L, 1);
			lua_pushinteger(L, 2);
			if (lua_pcall(L, 4, 1, 0) == 0 && lua_istable(L, -1) &&
					lua_objlen(L, -1) == reachable.size()) {
				batch_ok = true;
				for (size_t i = 0; i < reachable.size(); ++i) {
					lua_rawgeti(L, -1, static_cast<int>(i + 1));
					if (lua_type(L, -1) != LUA_TBOOLEAN)
						batch_ok = false;
					reachable[i] = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		if (!batch_ok) {
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_mob_has_ground_path");
			lua_remove(L, -2);
			if (lua_isfunction(L, -1)) {
				for (size_t i = 0; i < target_refs.size(); ++i) {
					lua_pushvalue(L, -1);
					lua_pushvalue(L, 1);
					lua_rawgeti(L, LUA_REGISTRYINDEX, target_refs[i]);
					lua_pushinteger(L, 1);
					lua_pushinteger(L, 2);
					if (lua_pcall(L, 4, 1, 0) == 0) {
						reachable[i] = lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
					} else {
						lua_pop(L, 1);
					}
				}
			}
			lua_pop(L, 1);
		}
	}

	for (size_t i = 0; i < candidate_refs.size(); ++i) {
		if (!reachable[i])
			continue;
		lua_rawgeti(L, LUA_REGISTRYINDEX, candidate_refs[i]);
		const int candidate = lua_gettop(L);
		lua_getfield(L, candidate, "label");
		const char *label = lua_tostring(L, -1);
		lua_getfield(L, candidate, "position");
		double x, y, z;
		if (label && readCoordinate(L, -1, "x", x) && readCoordinate(L, -1, "y", y) &&
				readCoordinate(L, -1, "z", z)) {
			const double dx = x - ox, dy = y - oy, dz = z - oz;
			destinations.push_back(
					{label, std::sqrt(dx * dx + dy * dy + dz * dz), dx, dy, dz});
		}
		lua_pop(L, 3);
	}
	for (int ref : candidate_refs)
		luaL_unref(L, LUA_REGISTRYINDEX, ref);
	for (int ref : target_refs)
		luaL_unref(L, LUA_REGISTRYINDEX, ref);
	std::sort(destinations.begin(), destinations.end(), [](const auto &a, const auto &b) {
		return a.distance != b.distance ? a.distance < b.distance : a.label < b.label;
	});

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "chat_send_player");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_pushvalue(L, 3);
	std::string reply;
	const char *citizen = lua_tostring(L, 4);
	std::string hours;
	if (schedule_enabled) {
		lua_getfield(L, 5, "workplace_kind");
		const bool has_route = lua_isnumber(L, -1);
		const lua_Integer workplace_kind = has_route ? lua_tointeger(L, -1) : 0;
		lua_pop(L, 1);
		lua_getfield(L, 5, "work_shift");
		const bool evening = lua_type(L, -1) == LUA_TSTRING &&
							 std::string(lua_tostring(L, -1)) == "evening";
		lua_pop(L, 1);
		if (!has_route) {
			hours = "I usually walk around during the day and stay near home overnight.";
		} else if (workplace_kind == 7) {
			static const char *weekdays[] = {"Monday", "Tuesday", "Wednesday", "Thursday",
					"Friday", "Saturday", "Sunday"};
			char buffer[160];
			std::snprintf(buffer, sizeof(buffer),
					"I usually work at the market on %s from 08:00 to 13:00, and stay near home overnight.",
					weekdays[std::clamp<lua_Integer>(market_day, 0, 6)]);
			hours = buffer;
		} else if (evening) {
			hours = "I usually work weekdays from 16:00 to 22:00, and stay near home overnight.";
		} else if (workplace_kind == 8) {
			hours = "I usually travel to the station weekdays from 08:00 to 16:00, then return home.";
		} else if (workplace_kind == 9) {
			hours = "I usually work in the field weekdays from 06:00 to 18:00, then return home.";
		} else {
			hours = "I usually work weekdays from 08:00 to 16:00, and stay near home overnight.";
		}
	}
	if (destinations.empty()) {
		reply = std::string(citizen) +
				": I don't know a nearby public place I can guide you to.";
	} else {
		const auto &destination = destinations.front();
		char buffer[256];
		std::snprintf(buffer, sizeof(buffer),
				"%s: The nearest reachable %s is about %.0f nodes away (X %+.0f, Z %+.0f).",
				citizen, destination.label.c_str(), destination.distance, destination.dx,
				destination.dz);
		reply = buffer;
	}
	if (!hours.empty())
		reply = hours + " " + reply;
	lua_pushlstring(L, reply.data(), reply.size());
	lua_call(L, 2, 0);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_interaction_register(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_citizen_interaction_dispatch, 1);
	lua_getglobal(L, "freeminer_earth_mobs");
	if (lua_istable(L, -1)) {
		lua_pushvalue(L, -2);
		lua_setfield(L, -2, "on_citizen_interact");
	}
	lua_pop(L, 1);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_earth_citizen_interaction_rightclick, 1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_on_native_mob_rightclick");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native mob right-click registration is unavailable");
	lua_pushvalue(L, -2);
	lua_call(L, 1, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_citizen_interaction_dispatch(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int self = 1;
	const int clicker = 2;
	if (!lua_istable(L, clicker) && !lua_isuserdata(L, clicker)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, clicker, "get_pos");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, clicker);
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int origin = lua_gettop(L);
	lua_getfield(L, clicker, "get_player_name");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, clicker);
	lua_call(L, 1, 1);
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int player_name = lua_gettop(L);
	const int context = lua_upvalueindex(1);

	lua_getfield(L, context, "market_trading");
	if (lua_istable(L, -1)) {
		const int trading = lua_gettop(L);
		lua_getfield(L, trading, "open");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, self);
			lua_pushvalue(L, clicker);
			lua_call(L, 2, 1);
			if (lua_toboolean(L, -1)) {
				lua_pushboolean(L, true);
				return 1;
			}
		}
	}

	lua_getfield(L, context, "route_actors");
	const int route_actors = lua_gettop(L);
	lua_getfield(L, self, "object");
	lua_gettable(L, route_actors);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_remove(L, route_actors);
	} else {
		lua_remove(L, route_actors);
	}
	const int route = lua_gettop(L);
	lua_getfield(L, context, "nearby_parks");
	const int nearby_parks = lua_gettop(L);
	lua_getfield(L, context, "nearby_food_venues");
	const int nearby_food = lua_gettop(L);
	lua_getfield(L, context, "nearby_anchors");
	const int nearby = lua_gettop(L);
	lua_getfield(L, context, "check_site");
	const int check_site = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_earth_citizen_interaction_candidates");
	lua_remove(L, -2);
	lua_pushvalue(L, origin);
	lua_pushvalue(L, nearby_parks);
	lua_pushvalue(L, nearby_food);
	lua_pushvalue(L, nearby);
	lua_pushvalue(L, check_site);
	lua_call(L, 5, 1);
	const int candidates = lua_gettop(L);
	lua_getfield(L, self, "display_name");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "Resident");
	}
	const int display_name = lua_gettop(L);
	lua_getfield(L, context, "bounded_integer_setting");
	lua_pushliteral(L, "fm_earth_mob_market_day");
	lua_pushinteger(L, 6);
	lua_pushinteger(L, 0);
	lua_pushinteger(L, 6);
	lua_call(L, 4, 1);
	const int market_day = lua_gettop(L);
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "settings");
	const int settings = lua_gettop(L);
	lua_getfield(L, settings, "get_bool");
	lua_pushvalue(L, settings);
	lua_pushliteral(L, "fm_earth_mob_schedule");
	lua_pushboolean(L, true);
	lua_call(L, 3, 1);
	const int schedule_enabled = lua_gettop(L);
	lua_getfield(L, core, "native_earth_citizen_interaction_reply");
	lua_pushvalue(L, origin);
	lua_pushvalue(L, candidates);
	lua_pushvalue(L, player_name);
	lua_pushvalue(L, display_name);
	lua_pushvalue(L, route);
	lua_pushvalue(L, market_day);
	lua_pushvalue(L, schedule_enabled);
	lua_call(L, 7, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_interaction_rightclick(lua_State *L)
{
	if (lua_type(L, 3) != LUA_TSTRING ||
			std::string_view(lua_tostring(L, 3)) != "freeminer:npc" ||
			!lua_istable(L, 4)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 4, "earth_citizen");
	const bool is_citizen = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!is_citizen) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushcclosure(L, l_native_earth_citizen_interaction_dispatch, 1);
	lua_pushvalue(L, 1);
	lua_getfield(L, 4, "display_name");
	lua_setfield(L, -2, "display_name");
	lua_getfield(L, 4, "earth_citizen");
	lua_setfield(L, -2, "earth_citizen");
	lua_getfield(L, 4, "earth_home_key");
	lua_setfield(L, -2, "earth_home_key");
	lua_pushvalue(L, 2);
	lua_call(L, 2, 1);
	return 1;
}
