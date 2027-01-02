// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "script/fm_scripting_server.h"

#include "cpp_api/s_async.h"
#include "lua_api/fm_l_key_value_storage.h"
#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_village_planning.h"
#include "lua_api/l_env.h"
#include "server/fm_emerge_smart.h"
#include "server/fm_worker_budget.h"
#include "settings.h"

void fm_register_server_early_apis(lua_State *L, int top)
{
	ModApiKeyValueStorage::Initialize(L, top);
	fm_register_emerge_smart_api(L, top);
}

void fm_register_server_mod_apis(lua_State *L, int top)
{
	ModApiEnv::InitializeFM(L, top);
	ModApiFmMob::Initialize(L, top);
	ModApiFmVillagePlanning::Initialize(L, top);
}

void fm_init_server_async(AsyncEngine &asyncEngine)
{
	const auto workers = fm_worker_budget::resolve();
	asyncEngine.initialize(
			g_settings->getS32("server_lua_async_threads") > 0 ? workers.lua_async : 0);
}
