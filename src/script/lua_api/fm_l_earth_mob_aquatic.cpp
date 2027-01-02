// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_validation.h"
#include "server/fm_mob_limits.h"

#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>

#include "serverenvironment.h"

namespace
{
constexpr std::array<double, 6> FM_AQUATIC_DEFAULT_BOX = {
		-0.25, -0.25, -0.25, 0.25, 0.25, 0.25};

bool readSpeciesOptions(lua_State *L, const std::string &species, bool &swims,
		bool &swims_in_lava, std::array<double, 6> &box)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "registered_native_mobs");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, species.c_str());
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "swims");
	swims = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, -1, "swims_in_lava");
	swims_in_lava = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, -1, "initial_properties");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "collisionbox");
		if (lua_istable(L, -1)) {
			bool valid = true;
			std::array<double, 6> candidate{};
			for (int i = 0; i < 6; ++i) {
				lua_rawgeti(L, -1, i + 1);
				if (lua_type(L, -1) != LUA_TNUMBER ||
						!std::isfinite(lua_tonumber(L, -1))) {
					valid = false;
				} else {
					candidate[i] = lua_tonumber(L, -1);
				}
				lua_pop(L, 1);
			}
			if (valid)
				box = candidate;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_settop(L, base);
	return true;
}

bool readPosition(lua_State *L, int index, double &x, double &y, double &z)
{
	if (!lua_istable(L, index))
		return false;
	const char *axes[] = {"x", "y", "z"};
	double *values[] = {&x, &y, &z};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, index, axes[i]);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*values[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}
} // namespace

int ModApiFmMob::l_native_earth_mob_aquatic_site(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "aquatic_species_unavailable");
		return 2;
	}
	std::size_t species_length = 0;
	const char *species_text = lua_tolstring(L, 1, &species_length);
	const std::string species(species_text, species_length);
	bool swims = false, swims_in_lava = false;
	std::array<double, 6> box = FM_AQUATIC_DEFAULT_BOX;
	if (!readSpeciesOptions(L, species, swims, swims_in_lava, box) || !swims) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "aquatic_species_unavailable");
		return 2;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "unloaded");
		return 2;
	}
	double x = 0.0, y = 0.0, z = 0.0;
	if (!readPosition(L, 2, x, y, z) || std::abs(x) > fm_mob_limits::max_position_nodes ||
			!std::isfinite(y) || std::abs(y) > fm_mob_limits::max_position_nodes ||
			std::abs(z) > fm_mob_limits::max_position_nodes) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "outside mob range");
		return 2;
	}
	for (const double edge : box) {
		if (!std::isfinite(edge) || edge < -8.0 || edge > 8.0 || box[0] > box[3] ||
				box[1] > box[4] || box[2] > box[5]) {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "invalid collisionbox");
			return 2;
		}
	}
	const char *failure = fmValidateNativeMobSpawnCandidate(
			env, x, y, z, y, box, true, swims_in_lava, 0.0, false, true);
	if (!failure) {
		lua_pushboolean(L, true);
		lua_pushnil(L);
		return 2;
	}
	const std::string_view reason_text(failure);
	const char *reason = "body_not_in_safe_water";
	if (reason_text == "unloaded")
		reason = "unloaded";
	else if (reason_text == "protected")
		reason = "protected";
	else if (reason_text == "occupied" || reason_text == "clearance" ||
			 reason_text == "crowded")
		reason = "occupied";
	else if (reason_text == "invalid_collisionbox")
		reason = "invalid collisionbox";
	else if (reason_text != "water_habitat" && reason_text != "lava_habitat" &&
			 reason_text != "hazard")
		reason = failure;
	lua_pushboolean(L, false);
	lua_pushstring(L, reason);
	return 2;
}
