// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_mob_lua_stat_definition.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/c_content.h"
#include "common/c_converter.h"
#include "cpp_api/s_internal.h"
#include "contrib/itemsao.h"
#include "gamedef.h"
#include "inventory.h"
#include "itemdef.h"
#include "itemgroup.h"
#include "log.h"
#include "lua_api/l_object.h"
#include "mapblock.h"
#include "nodedef.h"
#include "player.h"
#include "server/fm_mob_sao.h"
#include "server/fm_mob_birth_journal.h"
#include "server/fm_mob_limits.h"
#include "server/fm_mob_level.h"
#include "server/fm_mob_population.h"
#include "server/fm_mob_path.h"
#include "servermap.h"
#include "serverenvironment.h"
#include "server/serveractiveobject.h"
#include "server.h"
#include "settings.h"
#include "staticobject.h"
#include "tool.h"

bool ScriptApiFmMob::fm_mob_CanHuntLua(
		u16 mob_id, ServerActiveObject *prey, bool has_callback)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)
	if (!prey || prey->isGone() || prey->getType() != ACTIVEOBJECT_TYPE_LUAENTITY)
		return false;
	const int error_handler = has_callback ? PUSH_ERROR_HANDLER(L) : 0;
	int hunter = 0;
	if (has_callback) {
		fm_mob_GetInstance(L, mob_id);
		hunter = lua_istable(L, -1) ? lua_gettop(L) : 0;
		if (hunter == 0)
			lua_pop(L, 1);
	}
	luaentity_get(L, prey->getId());
	if (!lua_istable(L, -1))
		return false;
	const int entity = lua_gettop(L);
	auto isOwnedOrTamed = [L, entity]() {
		lua_getfield(L, entity, "owner");
		const bool owned = !lua_isnil(L, -1) &&
						   (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) != 0);
		lua_pop(L, 1);
		lua_getfield(L, entity, "tamed");
		const bool tamed = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return owned || tamed;
	};
	if (isOwnedOrTamed())
		return false;
	if (!has_callback || hunter == 0)
		return true;
	lua_getfield(L, hunter, "can_hunt_lua");
	if (lua_isnil(L, -1))
		return true;
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, hunter);
	objectrefGetOrCreate(L, prey);
	lua_pushvalue(L, entity);
	setOriginFromTable(hunter);
	const int status = lua_pcall(L, 3, 1, error_handler);
	if (status != 0) {
		scriptError(status, __FUNCTION__);
		return false;
	}
	const bool allowed = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv());
	return allowed && env && !prey->isGone() &&
		   env->getActiveObject(prey->getId()) == prey && !isOwnedOrTamed();
}

bool ScriptApiFmMob::fm_mob_LuaGroupsMatch(
		u16 entity_id, const std::vector<std::string> &groups)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)
	if (groups.empty())
		return false;
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv());
	auto *entity_sao =
			env ? dynamic_cast<LuaEntitySAO *>(env->getActiveObject(entity_id)) : nullptr;
	if (!entity_sao)
		return false;
	if (entity_sao->hasFmEntityGroups())
		return entity_sao->fmHasAnyEntityGroup(groups);
	luaentity_get(L, entity_id);
	if (!lua_istable(L, -1))
		return false;
	const int entity = lua_gettop(L);
	lua_getfield(L, entity, "groups");
	if (!lua_istable(L, -1)) {
		entity_sao->setFmEntityGroups({});
		return false;
	}
	const int available = lua_gettop(L);
	std::vector<std::string> entity_groups;
	lua_pushnil(L);
	while (lua_next(L, available) != 0) {
		const bool enabled =
				(lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1)) ||
				(lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) > 0.0);
		if (enabled && lua_type(L, -2) == LUA_TSTRING)
			entity_groups.emplace_back(lua_tostring(L, -2));
		lua_pop(L, 1);
	}
	std::sort(entity_groups.begin(), entity_groups.end());
	entity_groups.erase(
			std::unique(entity_groups.begin(), entity_groups.end()), entity_groups.end());
	entity_sao->setFmEntityGroups(std::move(entity_groups));
	return entity_sao->fmHasAnyEntityGroup(groups);
}

std::string ScriptApiFmMob::fm_mob_LuaEntityOwner(u16 entity_id)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(std::string())
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv());
	if (!env || !env->getActiveObject(entity_id))
		return {};
	luaentity_get(L, entity_id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return {};
	}
	// Projectile mods opt in explicitly so owned creatures are not attributed
	// to their owner when they attack a native mob.
	lua_getfield(L, -1, "fm_mob_attacker_owner");
	std::string owner;
	if (lua_type(L, -1) == LUA_TSTRING) {
		size_t length = 0;
		const char *value = lua_tolstring(L, -1, &length);
		if (value && length > 0 && length <= 64) {
			std::string candidate(value, length);
			if (is_valid_player_name(candidate))
				owner = std::move(candidate);
		}
	}
	lua_pop(L, 2);
	return owner;
}

bool ScriptApiFmMob::fm_mob_CanBreed(u16 mob_id, ServerActiveObject *partner)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)
	if (!partner || partner->isGone() || partner->getType() != ACTIVEOBJECT_TYPE_FM_MOB)
		return false;
	const int error_handler = PUSH_ERROR_HANDLER(L);
	fm_mob_GetInstance(L, mob_id);
	if (!lua_istable(L, -1))
		return true;
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "can_breed");
	if (lua_isnil(L, -1))
		return true;
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, instance);
	objectrefGetOrCreate(L, partner);
	setOriginFromTable(instance);
	const int status = lua_pcall(L, 2, 1, error_handler);
	if (status != 0) {
		scriptError(status, __FUNCTION__);
		return false;
	}
	return lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
}

bool ScriptApiFmMob::fm_mob_CanHuntPlayer(u16 mob_id, ServerActiveObject *player)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)
	if (!player || player->isGone() || player->getType() != ACTIVEOBJECT_TYPE_PLAYER)
		return false;
	const int error_handler = PUSH_ERROR_HANDLER(L);
	fm_mob_GetInstance(L, mob_id);
	if (!lua_istable(L, -1))
		return false;
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "can_hunt_player");
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, instance);
	objectrefGetOrCreate(L, player);
	setOriginFromTable(instance);
	const int status = lua_pcall(L, 2, 1, error_handler);
	if (status != 0) {
		scriptError(status, __FUNCTION__);
		return false;
	}
	return lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
}

bool ScriptApiFmMob::fm_mob_CanFollowPlayer(u16 mob_id, ServerActiveObject *player)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)
	if (!player || player->isGone() || player->getType() != ACTIVEOBJECT_TYPE_PLAYER)
		return false;
	const int error_handler = PUSH_ERROR_HANDLER(L);
	fm_mob_GetInstance(L, mob_id);
	if (!lua_istable(L, -1))
		return false;
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "can_follow_player");
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, instance);
	objectrefGetOrCreate(L, player);
	setOriginFromTable(instance);
	const int status = lua_pcall(L, 2, 1, error_handler);
	if (status != 0) {
		scriptError(status, __FUNCTION__);
		return false;
	}
	return lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
}

bool ScriptApiFmMob::fm_mob_IsProtected(const v3pos_t &pos, const std::string &name)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(true)
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	if (!lua_isfunction(L, -1))
		return true;
	push_v3pos(L, pos);
	lua_pushlstring(L, name.data(), name.size());
	if (lua_pcall(L, 2, 1, 0) != 0) {
		warningstream << "Native mob protection query failed" << std::endl;
		return true;
	}
	return lua_toboolean(L, -1);
}

void ScriptApiFmMob::fm_mob_AreProtected(
		const std::vector<v3pos_t> &positions, std::vector<bool> *results)
{
	if (!results)
		return;
	results->assign(positions.size(), true);
	if (positions.empty())
		return;
	SCRIPTAPI_PRECHECKHEADER
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	if (!lua_isfunction(L, -1))
		return;
	const int function = lua_gettop(L);
	for (std::size_t i = 0; i < positions.size(); ++i) {
		lua_pushvalue(L, function);
		push_v3pos(L, positions[i]);
		lua_pushliteral(L, "");
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			continue;
		}
		(*results)[i] = lua_toboolean(L, -1);
		lua_pop(L, 1);
	}
}
