// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_leases.h"

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_village_core.h"
#include "server/fm_village_execution.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <new>
#include <string>

namespace
{
constexpr char BOX_KEY[] = "fm_village.core.leases";
constexpr char META_KEY[] = "fm_village.core.leases.metatable";
constexpr std::int64_t MAX_TOKEN = (1LL << 53);

struct LeaseBox
{
	bool alive = true;
	fm_village_core::LeaseBook book;
	fm_village_core::ExecutionBook execution;
	LeaseBox() : execution(book) {}
};

int destroy_box(lua_State *L)
{
	auto *box = static_cast<LeaseBox *>(lua_touserdata(L, -1));
	if (box && box->alive) {
		box->alive = false;
		box->~LeaseBox();
	}
	return 0;
}

fm_village_core::LeaseBook &book(lua_State *L)
{
	lua_getfield(L, LUA_REGISTRYINDEX, BOX_KEY);
	if (auto *box = static_cast<LeaseBox *>(luaL_testudata(L, -1, META_KEY))) {
		lua_pop(L, 1);
		if (box->alive)
			return box->book;
	} else {
		lua_pop(L, 1);
	}
	auto *box = static_cast<LeaseBox *>(lua_newuserdata(L, sizeof(LeaseBox)));
	new (box) LeaseBox;
	if (luaL_newmetatable(L, META_KEY)) {
		lua_pushcfunction(L, destroy_box);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	lua_pushvalue(L, -1);
	lua_setfield(L, LUA_REGISTRYINDEX, BOX_KEY);
	lua_pop(L, 1);
	return box->book;
}

std::string text(lua_State *L, int index)
{
	size_t length = 0;
	const char *value = lua_tolstring(L, index, &length);
	return value ? std::string(value, length) : std::string();
}

std::optional<double> number(lua_State *L, int table, const char *field)
{
	lua_getfield(L, table, field);
	std::optional<double> result;
	if (lua_type(L, -1) == LUA_TNUMBER)
		result = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return result;
}

std::optional<std::int64_t> integer_at(
		lua_State *L, int index, std::int64_t maximum = 2147483647)
{
	if (lua_type(L, index) != LUA_TNUMBER)
		return std::nullopt;
	const double value = lua_tonumber(L, index);
	if (!std::isfinite(value) || value < 1 || value > maximum ||
			std::floor(value) != value)
		return std::nullopt;
	return static_cast<std::int64_t>(value);
}

bool optional_point(
		lua_State *L, int table, const char *field, std::optional<v3opos_t> *result)
{
	lua_getfield(L, table, field);
	if (lua_isnil(L, -1)) {
		*result = std::nullopt;
		lua_pop(L, 1);
		return true;
	}
	const int index = lua_gettop(L);
	if (!lua_istable(L, index)) {
		lua_pop(L, 1);
		return false;
	}
	*result = fm_village_core::read_position(L, index);
	lua_pop(L, 1);
	return *result != std::nullopt;
}

int failure(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}

std::optional<std::string> synchronize_claim_leases(
		lua_State *L, int village_index, int active_index, int now_index)
{
	if (lua_type(L, village_index) != LUA_TSTRING || !lua_istable(L, active_index) ||
			!lua_isnumber(L, now_index))
		return "invalid lease mirror arguments";
	const int base = lua_gettop(L);
	std::vector<fm_village_core::LeaseRecord> records;
	records.reserve(std::min<std::size_t>(512, lua_objlen(L, active_index)));
	lua_pushnil(L);
	while (lua_next(L, active_index) != 0) {
		if (records.size() >= 512) {
			lua_settop(L, base);
			return "lease mirror exceeds 512 jobs";
		}
		const auto job = integer_at(L, -2);
		if (!job || !lua_istable(L, -1)) {
			lua_settop(L, base);
			return "invalid lease mirror entry";
		}
		const int lease = lua_gettop(L);
		fm_village_core::LeaseRecord record;
		record.job_id = *job;
		lua_getfield(L, lease, "resident");
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_settop(L, base);
			return "lease owner must be a string";
		}
		record.resident = text(L, -1);
		lua_pop(L, 1);
		const auto token = number(L, lease, "token");
		const auto expiry = number(L, lease, "expires");
		if (!token || !expiry || *token < 1 || *token > MAX_TOKEN ||
				std::floor(*token) != *token || !std::isfinite(*expiry)) {
			lua_settop(L, base);
			return "invalid lease token or expiry";
		}
		record.token = static_cast<std::int64_t>(*token);
		record.expires = *expiry;
		if (!optional_point(L, lease, "target", &record.target) ||
				!optional_point(L, lease, "work_pos", &record.work_pos)) {
			lua_settop(L, base);
			return "invalid lease position";
		}
		records.push_back(std::move(record));
		lua_pop(L, 1);
	}
	const std::string village = text(L, village_index);
	const double now = lua_tonumber(L, now_index);
	lua_settop(L, base);
	if (!fm_village_core::registry(L).synchronize(village, records, now))
		return "lease mirror rejected";
	fm_village_core::execution_registry(L).prune_village(village, now);
	return std::nullopt;
}
} // namespace

namespace fm_village_core
{
LeaseBook &registry(lua_State *state)
{
	return book(state);
}

ExecutionBook &execution_registry(lua_State *state)
{
	// Both containers belong to the same userdatum. Ownership checks and work
	// sessions can therefore never come from separate Lua/runtime contexts.
	book(state);
	lua_getfield(state, LUA_REGISTRYINDEX, BOX_KEY);
	auto *box = static_cast<LeaseBox *>(luaL_testudata(state, -1, META_KEY));
	lua_pop(state, 1);
	assert(box && box->alive);
	return box->execution;
}
} // namespace fm_village_core

int ModApiFmMob::l_native_mob_sync_claim_leases(lua_State *L)
{
	const auto error = synchronize_claim_leases(L, 1, 2, 3);
	if (error)
		return failure(L, error->c_str());
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_acquire_lease(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	const auto job = integer_at(L, 4);
	if (!job)
		return failure(L, "invalid job ID");
	const double duration = luaL_checknumber(L, 5);
	std::optional<v3opos_t> target, work_pos;
	for (const auto input :
			{std::pair<int, std::optional<v3opos_t> *>(6, &target), {7, &work_pos}}) {
		if (!lua_isnoneornil(L, input.first)) {
			if (!lua_istable(L, input.first))
				return failure(L, "lease position must be a table or nil");
			const auto point = fm_village_core::read_position(L, input.first);
			if (!point)
				return failure(L, "invalid lease position");
			*input.second = point;
		}
	}
	const auto now = luaL_checknumber(L, 8);
	const auto sync_error = synchronize_claim_leases(L, 1, 2, 8);
	if (sync_error)
		return failure(L, sync_error->c_str());
	const auto record = fm_village_core::registry(L).acquire(
			text(L, 1), text(L, 3), *job, duration, target, work_pos, now);
	if (!record)
		return failure(
				L, "job or resident is already leased, or a lease limit was reached");
	lua_pushinteger(L, record->token);
	return 1;
}

int ModApiFmMob::l_native_mob_release_lease(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	const auto job = integer_at(L, 4);
	const auto token = integer_at(L, 5, MAX_TOKEN);
	if (!job || !token)
		return failure(L, "invalid lease identifiers");
	const double now = luaL_checknumber(L, 6);
	const auto sync_error = synchronize_claim_leases(L, 1, 2, 6);
	if (sync_error)
		return failure(L, sync_error->c_str());
	const bool released = fm_village_core::registry(L).release(
			text(L, 1), text(L, 3), *job, *token, now);
	if (released)
		fm_village_core::execution_registry(L).forget(
				text(L, 1), text(L, 3), *job, *token);
	lua_pushboolean(L, released);
	return 1;
}

int ModApiFmMob::l_native_mob_renew_lease(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	const auto job = integer_at(L, 4);
	const auto token = integer_at(L, 5, MAX_TOKEN);
	if (!job || !token)
		return failure(L, "invalid lease identifiers");
	const double duration = luaL_checknumber(L, 6);
	const auto now = luaL_checknumber(L, 7);
	const auto sync_error = synchronize_claim_leases(L, 1, 2, 7);
	if (sync_error)
		return failure(L, sync_error->c_str());
	if (!fm_village_core::registry(L).renew(
				text(L, 1), text(L, 3), *job, *token, duration, now))
		return failure(L, "lease not held or expired");
	lua_pushnumber(L, now + duration);
	return 1;
}
