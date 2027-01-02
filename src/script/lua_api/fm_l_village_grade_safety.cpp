// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "constants.h"
#include "mapblock.h"
#include "mapnode.h"
#include "nodedef.h"
#include "script/common/c_converter.h"
#include "server/fm_mob_limits.h"
#include "serverenvironment.h"
#include "servermap.h"

namespace
{
constexpr std::array<std::array<pos_t, 2>, 8> FM_GRADE_NEIGHBORS = {
		{{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}}};

bool safeNodeCoordinate(lua_Number value)
{
	return std::isfinite(value) && std::floor(value) == value && value >= -32767 &&
		   value <= 32766;
}

bool readPosition(lua_State *L, int index, v3pos_t &pos)
{
	if (!lua_istable(L, index))
		return false;
	lua_Number values[3] = {};
	const char *axes[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, index, axes[i]);
		const bool valid = lua_isnumber(L, -1) && safeNodeCoordinate(lua_tonumber(L, -1));
		if (valid)
			values[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	pos = v3pos_t(static_cast<pos_t>(values[0]), static_cast<pos_t>(values[1]),
			static_cast<pos_t>(values[2]));
	return true;
}

v3bpos_t blockPosition(const v3pos_t &pos)
{
	const auto block = [](pos_t node) {
		pos_t result = node / MAP_BLOCKSIZE;
		if (node % MAP_BLOCKSIZE < 0)
			--result;
		return static_cast<bpos_t>(result);
	};
	return v3bpos_t(block(pos.X), block(pos.Y), block(pos.Z));
}

bool loadNode(ServerEnvironment *env, const v3pos_t &pos, MapNode &node,
		const ContentFeatures *&features)
{
	if (!env)
		return false;
	if (!env->isActiveBlock(blockPosition(pos)))
		return false;
	Map &map = env->getMap();
	node = map.getNodeTry(pos);
	if (node.getContent() == CONTENT_IGNORE || node.getContent() == CONTENT_UNKNOWN)
		return false;
	features = &env->getGameDef()->ndef()->get(node);
	return true;
}

bool liquid(const ContentFeatures &features)
{
	return features.liquid_type != LIQUID_NONE || features.getGroup("water") > 0 ||
		   features.getGroup("lava") > 0;
}

bool stableSupport(const ContentFeatures &features)
{
	return features.walkable && !liquid(features) && features.damage_per_second <= 0.0f &&
		   features.getGroup("falling_node") <= 0;
}

bool protectedFor(lua_State *L, const v3pos_t &pos, const char *actor)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return true;
	}
	lua_getfield(L, -1, "is_protected");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return true;
	}
	push_v3pos(L, pos);
	lua_pushstring(L, actor ? actor : "");
	const bool ok = lua_pcall(L, 2, 1, 0) == 0;
	const bool result = !ok || lua_toboolean(L, -1);
	lua_settop(L, base);
	return result;
}
} // namespace

int ModApiFmMob::l_native_village_inspect_grade_change(lua_State *L)
{
	v3pos_t pos;
	const char *mode = lua_type(L, 3) == LUA_TSTRING ? lua_tostring(L, 3) : nullptr;
	const char *actor = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : nullptr;
	if (!readPosition(L, 1, pos) || !actor || !mode ||
			(std::string_view(mode) != "cut" && std::string_view(mode) != "fill" &&
					std::string_view(mode) != "keep") ||
			(!lua_isnoneornil(L, 4) && !lua_isboolean(L, 4))) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid grade inspection");
		return 2;
	}
	const bool planned_support = lua_toboolean(L, 4);
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	const v3pos_t below_pos(pos.X, pos.Y - 1, pos.Z);
	MapNode current, below;
	const ContentFeatures *current_def = nullptr, *below_def = nullptr;
	if (!loadNode(env, pos, current, current_def) ||
			!loadNode(env, below_pos, below, below_def) || liquid(*current_def) ||
			liquid(*below_def)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "grade cell has unsafe or missing foundation support");
		return 2;
	}
	const bool keep = std::string_view(mode) == "keep";
	const v3pos_t support_pos = keep ? pos : below_pos;
	const ContentFeatures &support_def = keep ? *current_def : *below_def;
	const bool support_is_planned = std::string_view(mode) == "fill" && planned_support &&
									below.getContent() == CONTENT_AIR &&
									!protectedFor(L, below_pos, actor) &&
									!protectedFor(L, below_pos, "");
	if ((!stableSupport(support_def) && !support_is_planned) ||
			protectedFor(L, support_pos, actor) || protectedFor(L, support_pos, "") ||
			(!keep && (protectedFor(L, pos, actor) || protectedFor(L, pos, "")))) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "grade cell has unsafe or missing foundation support");
		return 2;
	}
	for (const auto &offset : FM_GRADE_NEIGHBORS) {
		const v3pos_t neighbor_pos(pos.X + offset[0], pos.Y, pos.Z + offset[1]);
		MapNode neighbor;
		const ContentFeatures *neighbor_def = nullptr;
		if (!loadNode(env, neighbor_pos, neighbor, neighbor_def)) {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "grade drainage neighbor is unloaded");
			return 2;
		}
		if (liquid(*neighbor_def)) {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "grade change could admit water or lava");
			return 2;
		}
	}
	lua_pushboolean(L, true);
	lua_pushnil(L);
	return 2;
}
