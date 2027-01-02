// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <string>
#include <vector>

#include "common/c_converter.h"
#include "lua_api/l_object.h"
#include "server/fm_mob_sao.h"
#include "server/serveractiveobject.h"
#include "serverenvironment.h"

int ModApiFmMob::l_get_native_mob_infos_near(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || !lua_istable(L, 1) || !lua_isnumber(L, 2) ||
			(!lua_isnil(L, 3) && lua_type(L, 3) != LUA_TSTRING)) {
		lua_newtable(L);
		lua_pushinteger(L, 0);
		return 2;
	}
	const lua_Number radius_number = lua_tonumber(L, 2);
	if (!std::isfinite(radius_number) || radius_number < 1.0 || radius_number > 128.0) {
		lua_newtable(L);
		lua_pushinteger(L, 0);
		return 2;
	}
	const v3f center = checkFloatPos(L, 1);
	const float radius = static_cast<float>(radius_number * BS);
	const bool filter_species = lua_type(L, 3) == LUA_TSTRING;
	std::string species;
	if (filter_species) {
		std::size_t length = 0;
		const char *name = lua_tolstring(L, 3, &length);
		if (!name || length == 0 || length > 128) {
			lua_newtable(L);
			lua_pushinteger(L, 0);
			return 2;
		}
		species.assign(name, length);
	}
	std::vector<ServerActiveObjectPtr> objects;
	env->getObjectsInsideRadius(objects, center, radius,
			[](const ServerActiveObjectPtr &object) { return !object->isGone(); });
	lua_newtable(L);
	const int results = lua_gettop(L);
	lua_Integer matched = 0;
	int output = 0;
	for (const auto &object : objects) {
		auto *mob = dynamic_cast<FmMobSAO *>(object.get());
		if (!mob || mob->isGone() || (filter_species && mob->getName() != species))
			continue;
		++matched;
		if (output >= 8)
			continue;
		const int base_top = lua_gettop(L);
		lua_pushcfunction(L, l_get_native_mob_info);
		ObjectRef::create(L, object.get());
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 1);
			continue;
		}
		if (!lua_istable(L, -1)) {
			lua_settop(L, base_top);
			continue;
		}
		lua_rawseti(L, results, ++output);
	}
	lua_pushinteger(L, matched);
	return 2;
}
