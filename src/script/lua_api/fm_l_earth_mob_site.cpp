// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_validation.h"
#include "server/fm_mob_limits.h"
#include "serverenvironment.h"

#include <array>
#include <cmath>
#include <string>
#include <string_view>

namespace
{
bool readPosition(lua_State *L, int index, std::array<double, 3> &position)
{
	if (!lua_istable(L, index))
		return false;
	static constexpr const char *axes[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, index, axes[i]);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			position[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

std::array<double, 6> collisionBox(lua_State *L, const char *species)
{
	std::array<double, 6> result{-0.3, -0.5, -0.3, 0.3, 0.5, 0.3};
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_native_mobs");
	lua_getfield(L, -1, species);
	lua_getfield(L, -1, "initial_properties");
	lua_getfield(L, -1, "collisionbox");
	bool valid = lua_istable(L, -1) && lua_objlen(L, -1) == result.size();
	std::array<double, 6> candidate{};
	for (int i = 0; valid && i < 6; ++i) {
		lua_rawgeti(L, -1, i + 1);
		valid = lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1)) &&
				lua_tonumber(L, -1) >= -8.0 && lua_tonumber(L, -1) <= 8.0;
		if (valid)
			candidate[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	if (valid && candidate[0] <= candidate[3] && candidate[1] <= candidate[4] &&
			candidate[2] <= candidate[5])
		result = candidate;
	lua_settop(L, base);
	return result;
}

const char *siteReason(const char *failure)
{
	if (!failure)
		return nullptr;
	const std::string_view reason(failure);
	if (reason == "invalid_collisionbox")
		return "collisionbox exceeds native spawn extent";
	if (reason == "clearance")
		return "obstructed";
	if (reason == "support")
		return "no support";
	if (reason == "headroom_bounds" || reason == "headroom_unloaded" ||
			reason == "headroom_hazard" || reason == "headroom")
		return "unloaded";
	return failure;
}
} // namespace

int ModApiFmMob::l_native_earth_mob_check_site(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid anchor");
		return 2;
	}
	lua_getfield(L, 1, "pos");
	std::array<double, 3> anchor{};
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid anchor");
		return 2;
	}
	const bool anchor_valid = readPosition(L, -1, anchor);
	lua_pop(L, 1);
	const double limit = fm_mob_limits::max_position_nodes;
	for (double coordinate : anchor) {
		if (!anchor_valid || std::floor(coordinate) != coordinate ||
				std::abs(coordinate) > limit) {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "outside mob range");
			return 2;
		}
	}
	if (anchor[1] <= -limit || anchor[1] >= limit) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "outside mob range");
		return 2;
	}
	std::array<double, 3> position = anchor;
	if (!lua_isnoneornil(L, 4) && !readPosition(L, 4, position)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid position");
		return 2;
	}
	for (double coordinate : position) {
		if (std::abs(coordinate) > limit) {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "outside mob range");
			return 2;
		}
	}
	const char *species = lua_tostring(L, 3);
	const auto box = collisionBox(L, species);
	const std::string actor(lua_tostring(L, 2));
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	const char *failure = fmValidateNativeMobSpawnCandidate(env, position[0], position[1],
			position[2], position[1], box, false, false, 0.0, true, true, actor);
	const char *reason = siteReason(failure);
	lua_pushboolean(L, reason == nullptr);
	if (reason)
		lua_pushstring(L, reason);
	else
		lua_pushnil(L);
	return 2;
}
