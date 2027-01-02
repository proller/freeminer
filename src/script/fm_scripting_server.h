// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

struct lua_State;
class AsyncEngine;

// fm: Registration entry points for the Freeminer server Lua APIs.
void fm_register_server_early_apis(lua_State *L, int top);
void fm_register_server_mod_apis(lua_State *L, int top);
void fm_init_server_async(AsyncEngine &asyncEngine);
