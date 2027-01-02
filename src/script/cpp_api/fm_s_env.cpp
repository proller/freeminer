// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "script/cpp_api/s_env.h"
#include "script/cpp_api/s_internal.h"

#include <utility>
#include <vector>

void ScriptApiEnv::player_event_process()
{
	std::vector<pevent> events;
	{
		const auto lock = player_events.try_lock_unique_rec();
		if (!lock->owns_lock())
			return;
		std::swap(events, player_events);
	}

	for (const auto &e : events) {
		player_event_real(e.player, e.type);
	}
}

void ScriptApiEnv::player_event_real(ServerActiveObject *player, const std::string &type)
{
	SCRIPTAPI_PRECHECKHEADER

	if (player == NULL)
		return;

	// Get core.registered_playerevents
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_playerevents");

	// Call callbacks
	objectrefGetOrCreate(L, player); // player
	lua_pushstring(L, type.c_str()); // event type
	runCallbacks(2, RUN_CALLBACKS_MODE_FIRST);
}
