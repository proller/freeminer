// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_core.h"

#include "lua_api/fm_l_mob.h"

#include <array>
#include <cmath>

namespace
{
std::optional<double> number(lua_State *L, int table, const char *field)
{
	lua_getfield(L, table, field);
	std::optional<double> value;
	if (lua_type(L, -1) == LUA_TNUMBER)
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return value;
}

std::optional<std::string> text(lua_State *L, int table, const char *field)
{
	lua_getfield(L, table, field);
	std::optional<std::string> value;
	if (lua_type(L, -1) == LUA_TSTRING)
		value = lua_tostring(L, -1);
	lua_pop(L, 1);
	return value;
}

std::optional<v3opos_t> table_point(lua_State *L, int table)
{
	if (!lua_istable(L, table))
		return std::nullopt;
	v3opos_t result;
	const std::array<const char *, 3> fields{{"x", "y", "z"}};
	const int absolute = table < 0 ? lua_gettop(L) : table;
	for (std::size_t i = 0; i < fields.size(); ++i) {
		lua_getfield(L, absolute, fields[i]);
		if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1))) {
			lua_pop(L, 1);
			return std::nullopt;
		}
		result[i] = static_cast<opos_t>(lua_tonumber(L, -1));
		if (!std::isfinite(result[i])) {
			lua_pop(L, 1);
			return std::nullopt;
		}
		lua_pop(L, 1);
	}
	return result;
}

std::optional<v3opos_t> point(lua_State *L, int table, const char *field)
{
	lua_getfield(L, table, field);
	auto result = table_point(L, -1);
	lua_pop(L, 1);
	return result;
}

bool boolean(lua_State *L, int table, const char *field)
{
	lua_getfield(L, table, field);
	const bool result = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return result;
}

int invalid(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}
} // namespace

namespace fm_village_core
{
std::optional<v3opos_t> read_position(lua_State *L, int table)
{
	return table_point(L, table);
}

std::optional<std::vector<ClaimCandidate>> read_claims(lua_State *L, int table,
		int inherited, int resident, int origin, const char **error)
{
	const std::size_t count = lua_objlen(L, table);
	if (count > 512) {
		*error = "claim batch exceeds 512 jobs";
		return std::nullopt;
	}
	const auto origin_point = origin ? table_point(L, origin) : std::nullopt;
	if (origin && !origin_point) {
		*error = "invalid claim origin";
		return std::nullopt;
	}
	const auto role = text(L, resident, "role");
	std::vector<ClaimCandidate> result;
	result.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, table, i);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			*error = "invalid claim candidate";
			return std::nullopt;
		}
		const int candidate_table = lua_gettop(L);
		lua_getfield(L, candidate_table, "job");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			*error = "invalid claim job";
			return std::nullopt;
		}
		const int job = lua_gettop(L);
		ClaimCandidate candidate;
		candidate.source_index = i - 1;
		const auto id = number(L, job, "id");
		const auto priority = number(L, job, "priority");
		if (!id || !priority || !std::isfinite(*id) || !std::isfinite(*priority) ||
				*id < 1 || *id > 2147483647 || std::floor(*id) != *id) {
			lua_pop(L, 2);
			*error = "invalid job ID or priority";
			return std::nullopt;
		}
		candidate.id = *id;
		candidate.priority = candidate.base_priority = *priority;
		candidate.available = boolean(L, candidate_table, "available");
		const auto kind = text(L, job, "kind");
		candidate.delivery = kind && *kind == "deliver";
		candidate.job_category =
				claim_category(kind ? std::string_view(*kind) : std::string_view{});
		candidate.tree_priority = claim_tree_priority(
				role.value_or(""), kind ? std::string_view(*kind) : std::string_view{});
		candidate.preferred_role = text(L, job, "role") == role;
		lua_getfield(L, job, "id");
		lua_gettable(L, inherited);
		if (lua_toboolean(L, -1)) {
			if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1))) {
				lua_pop(L, 3);
				*error = "invalid inherited job priority";
				return std::nullopt;
			}
			candidate.priority = lua_tonumber(L, -1);
		}
		lua_pop(L, 1);
		candidate.distance = number(L, candidate_table, "distance");
		candidate.dig_time = number(L, candidate_table, "gather_dig_time");
		const auto route_index = number(L, candidate_table, "route_index");
		if (route_index && (*route_index < 1 || *route_index > 4 ||
								   std::floor(*route_index) != *route_index)) {
			lua_pop(L, 2);
			*error = "invalid route candidate index";
			return std::nullopt;
		}
		if (route_index)
			candidate.route_index = static_cast<std::size_t>(*route_index);
		candidate.target = point(L, job, "target");
		if (candidate.available && origin && !candidate.target) {
			lua_pop(L, 2);
			*error = "available claim has no valid target";
			return std::nullopt;
		}
		if (candidate.available && origin && candidate.target) {
			const double dx = (*candidate.target)[0] - origin_point->X;
			const double dy = (*candidate.target)[1] - origin_point->Y;
			const double dz = (*candidate.target)[2] - origin_point->Z;
			candidate.distance = dx * dx + dy * dy + dz * dz;
		}
		lua_pop(L, 2);
		result.push_back(std::move(candidate));
	}
	return result;
}

RouteCosts read_route_costs(lua_State *L, int table)
{
	RouteCosts routes;
	if (lua_isnoneornil(L, table))
		return routes;
	for (std::size_t index = 1; index <= 4; ++index) {
		lua_rawgeti(L, table, index);
		if (lua_type(L, -1) == LUA_TNUMBER)
			routes[index] = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	return routes;
}

} // namespace fm_village_core

int ModApiFmMob::l_native_mob_plan_claim(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	if (!lua_isnoneornil(L, 4) && !lua_istable(L, 4))
		return invalid(L, "claim origin must be a position or nil");
	const char *error = nullptr;
	auto parsed = fm_village_core::read_claims(
			L, 1, 3, 2, lua_isnoneornil(L, 4) ? 0 : 4, &error);
	if (!parsed)
		return invalid(L, error);
	auto planned =
			fm_village_core::plan_claims(std::move(*parsed), lua_toboolean(L, 5) != 0, 4);
	if (!planned)
		return invalid(L, "invalid claim planning fields");

	lua_createtable(L, static_cast<int>(planned->size()), 2);
	const int result = lua_gettop(L);
	lua_createtable(L, static_cast<int>(planned->size()), 0);
	const int entries = lua_gettop(L);
	lua_createtable(L, 4, 0);
	const int targets = lua_gettop(L);
	std::size_t probe_count = 0;
	for (const auto &candidate : *planned) {
		lua_rawgeti(L, 1, candidate.source_index + 1);
		lua_rawseti(L, entries, candidate.source_index + 1);
		lua_rawgeti(L, entries, candidate.source_index + 1);
		if (candidate.distance)
			lua_pushnumber(L, *candidate.distance);
		else
			lua_pushnil(L);
		lua_setfield(L, -2, "distance");
		if (candidate.dig_time)
			lua_pushnumber(L, *candidate.dig_time);
		else
			lua_pushnil(L);
		lua_setfield(L, -2, "gather_dig_time");
		if (candidate.route_index) {
			lua_pushinteger(L, *candidate.route_index);
			lua_setfield(L, -2, "route_index");
			lua_rawgeti(L, entries, candidate.source_index + 1);
			lua_getfield(L, -1, "job");
			lua_getfield(L, -1, "target");
			lua_rawseti(L, targets, ++probe_count);
			lua_pop(L, 2);
		} else {
			lua_pushnil(L);
			lua_setfield(L, -2, "route_index");
		}
		lua_pop(L, 1);
	}
	lua_setfield(L, result, "route_targets");
	lua_setfield(L, result, "candidates");
	return 1;
}

int ModApiFmMob::l_native_mob_rank_claim(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (!lua_isnoneornil(L, 2) && !lua_istable(L, 2))
		return invalid(L, "claim route results must be a table or nil");
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	const char *error = nullptr;
	auto parsed = fm_village_core::read_claims(L, 1, 3, 4, 0, &error);
	if (!parsed)
		return invalid(L, error);
	const lua_Integer category = luaL_optinteger(L, 6, -1);
	if (category < -1 || category >= 7)
		return luaL_argerror(L, 6, "invalid neural job category");
	const auto selected = fm_village_core::select_claim(*parsed,
			fm_village_core::read_route_costs(L, 2), lua_toboolean(L, 5) != 0,
			static_cast<int>(category));
	if (!selected)
		lua_pushnil(L);
	else
		lua_pushinteger(L, *selected);
	return 1;
}
