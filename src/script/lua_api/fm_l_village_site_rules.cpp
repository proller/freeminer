// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_rules_common.h"

int ModApiFmMob::l_native_village_find_worksite(lua_State *L)
{
	luaL_checkstack(L, 24, "native worksite lookup stack");
	if (!lua_istable(L, 1) || !safe_position_table(L, 2) ||
			lua_type(L, 3) != LUA_TSTRING || !lua_istable(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env)
		return (lua_pushnil(L), 1);
	const v3pos_t work_pos = read_v3pos(L, 2);
	const MapNode node = env->getMap().getNodeTry(work_pos);
	if (node.getContent() == CONTENT_IGNORE)
		return (lua_pushnil(L), 1);
	const char *actor_value = lua_tostring(L, 3);
	const std::string actor = actor_value ? actor_value : "";
	if (env->getScriptIface()->fm_mob_IsProtected(work_pos, actor) ||
			env->getScriptIface()->fm_mob_IsProtected(work_pos, ""))
		return (lua_pushnil(L), 1);

	auto call_village_predicate = [L](const char *name) {
		lua_getfield(L, 4, name);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	if (!call_village_predicate("inside_village") &&
			!call_village_predicate("in_approved_area"))
		return (lua_pushnil(L), 1);

	lua_getfield(L, 4, "find_standing");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 2, 1, 0) != 0 || !safe_position_table(L, -1)) {
		if (lua_gettop(L) >= 5)
			lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int standing = lua_gettop(L);
	lua_getfield(L, 1, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = lua_gettop(L);
		const std::size_t count = lua_objlen(L, jobs);
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, jobs, static_cast<int>(i));
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "work_pos");
				if (inside_radius(L, -1, 2, 0.01)) {
					lua_pop(L, 3);
					lua_pushnil(L);
					return 1;
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_pushvalue(L, standing);
	return 1;
}

int ModApiFmMob::l_native_mob_shallow_standing_water(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!safe_position_table(L, 4)) {
		lua_pushboolean(L, false);
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	auto read_features = [L, ndef](int index) -> const ContentFeatures * {
		index = index > 0 || index <= LUA_REGISTRYINDEX ? index
														: lua_gettop(L) + index + 1;
		lua_getfield(L, index, "name");
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return nullptr;
		}
		const char *name = lua_tostring(L, -1);
		content_t content;
		const ContentFeatures *features =
				name && ndef->getId(name, content) ? &ndef->get(content) : nullptr;
		lua_pop(L, 1);
		return features;
	};
	const ContentFeatures *water = read_features(1);
	const ContentFeatures *floor = read_features(2);
	const ContentFeatures *head = read_features(3);
	if (!water || !floor || !head) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t position = read_v3pos(L, 4);
	const MapNode map_node = env->getMap().getNodeTry(position);
	if (map_node.getContent() == CONTENT_IGNORE) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int level = water->liquid_type == LIQUID_SOURCE ? 8 : map_node.getLevel(ndef);
	const bool safe = (water->liquid_type == LIQUID_FLOWING ||
							  water->liquid_type == LIQUID_SOURCE) &&
					  !water->walkable && water->damage_per_second <= 0 &&
					  water->getGroup("water") > 0 && water->getGroup("lava") <= 0 &&
					  level > 0 && level <= 8 && floor->walkable &&
					  floor->liquid_type == LIQUID_NONE &&
					  floor->damage_per_second <= 0 && head->liquid_type == LIQUID_NONE;
	lua_pushboolean(L, safe);
	return 1;
}
