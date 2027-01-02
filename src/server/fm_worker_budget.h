// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <algorithm>
#include <array>

#include "porting.h"
#include "settings.h"
#include "threading/thread.h"

namespace fm_worker_budget
{

struct Counts
{
	unsigned int emerge = 1;
	unsigned int lua_async = 1;
	unsigned int mob = 0;
	unsigned int server_async = 1;
	unsigned int limit = 3;
};

inline Counts resolve()
{
	const unsigned int processors = std::max(1u, Thread::getNumberOfProcessors());
	const unsigned int reserved = static_cast<unsigned int>(
			std::clamp(g_settings->getS32("server_worker_reserved_threads"), 1, 16));
	const int configured_limit = g_settings->getS32("server_worker_thread_limit");
	unsigned int limit =
			configured_limit > 0
					? static_cast<unsigned int>(std::clamp(configured_limit, 3, 128))
					: std::max(1u, processors > reserved ? processors - reserved : 1u);

	const int configured_emerge = g_settings->getS32("num_emerge_threads");
	unsigned int emerge = 0;
	if (configured_emerge > 0) {
		emerge = static_cast<unsigned int>(std::clamp(configured_emerge, 1, 128));
	} else {
		emerge = std::min(
				8u, std::max(1u, processors > reserved ? processors - reserved : 1u));
		const u32 memory_mb = porting::getMemorySizeMB();
		if (memory_mb)
			emerge = std::min(emerge, std::max(1u, (memory_mb + 512) / 1024));
	}

	const int configured_lua = g_settings->getS32("server_lua_async_threads");
	const unsigned int lua_async =
			configured_lua > 0
					? static_cast<unsigned int>(std::clamp(configured_lua, 1, 32))
					: std::min(32u,
							  std::max(1u, processors > reserved ? processors - reserved
																 : 1u));
	const unsigned int mob = static_cast<unsigned int>(
			std::clamp(g_settings->getS32("fm_mob_workers"), 0, 32));
	const unsigned int server_async = static_cast<unsigned int>(
			std::clamp(g_settings->getS32("server_async_threads"), 1, 32));

	const std::array<unsigned int, 4> requested = {emerge, lua_async, mob, server_async};
	const std::array<unsigned int, 4> minimum = {1, 1, 0, 1};
	const unsigned int minimum_total = minimum[0] + minimum[1] + minimum[2] + minimum[3];
	limit = std::max(limit, minimum_total);

	unsigned int requested_total = 0;
	for (const unsigned int count : requested)
		requested_total += count;
	if (requested_total <= limit)
		return {emerge, lua_async, mob, server_async, limit};

	std::array<unsigned int, 4> allocated = minimum;
	unsigned int remaining = limit - minimum_total;
	while (remaining) {
		size_t selected = requested.size();
		for (size_t i = 0; i < requested.size(); ++i) {
			if (allocated[i] >= requested[i])
				continue;
			if (selected == requested.size() ||
					static_cast<u64>(allocated[i]) * requested[selected] <
							static_cast<u64>(allocated[selected]) * requested[i])
				selected = i;
		}
		if (selected == requested.size())
			break;
		++allocated[selected];
		--remaining;
	}
	return {allocated[0], allocated[1], allocated[2], allocated[3], limit};
}

} // namespace fm_worker_budget
