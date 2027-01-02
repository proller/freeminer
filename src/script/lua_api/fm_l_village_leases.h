// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "lua_api/l_base.h"
#include "server/fm_village_leases.h"

namespace fm_village_core
{
class ExecutionBook;
// Registry-owned userdata isolates each Lua runtime and closes its lease maps
// with that runtime. No async worker shares this mutable state.
LeaseBook &registry(lua_State *state);
ExecutionBook &execution_registry(lua_State *state);
}
