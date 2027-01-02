// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_village_leases.h"
#include "server/fm_village_execution.h"

#include <cmath>
#include <optional>
#include <string>

namespace
{
std::string text(lua_State *L, int index)
{
	size_t length = 0;
	const char *value = lua_tolstring(L, index, &length);
	return value && length <= 64 ? std::string(value, length) : std::string();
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

int push(lua_State *L, const fm_village_core::ExecutionDecision &decision)
{
	lua_pushstring(L, fm_village_core::ExecutionBook::command_name(decision.command));
	lua_pushinteger(L, decision.receipt);
	lua_pushnumber(L, decision.deadline);
	return 3;
}
}

int ModApiFmMob::l_native_mob_execution_step(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	const auto job = integer_at(L, 3);
	const auto token = integer_at(L, 4, 1LL << 53);
	if (!job || !token)
		return push(L, {});
	luaL_checktype(L, 6, LUA_TSTRING);
	const std::string status = text(L, 6);
	const double now = luaL_checknumber(L, 5);
	return push(L, fm_village_core::execution_registry(L).step(text(L, 1), text(L, 2),
						   *job, *token, now, status == "arrived", status == "moving"));
}

int ModApiFmMob::l_native_mob_execution_retarget(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	const auto job = integer_at(L, 3);
	const auto token = integer_at(L, 4, 1LL << 53);
	if (!job || !token) {
		lua_pushboolean(L, false);
		return 1;
	}
	const double now = luaL_checknumber(L, 5);
	lua_pushboolean(L, fm_village_core::execution_registry(L).retarget(
							   text(L, 1), text(L, 2), *job, *token, now));
	return 1;
}

int ModApiFmMob::l_native_mob_execution_finish(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	const auto job = integer_at(L, 3);
	const auto token = integer_at(L, 4, 1LL << 53);
	const auto receipt = integer_at(L, 5, 1LL << 53);
	if (!job || !token || !receipt)
		return push(L, {});
	luaL_checktype(L, 6, LUA_TSTRING);
	const std::string result = text(L, 6);
	const auto outcome = result == "wait"	? fm_village_core::HandlerResult::Wait
						 : result == "done" ? fm_village_core::HandlerResult::Done
											: fm_village_core::HandlerResult::Fail;
	const double now = luaL_checknumber(L, 7);
	return push(L, fm_village_core::execution_registry(L).finish(
						   text(L, 1), text(L, 2), *job, *token, *receipt, outcome, now));
}

int ModApiFmMob::l_native_mob_execution_forget(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	const auto job = integer_at(L, 3);
	const auto token = integer_at(L, 4, 1LL << 53);
	lua_pushboolean(L, job && token &&
							   fm_village_core::execution_registry(L).forget(
									   text(L, 1), text(L, 2), *job, *token));
	return 1;
}
