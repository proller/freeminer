// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "porting.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

namespace
{
int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

bool pushCoreFunction(lua_State *L, const char *name)
{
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

bool readPosition(lua_State *L, int index, std::array<double, 3> &position)
{
	if (!lua_istable(L, index))
		return false;
	static constexpr const char *axes[] = {"x", "y", "z"};
	for (int axis = 0; axis < 3; ++axis) {
		lua_getfield(L, index, axes[axis]);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			position[axis] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

bool candidateValid(lua_State *L, int candidate)
{
	const int base = lua_gettop(L);
	lua_getfield(L, candidate, "kind");
	const bool is_bed =
			lua_type(L, -1) == LUA_TSTRING && std::string(lua_tostring(L, -1)) == "bed";
	const bool is_shelter = lua_type(L, -1) == LUA_TSTRING &&
							std::string(lua_tostring(L, -1)) == "shelter";
	lua_pop(L, 1);
	if (!is_bed && !is_shelter)
		return false;

	lua_getfield(L, candidate, "reservations");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	const int reservations = absoluteIndex(L, -1);
	lua_getfield(L, candidate, "key");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return false;
	}
	lua_gettable(L, reservations);
	if (lua_istable(L, -1)) {
		lua_getfield(L, candidate, "home_key");
		const bool has_home_key = lua_type(L, -1) == LUA_TSTRING;
		lua_getfield(L, -2, "home_key");
		const bool reservation_matches = has_home_key && lua_type(L, -1) == LUA_TSTRING &&
										 lua_equal(L, -1, -2) != 0;
		if (!reservation_matches) {
			lua_settop(L, base);
			return false;
		}
	}
	lua_settop(L, base);

	if (is_shelter) {
		if (!pushCoreFunction(L, "native_earth_citizen_rest_stand_valid"))
			return false;
		lua_getfield(L, candidate, "stand");
		lua_pushliteral(L, "shelter");
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_settop(L, base);
			return false;
		}
		const bool valid = lua_toboolean(L, -1) != 0;
		lua_settop(L, base);
		return valid;
	}

	if (!pushCoreFunction(L, "native_earth_citizen_rest_bed_candidates"))
		return false;
	lua_getfield(L, candidate, "bed_pos");
	if (lua_pcall(L, 1, 3, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	const int stands = base + 1;
	const int bed_positions = base + 2;
	const int param2 = base + 3;
	lua_getfield(L, candidate, "bed_param2");
	const bool same_param2 = lua_isnumber(L, -1) && lua_isnumber(L, param2) &&
							 lua_tointeger(L, -1) == lua_tointeger(L, param2);
	lua_pop(L, 1);
	lua_getfield(L, candidate, "bed_positions");
	const int expected_positions = absoluteIndex(L, -1);
	bool same_positions =
			lua_istable(L, bed_positions) && lua_istable(L, expected_positions) &&
			lua_objlen(L, bed_positions) == lua_objlen(L, expected_positions);
	if (same_positions) {
		const std::size_t count = lua_objlen(L, bed_positions);
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, bed_positions, static_cast<int>(i));
			std::array<double, 3> current{};
			const bool current_valid = readPosition(L, -1, current);
			lua_pop(L, 1);
			lua_rawgeti(L, expected_positions, static_cast<int>(i));
			std::array<double, 3> expected{};
			const bool expected_valid = readPosition(L, -1, expected);
			lua_pop(L, 1);
			if (!current_valid || !expected_valid || current != expected) {
				same_positions = false;
				break;
			}
		}
	}
	lua_pop(L, 1); // candidate bed_positions
	lua_getfield(L, candidate, "stand");
	std::array<double, 3> expected_stand{};
	const bool stand_valid = readPosition(L, -1, expected_stand);
	lua_pop(L, 1);
	bool stand_found = false;
	if (stand_valid && lua_istable(L, stands)) {
		for (std::size_t i = 1; i <= lua_objlen(L, stands); ++i) {
			lua_rawgeti(L, stands, static_cast<int>(i));
			std::array<double, 3> current{};
			const bool current_valid = readPosition(L, -1, current);
			lua_pop(L, 1);
			if (current_valid && current == expected_stand) {
				stand_found = true;
				break;
			}
		}
	}
	const bool valid = same_param2 && same_positions && stand_found;
	lua_settop(L, base);
	return valid;
}

void pruneReservationTable(lua_State *L, int reservations)
{
	const double now = static_cast<double>(porting::getTimeUs()) / 1000000.0;
	lua_pushnil(L);
	while (lua_next(L, reservations)) {
		lua_getfield(L, -1, "expires");
		const bool expired = lua_isnumber(L, -1) && lua_tonumber(L, -1) <= now;
		lua_pop(L, 1);
		if (expired) {
			lua_pushvalue(L, -2);
			lua_pushnil(L);
			lua_settable(L, reservations);
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
}

void cancelRequest(lua_State *L, int state)
{
	const int base = lua_gettop(L);
	lua_getfield(L, state, "request");
	if (lua_isnumber(L, -1) &&
			pushCoreFunction(L, "native_mob_cancel_ground_path_costs")) {
		lua_pushvalue(L, base + 1);
		if (lua_pcall(L, 1, 0, 0) != 0)
			lua_pop(L, 1);
	}
	lua_settop(L, base);
}

void clearState(lua_State *L, int route)
{
	lua_getfield(L, route, "indoor_rest_route_query");
	if (lua_istable(L, -1))
		cancelRequest(L, absoluteIndex(L, -1));
	lua_pop(L, 1);
	lua_pushnil(L);
	lua_setfield(L, route, "indoor_rest_route_query");
}

std::string makeSignature(const std::array<double, 3> &origin,
		const std::vector<std::array<double, 3>> &targets)
{
	std::ostringstream out;
	auto append = [&out](double value) {
		out << static_cast<long long>(std::floor(value + 0.5)) << ':';
	};
	for (double coordinate : origin)
		append(coordinate);
	for (const auto &target : targets) {
		for (double coordinate : target)
			append(coordinate);
	}
	return out.str();
}

void pushCandidates(
		lua_State *L, int state, const std::vector<int> &indices, int candidates)
{
	lua_createtable(L, static_cast<int>(indices.size()), 0);
	for (std::size_t i = 0; i < indices.size(); ++i) {
		lua_rawgeti(L, candidates, indices[i]);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_setfield(L, state, "candidates");
}

int returnPending(lua_State *L, int base)
{
	lua_settop(L, base);
	lua_pushnil(L);
	lua_pushboolean(L, true);
	return 2;
}

int returnNoCandidate(lua_State *L, int base)
{
	lua_settop(L, base);
	lua_pushnil(L);
	lua_pushboolean(L, false);
	return 2;
}

void commitCandidate(lua_State *L, int route, int candidate)
{
	lua_getfield(L, candidate, "kind");
	const bool is_bed =
			lua_type(L, -1) == LUA_TSTRING && std::string(lua_tostring(L, -1)) == "bed";
	lua_pop(L, 1);
	lua_createtable(L, 0, 5);
	const int cached = absoluteIndex(L, -1);
	for (const char *field : {"stand", "key"}) {
		lua_getfield(L, candidate, field);
		lua_setfield(L, cached, field);
	}
	if (is_bed) {
		for (const char *field : {"bed_positions", "bed_param2"}) {
			lua_getfield(L, candidate, field);
			lua_setfield(L, cached, field);
		}
		lua_pushboolean(L, false);
	} else {
		lua_newtable(L);
		lua_setfield(L, cached, "bed_positions");
		lua_pushinteger(L, 0);
		lua_setfield(L, cached, "bed_param2");
		lua_pushboolean(L, true);
	}
	lua_setfield(L, cached, "shelter");
	lua_setfield(L, route, "indoor_rest");

	lua_getfield(L, candidate, "reservations");
	const int reservations = absoluteIndex(L, -1);
	lua_getfield(L, candidate, "key");
	lua_pushvalue(L, -1);
	lua_createtable(L, 0, 2);
	lua_getfield(L, candidate, "home_key");
	lua_setfield(L, -2, "home_key");
	lua_pushnumber(L, static_cast<double>(porting::getTimeUs()) / 1000000.0 + 30.0);
	lua_setfield(L, -2, "expires");
	lua_settable(L, reservations);
	lua_pop(L, 2); // reservation table and key
}

int returnCandidate(lua_State *L, int base, int route, int state, int candidate_index)
{
	lua_getfield(L, state, "candidates");
	lua_rawgeti(L, -1, candidate_index);
	lua_remove(L, -2);
	const int candidate = absoluteIndex(L, -1);
	commitCandidate(L, route, candidate);
	clearState(L, route);
	lua_pushvalue(L, candidate);
	lua_replace(L, base + 1);
	lua_settop(L, base + 1);
	lua_pushboolean(L, false);
	return 2;
}

std::string positionKey(lua_State *L, int index, const char *prefix = "")
{
	std::array<double, 3> position{};
	if (!readPosition(L, index, position))
		return {};
	std::string key(prefix);
	for (int axis = 0; axis < 3; ++axis) {
		if (axis)
			key.push_back(':');
		key.append(
				std::to_string(static_cast<long long>(std::floor(position[axis] + 0.5))));
	}
	return key;
}

void setCandidateField(
		lua_State *L, int candidate, const char *field, int source, int index)
{
	lua_rawgeti(L, source, index);
	lua_setfield(L, candidate, field);
}

void appendBedCandidates(
		lua_State *L, int candidates, int beds, int route, int reservations)
{
	for (std::size_t i = 1; i <= lua_objlen(L, beds); ++i) {
		lua_rawgeti(L, beds, static_cast<int>(i));
		const int bed_pos = absoluteIndex(L, -1);
		const std::string key = positionKey(L, bed_pos);
		if (key.empty()) {
			lua_pop(L, 1);
			continue;
		}
		if (!pushCoreFunction(L, "native_earth_citizen_rest_bed_candidates")) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushvalue(L, bed_pos);
		if (lua_pcall(L, 1, 3, 0) != 0) {
			lua_pop(L, 1);
			lua_pop(L, 1);
			continue;
		}
		const int stands = absoluteIndex(L, -3);
		const int bed_positions = absoluteIndex(L, -2);
		const int param2 = absoluteIndex(L, -1);
		if (lua_istable(L, stands) && lua_istable(L, bed_positions) &&
				lua_isnumber(L, param2)) {
			for (std::size_t stand_index = 1; stand_index <= lua_objlen(L, stands);
					++stand_index) {
				lua_createtable(L, 0, 8);
				const int candidate = absoluteIndex(L, -1);
				lua_pushliteral(L, "bed");
				lua_setfield(L, candidate, "kind");
				setCandidateField(
						L, candidate, "stand", stands, static_cast<int>(stand_index));
				lua_pushlstring(L, key.data(), key.size());
				lua_setfield(L, candidate, "key");
				lua_pushvalue(L, bed_pos);
				lua_setfield(L, candidate, "bed_pos");
				lua_pushvalue(L, bed_positions);
				lua_setfield(L, candidate, "bed_positions");
				lua_pushvalue(L, param2);
				lua_setfield(L, candidate, "bed_param2");
				lua_getfield(L, route, "home_key");
				lua_setfield(L, candidate, "home_key");
				lua_pushvalue(L, reservations);
				lua_setfield(L, candidate, "reservations");
				lua_rawseti(
						L, candidates, static_cast<int>(lua_objlen(L, candidates) + 1));
			}
		}
		lua_pop(L, 4); // bed position and three bed-candidate results
	}
}

void appendShelterCandidates(
		lua_State *L, int candidates, int floors, int route, int reservations)
{
	for (std::size_t i = 1; i <= lua_objlen(L, floors); ++i) {
		lua_rawgeti(L, floors, static_cast<int>(i));
		std::array<double, 3> floor{};
		if (!readPosition(L, -1, floor)) {
			lua_pop(L, 1);
			continue;
		}
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, floor[0]);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, floor[1] + 1.0);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, floor[2]);
		lua_setfield(L, -2, "z");
		const int stand = absoluteIndex(L, -1);
		const std::string key = positionKey(L, stand, "shelter:");
		lua_createtable(L, 0, 5);
		const int candidate = absoluteIndex(L, -1);
		lua_pushliteral(L, "shelter");
		lua_setfield(L, candidate, "kind");
		lua_pushvalue(L, stand);
		lua_setfield(L, candidate, "stand");
		lua_pushlstring(L, key.data(), key.size());
		lua_setfield(L, candidate, "key");
		lua_getfield(L, route, "home_key");
		lua_setfield(L, candidate, "home_key");
		lua_pushvalue(L, reservations);
		lua_setfield(L, candidate, "reservations");
		lua_rawseti(L, candidates, static_cast<int>(lua_objlen(L, candidates) + 1));
		lua_pop(L, 2); // temporary stand and floor position
	}
}

void writeReservation(lua_State *L, int reservations, int candidate)
{
	lua_getfield(L, candidate, "key");
	lua_pushvalue(L, -1);
	lua_createtable(L, 0, 2);
	lua_getfield(L, candidate, "home_key");
	lua_setfield(L, -2, "home_key");
	lua_pushnumber(L, static_cast<double>(porting::getTimeUs()) / 1000000.0 + 30.0);
	lua_setfield(L, -2, "expires");
	lua_settable(L, reservations);
	lua_pop(L, 1);
}

void setRetry(lua_State *L, int route, double delay)
{
	lua_pushnumber(L, static_cast<double>(porting::getTimeUs()) / 1000000.0 + delay);
	lua_setfield(L, route, "indoor_rest_retry");
}

void setQueryMetadata(lua_State *L, int route, int origin, bool allow_shelter)
{
	lua_getfield(L, route, "indoor_rest_route_query");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	const int query = absoluteIndex(L, -1);
	const std::string origin_key = positionKey(L, origin);
	lua_pushlstring(L, origin_key.data(), origin_key.size());
	lua_setfield(L, query, "origin_key");
	lua_getfield(L, route, "home_key");
	lua_setfield(L, query, "home_key");
	lua_pushboolean(L, allow_shelter);
	lua_setfield(L, query, "allow_roofed_room");
	lua_pop(L, 1);
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_rest_reachable_candidate(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	const int base = lua_gettop(L);
	const int route = absoluteIndex(L, 1);
	const int origin_index = absoluteIndex(L, 2);
	const int candidates_index = absoluteIndex(L, 3);
	std::array<double, 3> origin{};
	if (!readPosition(L, origin_index, origin)) {
		clearState(L, route);
		return returnNoCandidate(L, base);
	}

	std::vector<int> candidate_indices;
	std::vector<std::array<double, 3>> targets;
	const std::size_t count = lua_objlen(L, candidates_index);
	candidate_indices.reserve(count);
	targets.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, candidates_index, static_cast<int>(i));
		const int candidate = absoluteIndex(L, -1);
		if (lua_istable(L, candidate) && candidateValid(L, candidate)) {
			lua_getfield(L, candidate, "stand");
			std::array<double, 3> target{};
			if (readPosition(L, -1, target)) {
				candidate_indices.push_back(static_cast<int>(i));
				targets.push_back(target);
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (targets.empty()) {
		clearState(L, route);
		return returnNoCandidate(L, base);
	}

	const std::string signature = makeSignature(origin, targets);
	lua_getfield(L, route, "indoor_rest_route_query");
	int state = lua_istable(L, -1) ? absoluteIndex(L, -1) : 0;
	bool same_query = false;
	if (state) {
		lua_getfield(L, state, "signature");
		same_query = lua_type(L, -1) == LUA_TSTRING &&
					 std::string(lua_tostring(L, -1)) == signature;
		lua_pop(L, 1);
	}
	if (!same_query) {
		if (state)
			cancelRequest(L, state);
		lua_pop(L, 1);
		lua_createtable(L, 0, 5);
		state = absoluteIndex(L, -1);
		lua_pushlstring(L, signature.data(), signature.size());
		lua_setfield(L, state, "signature");
		lua_pushinteger(L, 1);
		lua_setfield(L, state, "cursor");
		pushCandidates(L, state, candidate_indices, candidates_index);
		lua_pushvalue(L, state);
		lua_setfield(L, route, "indoor_rest_route_query");
	} else {
		pushCandidates(L, state, candidate_indices, candidates_index);
	}

	lua_getfield(L, state, "cursor");
	const lua_Integer cursor_value = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 1;
	lua_pop(L, 1);
	const std::size_t cursor =
			cursor_value > 0 ? static_cast<std::size_t>(cursor_value) : 1;
	if (cursor > targets.size()) {
		clearState(L, route);
		return returnNoCandidate(L, base);
	}
	const std::size_t last = std::min(cursor + 15, targets.size());

	lua_getfield(L, state, "request");
	const bool has_request = lua_isnumber(L, -1);
	const lua_Number request = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (has_request) {
		if (!pushCoreFunction(L, "native_mob_ground_path_costs")) {
			clearState(L, route);
			return returnPending(L, base);
		}
		lua_pushnumber(L, request);
		if (lua_pcall(L, 1, 2, 0) != 0) {
			lua_pop(L, 1);
			clearState(L, route);
			return returnPending(L, base);
		}
		if (lua_istable(L, -2)) {
			lua_pushvalue(L, -2);
			lua_setfield(L, state, "costs");
			lua_pushnil(L);
			lua_setfield(L, state, "request");
			lua_pop(L, 2);
		} else {
			const bool pending = lua_type(L, -1) == LUA_TSTRING &&
								 std::string(lua_tostring(L, -1)) == "pending";
			lua_pop(L, 2);
			if (pending)
				return returnPending(L, base);
			lua_pushnil(L);
			lua_setfield(L, state, "request");
			return returnPending(L, base);
		}
	}

	lua_getfield(L, state, "costs");
	if (lua_istable(L, -1)) {
		const int costs = absoluteIndex(L, -1);
		int selected = 0;
		for (std::size_t i = cursor; i <= last; ++i) {
			lua_rawgeti(L, costs, static_cast<int>(i - cursor + 1));
			const bool reachable =
					lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) >= 0;
			lua_pop(L, 1);
			if (!reachable)
				continue;
			lua_getfield(L, state, "candidates");
			lua_rawgeti(L, -1, static_cast<int>(i));
			lua_remove(L, -2);
			const int candidate = absoluteIndex(L, -1);
			const bool valid = candidateValid(L, candidate);
			lua_pop(L, 1);
			if (valid) {
				selected = static_cast<int>(i);
				break;
			}
		}
		lua_pop(L, 1);
		if (selected) {
			lua_pushnil(L);
			lua_setfield(L, state, "costs");
			return returnCandidate(L, base, route, state, selected);
		}
		lua_pushnil(L);
		lua_setfield(L, state, "costs");
		if (last == targets.size()) {
			clearState(L, route);
			return returnNoCandidate(L, base);
		}
		lua_pushinteger(L, static_cast<lua_Integer>(last + 1));
		lua_setfield(L, state, "cursor");
	} else {
		lua_pop(L, 1);
	}

	lua_getfield(L, state, "cursor");
	const std::size_t next = static_cast<std::size_t>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	const std::size_t batch_last = std::min(next + 15, targets.size());
	lua_createtable(L, static_cast<int>(batch_last - next + 1), 0);
	const int batch = absoluteIndex(L, -1);
	static constexpr const char *axes[] = {"x", "y", "z"};
	for (std::size_t i = next; i <= batch_last; ++i) {
		lua_createtable(L, 0, 3);
		for (int axis = 0; axis < 3; ++axis) {
			lua_pushnumber(L, targets[i - 1][axis]);
			lua_setfield(L, -2, axes[axis]);
		}
		lua_rawseti(L, batch, static_cast<int>(i - next + 1));
	}
	if (!pushCoreFunction(L, "native_mob_ground_path_costs")) {
		clearState(L, route);
		return returnPending(L, base);
	}
	lua_pushvalue(L, origin_index);
	lua_pushvalue(L, batch);
	lua_pushinteger(L, 1);
	lua_pushinteger(L, 2);
	if (lua_pcall(L, 4, 2, 0) != 0) {
		lua_pop(L, 1);
		clearState(L, route);
		return returnPending(L, base);
	}
	if (lua_isnumber(L, -2)) {
		lua_pushvalue(L, -2);
		lua_setfield(L, state, "request");
	}
	return returnPending(L, base);
}

int ModApiFmMob::l_native_earth_citizen_rest_find(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	luaL_checktype(L, 6, LUA_TTABLE);
	const int base = lua_gettop(L);
	const int route = absoluteIndex(L, 1);
	const int origin = absoluteIndex(L, 2);
	const int allow_shelter = lua_toboolean(L, 3) != 0;
	const int bed_names = absoluteIndex(L, 4);
	const int floor_names = absoluteIndex(L, 5);
	const int reservations = absoluteIndex(L, 6);
	pruneReservationTable(L, reservations);
	const double now = static_cast<double>(porting::getTimeUs()) / 1000000.0;

	// Revalidate and refresh a cached rest spot before doing a terrain search.
	lua_getfield(L, route, "indoor_rest");
	if (lua_istable(L, -1)) {
		const int cached = absoluteIndex(L, -1);
		lua_createtable(L, 0, 8);
		const int candidate = absoluteIndex(L, -1);
		lua_getfield(L, cached, "shelter");
		const bool shelter = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_pushstring(L, shelter ? "shelter" : "bed");
		lua_setfield(L, candidate, "kind");
		for (const char *field : {"stand", "key"}) {
			lua_getfield(L, cached, field);
			lua_setfield(L, candidate, field);
		}
		lua_getfield(L, route, "home_key");
		lua_setfield(L, candidate, "home_key");
		lua_pushvalue(L, reservations);
		lua_setfield(L, candidate, "reservations");
		if (!shelter) {
			lua_getfield(L, cached, "bed_positions");
			lua_pushvalue(L, -1);
			lua_setfield(L, candidate, "bed_positions");
			lua_rawgeti(L, -1, 1);
			lua_setfield(L, candidate, "bed_pos");
			lua_pop(L, 1);
			lua_getfield(L, cached, "bed_param2");
			lua_setfield(L, candidate, "bed_param2");
		}
		if (candidateValid(L, candidate)) {
			writeReservation(L, reservations, candidate);
			lua_getfield(L, cached, "stand");
			lua_replace(L, base + 1);
			lua_settop(L, base + 1);
			return 1;
		}
		lua_pushnil(L);
		lua_setfield(L, route, "indoor_rest");
	}
	lua_settop(L, base);

	if (!lua_istable(L, origin)) {
		lua_pushnil(L);
		return 1;
	}
	const std::string origin_key = positionKey(L, origin);
	lua_getfield(L, route, "indoor_rest_route_query");
	int candidates = 0;
	if (lua_istable(L, -1)) {
		const int query = absoluteIndex(L, -1);
		lua_getfield(L, query, "origin_key");
		const bool same_origin = lua_type(L, -1) == LUA_TSTRING &&
								 std::string(lua_tostring(L, -1)) == origin_key;
		lua_pop(L, 1);
		lua_getfield(L, query, "home_key");
		lua_getfield(L, route, "home_key");
		const bool same_home = lua_equal(L, -1, -2) != 0;
		lua_pop(L, 2);
		lua_getfield(L, query, "allow_roofed_room");
		const bool same_shelter =
				lua_isboolean(L, -1) && (lua_toboolean(L, -1) != 0) == allow_shelter;
		lua_pop(L, 1);
		lua_getfield(L, query, "candidates");
		if (same_origin && same_home && same_shelter && lua_istable(L, -1)) {
			candidates = absoluteIndex(L, -1);
		} else {
			lua_pop(L, 1);
			lua_createtable(L, 0, 0);
			const int empty = absoluteIndex(L, -1);
			lua_pushcfunction(L, l_native_earth_citizen_rest_reachable_candidate);
			lua_pushvalue(L, route);
			lua_pushvalue(L, origin);
			lua_pushvalue(L, empty);
			if (lua_pcall(L, 3, 2, 0) != 0)
				lua_pop(L, 1);
			else
				lua_pop(L, 2);
			lua_settop(L, base);
		}
	} else {
		lua_pop(L, 1);
	}

	if (!candidates) {
		lua_pushcfunction(L, l_native_earth_citizen_rest_search);
		lua_getfield(L, route, "home");
		lua_pushvalue(L, bed_names);
		lua_pushvalue(L, floor_names);
		lua_pushboolean(L, allow_shelter);
		if (lua_pcall(L, 4, 2, 0) != 0) {
			lua_pop(L, 1);
			setRetry(L, route, 30.0);
			return returnNoCandidate(L, base);
		}
		const int beds = base + 1;
		const int floors = base + 2;
		lua_createtable(L, 160, 0);
		candidates = absoluteIndex(L, -1);
		appendBedCandidates(L, candidates, beds, route, reservations);
		if (allow_shelter)
			appendShelterCandidates(L, candidates, floors, route, reservations);
	}

	const int call_base = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_citizen_rest_reachable_candidate);
	lua_pushvalue(L, route);
	lua_pushvalue(L, origin);
	lua_pushvalue(L, candidates);
	if (lua_pcall(L, 3, 2, 0) != 0) {
		lua_pop(L, 1);
		setRetry(L, route, 0.5);
		return returnNoCandidate(L, base);
	}
	if (lua_istable(L, call_base + 1)) {
		const int selected = call_base + 1;
		lua_getfield(L, selected, "stand");
		lua_replace(L, base + 1);
		lua_settop(L, base + 1);
		return 1;
	}
	const bool pending = lua_toboolean(L, call_base + 2) != 0;
	if (pending)
		setQueryMetadata(L, route, origin, allow_shelter);
	setRetry(L, route, pending ? 0.5 : 30.0);
	return returnNoCandidate(L, base);
}

namespace
{
bool registeredNodeHasGroup(lua_State *L, int definition, const char *group)
{
	lua_getfield(L, definition, "groups");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, group);
	const bool result = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0.0;
	lua_pop(L, 2);
	return result;
}

bool stableRestFloorDefinition(lua_State *L, int definition)
{
	lua_getfield(L, definition, "walkable");
	const bool walkable = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, definition, "liquidtype");
	const bool non_liquid =
			lua_isnil(L, -1) || (lua_type(L, -1) == LUA_TSTRING &&
										std::string(lua_tostring(L, -1)) == "none");
	lua_pop(L, 1);
	lua_getfield(L, definition, "damage_per_second");
	const bool safe_damage = !lua_isnumber(L, -1) || lua_tonumber(L, -1) <= 0.0;
	lua_pop(L, 1);
	return walkable && non_liquid && safe_damage &&
		   !registeredNodeHasGroup(L, definition, "falling_node");
}

void initializeRestNames(lua_State *L, int context)
{
	lua_getfield(L, context, "ready");
	const bool ready = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (ready)
		return;
	std::vector<std::string> beds;
	std::vector<std::string> floors;
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_nodes");
	lua_remove(L, -2);
	if (lua_istable(L, -1)) {
		const int registered = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, registered) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
				size_t length = 0;
				const char *name = lua_tolstring(L, -2, &length);
				const std::string node_name(name, length);
				const int definition = lua_gettop(L);
				if (registeredNodeHasGroup(L, definition, "bed"))
					beds.push_back(node_name);
				if (stableRestFloorDefinition(L, definition))
					floors.push_back(node_name);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	std::sort(beds.begin(), beds.end());
	std::sort(floors.begin(), floors.end());
	if (beds.size() > 64)
		beds.resize(64);

	static constexpr const char *preferred[] = {"default:stone", "default:cobble",
			"default:stonebrick", "default:dirt", "default:dirt_with_grass",
			"default:wood", "default:pine_wood", "default:acacia_wood", "default:brick"};
	std::vector<std::string> ordered_floors;
	for (const char *name : preferred) {
		const auto found = std::find(floors.begin(), floors.end(), name);
		if (found != floors.end())
			ordered_floors.emplace_back(*found);
	}
	for (const std::string &name : floors) {
		if (ordered_floors.size() >= 64)
			break;
		if (std::find(ordered_floors.begin(), ordered_floors.end(), name) ==
				ordered_floors.end())
			ordered_floors.push_back(name);
	}

	lua_createtable(L, static_cast<int>(beds.size()), 0);
	for (std::size_t i = 0; i < beds.size(); ++i) {
		lua_pushlstring(L, beds[i].data(), beds[i].size());
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_setfield(L, context, "bed_names");
	lua_createtable(L, static_cast<int>(ordered_floors.size()), 0);
	for (std::size_t i = 0; i < ordered_floors.size(); ++i) {
		lua_pushlstring(L, ordered_floors[i].data(), ordered_floors[i].size());
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_setfield(L, context, "floor_names");
	lua_pushboolean(L, true);
	lua_setfield(L, context, "ready");
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_rest_context(lua_State *L)
{
	lua_newtable(L);
	const int context = lua_gettop(L);
	lua_newtable(L);
	lua_setfield(L, context, "reservations");
	lua_pushvalue(L, context);
	lua_pushcclosure(L, l_native_earth_citizen_rest_find_context, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_citizen_rest_find_context(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int context = lua_upvalueindex(1);
	initializeRestNames(L, context);
	lua_pushcfunction(L, l_native_earth_citizen_rest_find);
	for (int index : {1, 2, 3})
		lua_pushvalue(L, index);
	lua_getfield(L, context, "bed_names");
	lua_getfield(L, context, "floor_names");
	lua_getfield(L, context, "reservations");
	lua_call(L, 6, 1);
	return 1;
}
