// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_food.h"
#include "server/fm_mob_decision_queue.h"
#include "server/fm_mob_player_index.h"
#include "server/fm_mob_population_index.h"
#include "server/fm_mob_spatial_index.h"
#include "server/fm_mob_tier_settings.h"
#include "server/fm_mob_reproduction.h"
#include "server/fm_mob_worker.h"
#include "server/fm_mob_timing.h"
#include "util/unordered_map_hash.h"
#include <deque>
#include <set>
#include <unordered_set>

struct FmMobAlarmEvent
{
	std::string source_guid;
	std::string source_species;
	std::string source_faction;
	std::vector<std::string> source_groups;
	std::string threat_guid;
	v3opos_t source_position;
	v3opos_t threat_position;
	float radius = 0.0f;
	float strength = 0.0f;
	float remaining = 0.0f;
	float lifetime = 0.0f;
	bool footstep = false;
};

class ServerEnvironment;
class FmMobSAO;
class MapBlock;
struct StaticObject;
struct MapNode;

class FmMobEnvironment
{
public:
	explicit FmMobEnvironment(ServerEnvironment &env) : m_env(env) {}
	// fm:
	FmMobPopulationIndex &getMobPopulationIndex() { return m_mob_population_index; }
	const FmMobTierSettings &getMobTierSettings() const { return m_mob_tier_settings; }
	// ===

	// fm:
	void getAllActiveObjects(std::vector<ServerActiveObjectPtr> &objects);
	void refreshMobPlayerSnapshot();
	void refreshMobSpatialSnapshot();
	void getMobPerceptionObjects(const v3opos_t &position, float radius,
			std::size_t limit, std::vector<ServerActiveObjectPtr> *objects,
			bool native_mobs_only = false)
	{
		m_mob_spatial_index.getNearest(
				position, radius, limit, objects, native_mobs_only);
	}
	float getNearestMobPlayerDistance(const v3opos_t &position) const
	{
		return m_mob_player_index.nearestDistance(position);
	}
	bool sampleMobHeat(const v3pos_t &position, float *heat);
	bool queueMobDecision(u16 object_id, const std::string &guid, u8 tier, bool wild);
	void promoteMobDecision(u16 object_id, const std::string &guid)
	{
		m_mob_decision_queue.promote(object_id, guid);
	}
	// fm: Release queued capacity when an identified mob unloads or is removed.
	void cancelMobDecision(u16 object_id, const std::string &guid)
	{
		m_mob_decision_queue.cancel(object_id, guid);
	}
	// ===
	std::size_t runMobDecisions();
	// fm: Collect per-active-mob step cost for the periodic throughput summary.
	void recordMobSaoStepTiming(std::uint64_t elapsed_us);
	void recordMobSaoPhaseTiming(FmMobTimingPhase phase, std::uint64_t elapsed_us,
			std::uint64_t serialized_bytes = 0);
	// ===
	void traceMobQueuePressure(
			float dtime, std::size_t decisions_processed, std::uint64_t step_time_us);
	std::size_t getMobDecisionQueueSize() const { return m_mob_decision_queue.size(); }
	unsigned int getMobPathBudgetRemaining() const { return m_mob_path_budget; }
	bool takeMobPathBudget()
	{
		if (!m_mob_path_budget)
			return false;
		--m_mob_path_budget;
		return true;
	}
	FmMobWorkerPool &getMobWorkerPool() { return *m_mob_workers; }
	// fm: Lua task route requests are bounded and cancel worker searches on expiry.
	std::uint64_t submitLuaMobGroundRouteCosts(const v3pos_t &start,
			const std::vector<v3pos_t> &targets, unsigned int max_jump,
			unsigned int max_drop);
	enum class LuaMobRoutePoll : unsigned char
	{
		Pending,
		Ready,
		Partial,
		Stale,
		Missing,
		Failed
	};
	LuaMobRoutePoll pollLuaMobGroundRouteCosts(
			std::uint64_t request, std::vector<std::int64_t> *costs);
	bool cancelLuaMobGroundRouteCosts(std::uint64_t request);
	// ===
	bool queueMobBirth(FmMobBirthRequest request);
	void cancelMobBirth(const std::array<std::string, 2> &parents);
	bool reserveMobFood(const std::string &food, const std::string &owner, float ttl);
	bool isMobFoodReserved(const std::string &food, const std::string &owner) const;
	void releaseMobFood(const std::string &food, const std::string &owner);
	void stepMobFoodClaims(float dtime);
	// fm: Carry the threat identity through transient alarm publication so
	// ally defense can revalidate the exact active attacker.
	void publishMobAlarm(const std::string &source_guid,
			const std::string &source_species, const std::string &source_faction,
			const std::vector<std::string> &source_groups,
			const v3opos_t &source_position, const v3opos_t &threat_position,
			float radius, float strength, float lifetime, bool footstep = false,
			const std::string &threat_guid = {});
	// ===
	void getMobAlarms(const v3opos_t &position, float hearing_radius,
			float minimum_strength, const std::vector<std::string> &hearing_species,
			const std::vector<std::string> &hearing_factions,
			const std::vector<std::string> &hearing_groups, float footstep_hearing_radius,
			float footstep_minimum_strength, std::vector<FmMobAlarmEvent> *events) const;
	void stepMobAlarms(float dtime);
	// ===

	// fm: Keep Freeminer native object queries in object-position precision.
	void getObjectsInsideRadiusOpos(std::vector<ServerActiveObjectPtr> &objects,
			const v3opos_t &pos, float radius,
			const std::function<bool(const ServerActiveObjectPtr &obj)> &include_obj_cb);
	// ===

	// fm:
	// Treat storage exceptions during journaled mob transactions as retryable.
	bool saveMobMapBlock(MapBlock *block);
	// ===
	// fm:
	// Refresh the persisted static snapshot after an active object changes state.
	void syncActiveObjectStaticState(ServerActiveObject *object);
	// Save two related active-object snapshots together when they share a block.
	// Different-block records are saved sequentially and are not crash-atomic.
	bool checkpointActiveObjectPair(
			ServerActiveObject *first, ServerActiveObject *second);
	// fm:
	// Persist and reconcile exact post-transfer snapshots for food ownership changes.
	std::uint64_t prepareMobFoodTransferPair(ServerActiveObject *first,
			ServerActiveObject *second, bool second_is_new = false);
	// fm:
	void queueMobFoodTransferReplay(const v3bpos_t &block_pos);
	// ===
	bool finishMobFoodTransferPair(std::uint64_t transfer_id, ServerActiveObject *first,
			ServerActiveObject *second);
	void deferMobFoodTransferAteCallback(
			std::uint64_t transfer_id, FmMobSAO *mob, const std::string &food_name);
	bool isMobFoodTransferCommitPending(const std::string &guid) const;
	// Restore and clear a prepared transfer only while its pre-transfer snapshots
	// still match the live participants. In-session failed commits retry forward.
	bool abortMobFoodTransferPair(std::uint64_t transfer_id, ServerActiveObject *first,
			const std::string &second_guid);
	bool checkpointMobFoodTransferPair(
			ServerActiveObject *first, ServerActiveObject *second);
	bool replayMobFoodTransfers(MapBlock *block);
	// fm:
	// Journal node-food mutations together with a persistent mob's pre-bite state.
	std::uint64_t prepareMobNodeFoodMutation(FmMobSAO *mob, const v3pos_t &node_pos,
			const MapNode &node, const MapNode &replacement);
	bool finishMobNodeFoodMutation(std::uint64_t transaction_id, FmMobSAO *mob);
	// ===
	// ===

	// fm:
	void initializeMobEnvironment();
	void shutdownMobEnvironment();
	void clearMobEnvironmentSnapshots();
	std::size_t beginMobStep(float dtime);
	// Retry a small number of blocks whose paired food transfer waits on an active object.
	void retryMobFoodTransferActivations();
	// Retry prepared births after their other parent block becomes active.
	void queueMobBirthReplay(const v3bpos_t &block_pos);
	void retryMobBirthActivations(float dtime);
	bool retryStoredNativeMobActivations(MapBlock *block);
	// ===

	// fm:
	// Reconcile prepared native mob births after static activation.
	void replayMobBirths(MapBlock *block);
	void reconcileMobBirthDeferrals(MapBlock *mob_block);
	bool requestMobBirthReplay(const v3bpos_t &block_pos);
	// ===

	// fm: Commit staged births outside active-object iteration.
	void commitMobBirths();
	// ===

	void objectMoved(u16 id, const v3opos_t &pos);
	void invalidateSpatialSnapshot() { m_mob_spatial_snapshot_dirty = true; }
	bool retainInvalidStoredMob(MapBlock *block, const StaticObject &stored,
			std::vector<StaticObject> &retained);
	bool shouldLogStaticActivationFailure(const StaticObject &stored);
	void retainUnregisteredMob(MapBlock *block, const StaticObject &stored,
			std::vector<StaticObject> &retained);
	void finishBlockActivation(
			MapBlock *block, const std::vector<StaticObject> &retained);
	bool prepareBlockActivation(MapBlock *block);
	std::unique_ptr<ServerActiveObject> createMob(
			const v3opos_t &pos, const std::string &data);

private:
	static bool shouldLogFmMobActivationFailure(const StaticObject &object);
	static bool validStoredMobPosition(const StaticObject &stored);
	ServerEnvironment &m_env;
	struct FmMobFoodTransferCommitRetry
	{
		std::array<u16, 2> object_ids{};
		std::array<std::string, 2> object_guids;
		u16 eat_callback_object_id = 0;
		std::string eat_callback_guid;
		std::string eat_callback_food;
	};
	std::unordered_map<std::uint64_t, FmMobFoodTransferCommitRetry>
			m_food_transfer_commit_retries;
	std::unordered_set<std::string> m_food_transfer_commit_guids;
	std::deque<v3bpos_t> m_food_transfer_replay_queue;
	std::set<v3bpos_t> m_food_transfer_replay_blocks;
	std::deque<v3bpos_t> m_mob_birth_replay_queue;
	std::set<v3bpos_t> m_mob_birth_replay_blocks;
	// Avoid retrying persistently invalid saved records every second forever.
	struct FmMobActivationRetryState
	{
		unsigned int failures = 0;
		float elapsed = 0.0f;
	};
	unordered_map_v3bpos<FmMobActivationRetryState> m_mob_activation_retry_state;
	float m_mob_birth_replay_elapsed = 0.0f;
	// ===
	// fm: Per-step native mob budgets, timing, and spatial snapshot telemetry.
	unsigned int m_mob_path_budget = 0;
	float m_mob_queue_trace_timer = 0.0f;
	std::array<std::uint64_t, 128> m_mob_step_time_samples{};
	std::size_t m_mob_step_time_sample_count = 0;
	std::size_t m_mob_step_time_sample_next = 0;
	std::array<std::uint64_t, 128> m_mob_sao_step_time_samples{};
	std::size_t m_mob_sao_step_time_sample_count = 0;
	std::size_t m_mob_sao_step_time_sample_next = 0;
	std::uint64_t m_mob_sao_step_count = 0;
	std::uint64_t m_mob_sao_step_total_us = 0;
	std::uint64_t m_mob_sao_step_max_us = 0;
	std::array<FmMobTimingWindow, static_cast<std::size_t>(FmMobTimingPhase::Count)>
			m_mob_sao_phase_timing{};
	std::uint64_t m_mob_spatial_snapshot_window_count = 0;
	std::uint64_t m_mob_spatial_snapshot_window_us_total = 0;
	std::uint64_t m_mob_spatial_snapshot_window_us_max = 0;
	std::uint64_t m_mob_spatial_snapshot_window_objects_total = 0;
	std::size_t m_mob_spatial_snapshot_window_objects_max = 0;
	bool m_mob_spatial_snapshot_dirty = true;
	// ===
	// fm: Shared player-position snapshot for native-mob distance tiers.
	FmMobPlayerIndex m_mob_player_index;
	// ===
	// fm: Shared active-object spatial snapshot for native-mob perception.
	FmMobSpatialIndex m_mob_spatial_index;
	std::vector<ServerActiveObjectPtr> m_mob_spatial_build_objects;
	// ===
	// fm: Cached stored native-mob counts used by admission checks.
	FmMobPopulationIndex m_mob_population_index;
	// ===
	// fm: Cache tier settings once and refresh them through setting callbacks.
	FmMobTierSettings m_mob_tier_settings;
	// ===
	// fm: Bounded and fair server-thread native-mob decision queue.
	FmMobDecisionQueue m_mob_decision_queue;
	// ===
	// fm: Short-lived species and position alarm events shared by nearby mobs.
	std::vector<FmMobAlarmEvent> m_mob_alarm_events;
	// ===
	// fm: Shared loaded-mapblock heat samples for native-mob behavior.
	struct FmMobHeatSample
	{
		float heat = 0.0f;
		float heat_add = 0.0f;
		uint64_t update_time = 0;
	};
	unordered_map_v3bpos<FmMobHeatSample> m_mob_heat_samples;
	// ===
	std::unordered_map<std::string, FmMobFoodClaim> m_mob_food_claims;
	std::vector<FmMobBirthRequest> m_pending_mob_births;
	std::unique_ptr<FmMobWorkerPool> m_mob_workers;
	std::uint64_t m_next_lua_mob_route_request = 1;
	struct LuaMobRouteRequest
	{
		std::chrono::steady_clock::time_point submitted;
		std::shared_ptr<std::atomic_bool> cancel;
		std::future<FmMobPathCostResult> future;
		std::vector<v3pos_t> targets;
		std::vector<FmMobPathBlockRevision> revisions;
	};
	std::unordered_map<std::uint64_t, LuaMobRouteRequest> m_lua_mob_route_requests;
	// ===
};
