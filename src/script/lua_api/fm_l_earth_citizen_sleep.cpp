// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
bool readPosition(lua_State *L, int index, double &x, double &y, double &z)
{
	if (!lua_istable(L, index))
		return false;
	lua_getfield(L, index, "x");
	const bool valid_x =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(x = lua_tonumber(L, -1));
	lua_pop(L, 1);
	lua_getfield(L, index, "y");
	const bool valid_y =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(y = lua_tonumber(L, -1));
	lua_pop(L, 1);
	lua_getfield(L, index, "z");
	const bool valid_z =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(z = lua_tonumber(L, -1));
	lua_pop(L, 1);
	return valid_x && valid_y && valid_z;
}

bool routeBooleanEquals(lua_State *L, int route, const char *field, bool value)
{
	lua_getfield(L, route, field);
	const bool equal = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) == value;
	lua_pop(L, 1);
	return equal;
}
} // namespace

int ModApiFmMob::l_native_earth_citizen_sleep_visibility(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // ObjectRef.
	luaL_checktype(L, 2, LUA_TTABLE); // Route.
	luaL_checktype(L, 6, LUA_TTABLE); // Position.
	luaL_checktype(L, 7, LUA_TTABLE); // Player positions.
	const bool at_home =
			lua_type(L, 3) == LUA_TSTRING && std::string(lua_tostring(L, 3)) == "home";
	const bool rain_shelter = lua_toboolean(L, 4);
	const bool arrived =
			lua_type(L, 5) == LUA_TSTRING && std::string(lua_tostring(L, 5)) == "arrived";
	double x = 0, y = 0, z = 0;
	const bool valid_position = readPosition(L, 6, x, y, z);
	lua_getfield(L, 2, "resting");
	const bool resting = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "rest_position");
	const int rest_position = lua_gettop(L);
	double rest_x = 0, rest_y = 0, rest_z = 0;
	const bool valid_rest_position =
			readPosition(L, rest_position, rest_x, rest_y, rest_z);
	lua_pop(L, 1);
	const double dx = x - rest_x, dy = y - rest_y, dz = z - rest_z;
	const bool nighttime_rest = at_home && !rain_shelter && resting && arrived &&
								valid_position && valid_rest_position &&
								dx * dx + dy * dy + dz * dz <= 0.0625;
	bool should_hide = false;
	if (nighttime_rest && lua_toboolean(L, 8)) {
		const double radius = std::max(0.0, lua_tonumber(L, 9));
		const double radius_squared = radius * radius;
		bool nearby_player = false;
		for (int i = 1, count = lua_objlen(L, 7); i <= count; ++i) {
			lua_rawgeti(L, 7, i);
			double player_x = 0, player_y = 0, player_z = 0;
			const bool valid_player = readPosition(L, -1, player_x, player_y, player_z);
			lua_pop(L, 1);
			if (valid_player) {
				const double px = player_x - x, py = player_y - y, pz = player_z - z;
				if (px * px + py * py + pz * pz <= radius_squared) {
					nearby_player = true;
					break;
				}
			}
		}
		should_hide = !nearby_player;
	}
	if (!routeBooleanEquals(L, 2, "sleep_pose", nighttime_rest) &&
			lua_isfunction(L, 11)) {
		bool applied = false;
		if (lua_isuserdata(L, 10) && lua_isfunction(L, 12)) {
			lua_pushvalue(L, 12);
			lua_pushvalue(L, 10);
			lua_pushinteger(L, 0);
			lua_pushvalue(L, 1);
			lua_pushstring(L, nighttime_rest ? "sleep" : "wake");
			if (lua_pcall(L, 4, 1, 0) == 0) {
				const char *expected = nighttime_rest ? "sleep" : "work";
				applied = lua_type(L, -1) == LUA_TSTRING &&
						  std::string(lua_tostring(L, -1)) == expected;
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		}
		if (!applied && lua_isfunction(L, 11)) {
			lua_pushvalue(L, 11);
			lua_pushvalue(L, 1);
			lua_pushboolean(L, nighttime_rest);
			if (lua_pcall(L, 2, 1, 0) == 0) {
				applied = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		}
		if (applied) {
			lua_pushboolean(L, nighttime_rest);
			lua_setfield(L, 2, "sleep_pose");
		}
	}
	if (!routeBooleanEquals(L, 2, "sleep_hidden", should_hide)) {
		lua_getfield(L, 1, "set_properties");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, 1);
			lua_createtable(L, 0, 1);
			lua_pushboolean(L, !should_hide);
			lua_setfield(L, -2, "is_visible");
			if (lua_pcall(L, 2, 0, 0) == 0) {
				lua_pushboolean(L, should_hide);
				lua_setfield(L, 2, "sleep_hidden");
			} else {
				lua_pop(L, 1);
			}
		} else {
			lua_pop(L, 1);
		}
	}
	return 0;
}
