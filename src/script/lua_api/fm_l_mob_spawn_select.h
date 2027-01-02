// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "lua.h"

#include <optional>

int fmMobChooseSpawnRule(lua_State *L, int context_index, int rules_index);
int fmMobChooseSpawnGroupSize(lua_State *L, int context_index, int name_index);
std::optional<lua_Integer> fmMobSelectSpawnGroupSize(
		lua_State *L, int context_index, int name_index);
bool fmMobPushSpawnRule(lua_State *L, int context_index, int name_index);
lua_Number fmMobMaximumSpawnDistance(lua_State *L, int context_index);
bool fmMobIsLandmarkSpawnRule(lua_State *L, int context_index, int name_index);
bool fmMobSpawnRuleContextHasRules(lua_State *L, int context_index);
