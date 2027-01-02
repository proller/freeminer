// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "lua_api/l_base.h"
#include "server/fm_village_core.h"

namespace fm_village_core
{
std::optional<v3opos_t> read_position(lua_State *L, int table);
std::optional<std::vector<ClaimCandidate>> read_claims(lua_State *L, int table,
		int inherited, int resident, int origin, const char **error);
RouteCosts read_route_costs(lua_State *L, int table);
}
