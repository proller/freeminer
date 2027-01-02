// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <optional>
#include <string_view>

struct lua_State;

namespace fm_mob_spawn_cooldowns
{

bool isContext(lua_State *L, int index);
std::optional<bool> contains(lua_State *L, int index, std::string_view key);

} // namespace fm_mob_spawn_cooldowns
