// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "serverenvironment.h"
#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao.h"
#include "server/fm_worker_budget.h"
#include "server.h"
#include "mapblock.h"
#include "log.h"

void FmMobEnvironment::initializeMobEnvironment()
{
	// fm:
	const auto worker_counts = fm_worker_budget::resolve();
	m_mob_workers = std::make_unique<FmMobWorkerPool>(worker_counts.mob,
			m_env.m_server ? m_env.m_server->getWorldPath() : std::string());
	actionstream << "Freeminer mob workers: " << worker_counts.mob
				 << " (shared server worker limit " << worker_counts.limit << ")"
				 << std::endl;
	// ===
}

void FmMobEnvironment::shutdownMobEnvironment()
{
	// fm:
	// Cancel queued and in-flight mob work before shutting down worker threads.
	std::vector<ServerActiveObjectPtr> active_objects;
	m_env.m_ao_manager.getAllObjects(active_objects);
	for (const ServerActiveObjectPtr &object : active_objects) {
		if (auto *mob = dynamic_cast<FmMobSAO *>(object.get())) {
			mob->cancelWorkerJobs();
			mob->clearPerceptionSnapshot();
		}
	}
	m_mob_decision_queue.clear();
	m_mob_workers.reset();
	m_mob_food_claims.clear();
	// Perception caches hold shared references to objects; release them before
	// normal object removal while each object's environment and script are valid.
	active_objects.clear();
	m_mob_spatial_index.clear();
	// ===
}

void FmMobEnvironment::clearMobEnvironmentSnapshots()
{
	m_mob_workers.reset();
	// fm: Defensive clear for environments removed without normal shutdown.
	m_mob_spatial_index.clear();
	std::vector<ServerActiveObjectPtr> active_objects;
	m_env.m_ao_manager.getAllObjects(active_objects);
	for (const ServerActiveObjectPtr &object : active_objects) {
		if (auto *mob = dynamic_cast<FmMobSAO *>(object.get()))
			mob->clearPerceptionSnapshot();
	}
	active_objects.clear();
	// Release cache-held object references before tearing down scripting.
}

std::size_t FmMobEnvironment::beginMobStep(float dtime)
{
	// fm: Bound inline mob path searches per environment step.
	stepMobFoodClaims(dtime);
	m_mob_path_budget = 1;
	// ===
	// fm: Share one connected-player snapshot across native mobs this step.
	refreshMobPlayerSnapshot();
	// ===
	// fm: Share one active-object index across native-mob perception.
	refreshMobSpatialSnapshot();
	// ===
	// fm: Apply a fixed, fair quota to queued native-mob decisions.
	stepMobAlarms(dtime);
	return runMobDecisions();
	// ===
}

void ServerEnvironment::updateObjectPos(u16 id, v3f pos)
{
	m_mobs->objectMoved(id, v3opos_t(pos.X, pos.Y, pos.Z));
	m_ao_manager.updateObjectPos(id, pos);
}

void FmMobEnvironment::objectMoved(u16 id, const v3opos_t &pos)
{
	invalidateSpatialSnapshot();
	m_mob_population_index.updateActivePosition(id, pos);
}

void FmMobEnvironment::getAllActiveObjects(std::vector<ServerActiveObjectPtr> &objects)
{
	m_env.m_ao_manager.getAllObjects(objects);
}

void FmMobEnvironment::getObjectsInsideRadiusOpos(
		std::vector<ServerActiveObjectPtr> &objects, const v3opos_t &pos, float radius,
		const std::function<bool(const ServerActiveObjectPtr &obj)> &include_obj_cb)
{
	m_env.m_ao_manager.getObjectsInsideRadius(pos, radius, objects, include_obj_cb);
}

bool FmMobEnvironment::queueMobDecision(
		u16 object_id, const std::string &guid, u8 tier, bool wild)
{
	return m_mob_decision_queue.enqueue(object_id, guid, tier, wild, m_env.getGameTime());
}

bool FmMobEnvironment::prepareBlockActivation(MapBlock *block)
{
	const auto pos = block->getPos();
	const v3bpos_t block_pos(pos.X, pos.Y, pos.Z);
	if (!replayMobFoodTransfers(block)) {
		queueMobFoodTransferReplay(block_pos);
		return false;
	}
	m_food_transfer_replay_blocks.erase(block_pos);
	return true;
}

std::unique_ptr<ServerActiveObject> FmMobEnvironment::createMob(
		const v3opos_t &pos, const std::string &data)
{
	try {
		auto mob = std::make_unique<FmMobSAO>(
				&m_env, v3f(pos.X, pos.Y, pos.Z), data, FmMobSAO::StaticDataTag{});
		if (!mob->staticDataIsValid())
			return nullptr;
		return mob;
	} catch (const std::exception &) {
		return nullptr;
	}
}
