// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "lua_api/fm_l_mob.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>

constexpr const char *FM_MOB_SPAWN_SCHEDULER_METATABLE =
		"freeminer.native_mob_spawn_scheduler";

struct FmMobSpawnSchedulerContext
{
	double elapsed = 0.0;
	std::uint64_t cycle = 0;
	std::uint64_t attempts = 0;
	std::uint64_t successes = 0;
	std::uint64_t mob_count = 0;
	std::uint64_t probe_budget_exhaustions = 0;
	std::uint64_t block_budget_exhaustions = 0;
	std::size_t player_cursor = 0;
	lua_Integer attempt_limit = 0;
	lua_Integer probe_limit = 0;
	lua_Integer block_limit = 0;
	lua_Integer probes_used = 0;
	lua_Integer block_checks = 0;
	bool probe_exhausted = false;
	bool block_budget_exhausted = false;
	bool native_unavailable = false;
	std::map<std::string, std::uint64_t> rejections;
	std::deque<std::string> recent_rejections;
	std::map<std::string, int> spawn_context_refs;
};

inline FmMobSpawnSchedulerContext *testFmMobSpawnSchedulerContext(lua_State *L, int index)
{
	return static_cast<FmMobSpawnSchedulerContext *>(
			luaL_testudata(L, index, FM_MOB_SPAWN_SCHEDULER_METATABLE));
}
