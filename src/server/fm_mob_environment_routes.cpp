// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "serverenvironment.h"
#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao.h"
#include "mapblock.h"
#include "servermap.h"
#include "gamedef.h"
#include "settings.h"
#include "log.h"
#include "porting.h"
#include "scripting_server.h"
#include "server.h"
#include "remoteplayer.h"
#include "server/player_sao.h"
#include "server/luaentity_sao.h"
#include "nodedef.h"
#include "nodemetadata.h"
#include "util/numeric.h"
#include "profiler.h"
#include "server/fm_mob_birth_journal.h"
#include "server/fm_mob_limits.h"
#include "server/fm_mob_reproduction.h"
#include "server/fm_mob_path.h"
#include "contrib/itemsao.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <functional>
#include <iterator>

// fm: Lua task selectors use bounded, cancellable worker-backed route batches.
std::uint64_t FmMobEnvironment::submitLuaMobGroundRouteCosts(const v3pos_t &start,
		const std::vector<v3pos_t> &targets, unsigned int max_jump, unsigned int max_drop)
{
	const auto now = std::chrono::steady_clock::now();
	for (auto it = m_lua_mob_route_requests.begin();
			it != m_lua_mob_route_requests.end();) {
		if (now - it->second.submitted > std::chrono::seconds(30)) {
			if (it->second.cancel)
				it->second.cancel->store(true, std::memory_order_relaxed);
			it = m_lua_mob_route_requests.erase(it);
		} else {
			++it;
		}
	}
	if (targets.empty() || targets.size() > 16 || m_lua_mob_route_requests.size() >= 128)
		return 0;
	FmMobPathSnapshot snapshot = fm_mob_snapshot_ground_targets(
			*m_env.m_map, m_env.getGameDef()->ndef(), start, targets, max_jump, max_drop);
	if (snapshot.nodes.empty() || snapshot.nodes.size() > 262144)
		return 0;
	FmMobEnvironment::LuaMobRouteRequest request;
	request.submitted = now;
	request.cancel = std::make_shared<std::atomic_bool>(false);
	request.targets = targets;
	request.revisions = snapshot.terrain_revisions;
	request.future = getMobWorkerPool().findPathCosts(
			std::move(snapshot), targets, request.cancel, "freeminer_lua_route");
	const std::uint64_t id = m_next_lua_mob_route_request++;
	m_lua_mob_route_requests.emplace(id, std::move(request));
	return id;
}

FmMobEnvironment::LuaMobRoutePoll FmMobEnvironment::pollLuaMobGroundRouteCosts(
		std::uint64_t request_id, std::vector<std::int64_t> *costs)
{
	if (!costs)
		return LuaMobRoutePoll::Missing;
	auto it = m_lua_mob_route_requests.find(request_id);
	if (it == m_lua_mob_route_requests.end())
		return LuaMobRoutePoll::Missing;
	auto &request = it->second;
	if (request.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
		return LuaMobRoutePoll::Pending;
	FmMobPathCostResult result;
	try {
		result = request.future.get();
	} catch (...) {
		m_lua_mob_route_requests.erase(it);
		return LuaMobRoutePoll::Failed;
	}
	if (!fm_mob_path_terrain_is_current(*m_env.m_map, request.revisions) ||
			(!result.complete && !result.budget_exceeded)) {
		m_lua_mob_route_requests.erase(it);
		return LuaMobRoutePoll::Stale;
	}
	costs->assign(request.targets.size(), result.budget_exceeded ? -2 : -1);
	for (const auto &cost : result.costs) {
		auto target =
				std::find(request.targets.begin(), request.targets.end(), cost.target);
		if (target != request.targets.end())
			(*costs)[std::distance(request.targets.begin(), target)] = cost.cost;
	}
	m_lua_mob_route_requests.erase(it);
	return result.budget_exceeded ? LuaMobRoutePoll::Partial : LuaMobRoutePoll::Ready;
}

bool FmMobEnvironment::cancelLuaMobGroundRouteCosts(std::uint64_t request_id)
{
	auto it = m_lua_mob_route_requests.find(request_id);
	if (it == m_lua_mob_route_requests.end())
		return false;
	if (it->second.cancel)
		it->second.cancel->store(true, std::memory_order_relaxed);
	m_lua_mob_route_requests.erase(it);
	return true;
}
// ===
