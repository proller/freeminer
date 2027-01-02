// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_earth_anchor_rebuild.h"

#include "constants.h"
#include "emerge.h"
#include "emerge_internal.h"
#include "porting.h"
#include "map.h"
#include "mapgen/mapgen.h"
#include "mapgen/mapgen_earth.h"
#include "servermap.h"

#include <exception>
#include <limits>
#include <memory>

void fm_rebuild_earth_mob_anchors(ServerMap *map, EmergeManager *emerge, Mapgen *mapgen,
		const v3pos_t &position, FmEarthMobAnchorRebuildResult *result)
{
	if (!result)
		return;
	auto *earth = dynamic_cast<MapgenEarth *>(mapgen);
	if (!earth) {
		result->error = "Earth mapgen is unavailable on this worker";
		return;
	}

	const auto discard_rebuild_state = [&]() {
		earth->vm = nullptr;
		earth->active_block_data = nullptr;
		earth->generating = false;
		earth->gennotify.clearEvents();
		earth->discardTileOverlay();
	};

	try {
		const auto to_block = [](pos_t value) -> s64 {
			s64 quotient = static_cast<s64>(value) / MAP_BLOCKSIZE;
			if (value % MAP_BLOCKSIZE < 0)
				--quotient;
			return quotient;
		};
		const s64 bx = to_block(position.X);
		const s64 by = to_block(position.Y);
		const s64 bz = to_block(position.Z);
		constexpr s64 block_limit = std::numeric_limits<s16>::max() - 8;
		if (bx < -block_limit || bx > block_limit || by < -block_limit ||
				by > block_limit || bz < -block_limit || bz > block_limit) {
			result->error = "requested Earth chunk is outside the mapgen envelope";
			return;
		}

		const v3s16 chunk_min = EmergeManager::getContainingChunk(
				v3s16(static_cast<s16>(bx), static_cast<s16>(by), static_cast<s16>(bz)),
				emerge->mgparams->chunksize);
		const v3s16 chunk_max = chunk_min + emerge->mgparams->chunksize - v3s16(1);
		const v3s16 full_min = chunk_min - ServerMap::getEmergeExtraBorder();
		const v3s16 full_max = chunk_max + ServerMap::getEmergeExtraBorder();
		if (map->blockpos_over_mapgen_limit(full_min) ||
				map->blockpos_over_mapgen_limit(full_max)) {
			result->error = "requested Earth chunk exceeds mapgen limits";
			return;
		}

		BlockMakeData bmdata;
		std::unique_ptr<MMVManip> rebuild_vmanip;
		bmdata.seed = map->getSeed();
		bmdata.blockpos_min = chunk_min;
		bmdata.blockpos_max = chunk_max;
		bmdata.nodedef = map->getNodeDefManager();
		rebuild_vmanip = std::make_unique<MMVManip>(map);
		bmdata.vmanip = rebuild_vmanip.get();
		bmdata.vmanip->initialEmerge(full_min, full_max, false);
		// makeChunk writes only into this throwaway VoxelManipulator.
		// Deliberately skip finishBlockMake/blitBackAll and on_generated.
		earth->makeChunk(&bmdata);
		result->anchors = earth->generated_mob_anchors;
		const v3pos_t node_min(chunk_min.X * MAP_BLOCKSIZE, chunk_min.Y * MAP_BLOCKSIZE,
				chunk_min.Z * MAP_BLOCKSIZE);
		const v3pos_t node_max((chunk_max.X + 1) * MAP_BLOCKSIZE - 1,
				(chunk_max.Y + 1) * MAP_BLOCKSIZE - 1,
				(chunk_max.Z + 1) * MAP_BLOCKSIZE - 1);
		result->minp = node_min;
		result->maxp = node_max;
		discard_rebuild_state();
	} catch (const std::exception &e) {
		result->error = e.what();
		discard_rebuild_state();
	}
}

// fm:
u32 EmergeManager::requestEarthMobAnchorRebuild(const v3pos_t &position)
{
	std::lock_guard<std::mutex> lock(m_earth_anchor_rebuild_mutex);
	if (!mgparams || m_threads.empty() || m_mapgens.empty() ||
			dynamic_cast<MapgenEarth *>(m_mapgens.front()) == nullptr)
		return 0;
	const u64 now = porting::getTimeMs();
	if (m_earth_anchor_rebuild_requests.size() >= 8 ||
			(m_earth_anchor_last_request_ms != 0 &&
					now - m_earth_anchor_last_request_ms < 2000))
		return 0;
	m_earth_anchor_last_request_ms = now;
	u32 id = m_next_earth_anchor_rebuild_id++;
	if (id == 0)
		id = m_next_earth_anchor_rebuild_id++;
	m_earth_anchor_rebuild_requests.emplace_back(id, position);
	for (auto *thread : m_threads)
		thread->signal();
	return id;
}

bool EmergeManager::popEarthMobAnchorRebuildRequest(u32 *id, v3pos_t *position)
{
	if (!id || !position)
		return false;
	std::lock_guard<std::mutex> lock(m_earth_anchor_rebuild_mutex);
	if (m_earth_anchor_rebuild_requests.empty())
		return false;
	*id = m_earth_anchor_rebuild_requests.front().first;
	*position = m_earth_anchor_rebuild_requests.front().second;
	m_earth_anchor_rebuild_requests.pop_front();
	m_earth_anchor_rebuild_active.emplace(*id, false);
	return true;
}

bool EmergeManager::cancelEarthMobAnchorRebuild(u32 id)
{
	if (id == 0)
		return false;
	std::lock_guard<std::mutex> lock(m_earth_anchor_rebuild_mutex);
	for (auto it = m_earth_anchor_rebuild_requests.begin();
			it != m_earth_anchor_rebuild_requests.end(); ++it) {
		if (it->first == id) {
			m_earth_anchor_rebuild_requests.erase(it);
			return true;
		}
	}
	const auto result = m_earth_anchor_rebuild_results.find(id);
	if (result != m_earth_anchor_rebuild_results.end()) {
		m_earth_anchor_rebuild_results.erase(result);
		for (auto it = m_earth_anchor_rebuild_result_order.begin();
				it != m_earth_anchor_rebuild_result_order.end(); ++it) {
			if (*it == id) {
				m_earth_anchor_rebuild_result_order.erase(it);
				break;
			}
		}
		return true;
	}
	const auto active = m_earth_anchor_rebuild_active.find(id);
	if (active == m_earth_anchor_rebuild_active.end())
		return false;
	active->second = true;
	return true;
}

void EmergeManager::completeEarthMobAnchorRebuild(FmEarthMobAnchorRebuildResult result)
{
	if (result.id == 0)
		return;
	std::lock_guard<std::mutex> lock(m_earth_anchor_rebuild_mutex);
	const u32 id = result.id;
	const auto active = m_earth_anchor_rebuild_active.find(id);
	if (active == m_earth_anchor_rebuild_active.end())
		return;
	const bool cancelled = active->second;
	m_earth_anchor_rebuild_active.erase(active);
	if (cancelled)
		return;
	if (m_earth_anchor_rebuild_results.find(id) != m_earth_anchor_rebuild_results.end())
		return;
	m_earth_anchor_rebuild_results.insert_or_assign(id, std::move(result));
	m_earth_anchor_rebuild_result_order.push_back(id);
	while (m_earth_anchor_rebuild_results.size() > 64 &&
			!m_earth_anchor_rebuild_result_order.empty()) {
		const u32 oldest = m_earth_anchor_rebuild_result_order.front();
		m_earth_anchor_rebuild_result_order.pop_front();
		m_earth_anchor_rebuild_results.erase(oldest);
	}
}

bool EmergeManager::pollEarthMobAnchorRebuild(
		u32 id, FmEarthMobAnchorRebuildResult *result)
{
	if (!result || id == 0)
		return false;
	std::lock_guard<std::mutex> lock(m_earth_anchor_rebuild_mutex);
	const auto found = m_earth_anchor_rebuild_results.find(id);
	if (found == m_earth_anchor_rebuild_results.end())
		return false;
	*result = std::move(found->second);
	m_earth_anchor_rebuild_results.erase(found);
	for (auto it = m_earth_anchor_rebuild_result_order.begin();
			it != m_earth_anchor_rebuild_result_order.end(); ++it) {
		if (*it == id) {
			m_earth_anchor_rebuild_result_order.erase(it);
			break;
		}
	}
	return true;
}

// ===
