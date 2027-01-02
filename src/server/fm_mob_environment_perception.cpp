// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "serverenvironment.h"
#include "server/fm_mob_environment.h"
#include "server/fm_mob_player_footstep.h"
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

// fm: Capture player positions once before stepping active objects so native
// mobs share a stable snapshot instead of walking the player list individually.
void FmMobEnvironment::refreshMobPlayerSnapshot()
{
	std::vector<v3opos_t> positions;
	{
		const auto lock = m_env.m_players.lock_shared_rec();
		positions.reserve(m_env.m_players.size());
		for (RemotePlayer *player : m_env.m_players) {
			if (!player || player->getPeerId() == PEER_ID_INEXISTENT)
				continue;
			PlayerSAO *sao = player->getPlayerSAO();
			if (!sao || sao->isGone())
				continue;
			positions.push_back(sao->getBasePosition());
		}
	}
	m_mob_player_index.rebuild(std::move(positions));
}

// fm: Build one active-object snapshot before decisions, replacing a full
// active-object table scan on every mob perception refresh.
void FmMobEnvironment::refreshMobSpatialSnapshot()
{
	if (!m_mob_spatial_snapshot_dirty)
		return;
	const bool measure = tracestream;
	const u64 started_us = measure ? porting::getTimeUs() : 0;
	// Retain the scratch vector's allocation between rebuilds, but release all
	// shared references as soon as the index has captured weak object handles.
	m_mob_spatial_build_objects.clear();
	m_env.m_ao_manager.getAllObjects(m_mob_spatial_build_objects);
	const std::size_t object_count = m_mob_spatial_build_objects.size();
	m_mob_spatial_index.rebuild(m_mob_spatial_build_objects);
	m_mob_spatial_build_objects.clear();
	m_mob_spatial_snapshot_dirty = false;
	if (measure) {
		const u64 elapsed_us = porting::getTimeUs() - started_us;
		++m_mob_spatial_snapshot_window_count;
		m_mob_spatial_snapshot_window_us_total += elapsed_us;
		m_mob_spatial_snapshot_window_us_max =
				std::max(m_mob_spatial_snapshot_window_us_max, elapsed_us);
		m_mob_spatial_snapshot_window_objects_total += object_count;
		m_mob_spatial_snapshot_window_objects_max =
				std::max(m_mob_spatial_snapshot_window_objects_max, object_count);
	}
}
// ===

// fm: Keep alarm calls as bounded, short-lived species and position data;
// events never own SAOs.
void FmMobEnvironment::publishMobAlarm(const std::string &source_guid,
		const std::string &source_species, const std::string &source_faction,
		const std::vector<std::string> &source_groups, const v3opos_t &source_position,
		const v3opos_t &threat_position, float radius, float strength, float lifetime,
		bool footstep, const std::string &threat_guid)
{
	if (source_guid.empty() || source_guid.size() > 128 || !std::isfinite(radius) ||
			threat_guid.size() > 128 ||
			(!footstep && (source_species.empty() || source_species.size() > 128)) ||
			(!footstep && (source_faction.size() > 64 || source_groups.size() > 16 ||
								  std::any_of(source_groups.begin(), source_groups.end(),
										  [](const std::string &group) {
											  return group.size() > 64;
										  }))) ||
			radius <= 0.0f || radius > 64.0f * BS || !std::isfinite(strength) ||
			strength <= 0.0f || !std::isfinite(lifetime) || lifetime <= 0.0f)
		return;
	constexpr std::size_t max_events = 256;
	constexpr float max_lifetime = 10.0f;
	auto event = std::find_if(m_mob_alarm_events.begin(), m_mob_alarm_events.end(),
			[&](const FmMobAlarmEvent &entry) {
				return entry.source_guid == source_guid;
			});
	if (event == m_mob_alarm_events.end()) {
		if (m_mob_alarm_events.size() >= max_events) {
			event = std::min_element(m_mob_alarm_events.begin(), m_mob_alarm_events.end(),
					[](const FmMobAlarmEvent &a, const FmMobAlarmEvent &b) {
						return a.remaining < b.remaining;
					});
		} else {
			m_mob_alarm_events.emplace_back();
			event = std::prev(m_mob_alarm_events.end());
		}
	}
	event->source_guid = source_guid;
	event->source_species = source_species;
	event->source_faction = source_faction;
	event->source_groups = source_groups;
	event->threat_guid = threat_guid;
	event->source_position = source_position;
	event->threat_position = threat_position;
	event->radius = radius;
	event->strength = std::min(strength, 4.0f);
	event->remaining = std::min(lifetime, max_lifetime);
	event->lifetime = event->remaining;
	event->footstep = footstep;
}

void FmMobEnvironment::getMobAlarms(const v3opos_t &position, float hearing_radius,
		float minimum_strength, const std::vector<std::string> &hearing_species,
		const std::vector<std::string> &hearing_factions,
		const std::vector<std::string> &hearing_groups, float footstep_hearing_radius,
		float footstep_minimum_strength, std::vector<FmMobAlarmEvent> *events) const
{
	if (!events)
		return;
	events->clear();
	if ((!std::isfinite(hearing_radius) || hearing_radius <= 0.0f ||
				!std::isfinite(minimum_strength)) &&
			(!std::isfinite(footstep_hearing_radius) || footstep_hearing_radius <= 0.0f ||
					!std::isfinite(footstep_minimum_strength)))
		return;
	for (const auto &event : m_mob_alarm_events) {
		if (!event.footstep) {
			const bool has_filters = !hearing_species.empty() ||
									 !hearing_factions.empty() || !hearing_groups.empty();
			const bool matching_species =
					!hearing_species.empty() &&
					std::binary_search(hearing_species.begin(), hearing_species.end(),
							event.source_species);
			const bool matching_faction =
					!hearing_factions.empty() &&
					std::binary_search(hearing_factions.begin(), hearing_factions.end(),
							event.source_faction);
			bool matching_group = false;
			for (const auto &group : hearing_groups) {
				if (std::binary_search(event.source_groups.begin(),
							event.source_groups.end(), group)) {
					matching_group = true;
					break;
				}
			}
			if (has_filters && !matching_species && !matching_faction && !matching_group)
				continue;
		}
		const float receiver_radius =
				event.footstep ? footstep_hearing_radius : hearing_radius;
		const float threshold =
				event.footstep ? footstep_minimum_strength : minimum_strength;
		const float distance =
				static_cast<float>(event.source_position.getDistanceFrom(position));
		if (event.remaining <= 0.0f || !std::isfinite(receiver_radius) ||
				receiver_radius <= 0.0f ||
				distance > std::min(receiver_radius, event.radius))
			continue;
		const float strength = event.strength * event.remaining / event.lifetime;
		if (strength >= threshold) {
			auto audible = event;
			audible.strength = strength;
			events->push_back(std::move(audible));
		}
	}
}

void FmMobEnvironment::stepMobAlarms(float dtime)
{
	if (!std::isfinite(dtime) || dtime <= 0.0f)
		return;
	for (auto &event : m_mob_alarm_events)
		event.remaining = std::max(0.0f, event.remaining - dtime);
	std::erase_if(m_mob_alarm_events,
			[](const FmMobAlarmEvent &event) { return event.remaining <= 0.0f; });
}
// ===

// fm: Run previously queued native decisions before active-object stepping.
std::size_t FmMobEnvironment::runMobDecisions()
{
	const unsigned int configured = g_settings->getU16("fm_mob_decisions_per_step");
	const std::size_t limit = std::clamp<unsigned int>(configured, 1, 4096);
	const u32 now = m_env.getGameTime();
	const u32 age_seconds = std::clamp<u32>(
			g_settings->getU16("fm_mob_decision_queue_age_seconds"), 1, 600);
	return m_mob_decision_queue.process(
			limit, now, age_seconds, [this](const FmMobDecisionRequest &request) {
				auto *mob = dynamic_cast<FmMobSAO *>(
						m_env.getActiveObject(request.object_id));
				if (!mob || mob->getGUID() != request.guid)
					return;
				mob->runScheduledDecision();
			});
}

// fm: Aggregate per-mob SAO duration while the queue summary trace is enabled.
// ===

static v3bpos_t fmMobHeatBlockPos(const v3pos_t &position)
{
	auto block_coordinate = [](pos_t value) {
		pos_t block = value / MAP_BLOCKSIZE;
		if (value % MAP_BLOCKSIZE < 0)
			--block;
		return static_cast<bpos_t>(block);
	};
	return {block_coordinate(position.X), block_coordinate(position.Y),
			block_coordinate(position.Z)};
}

bool FmMobEnvironment::sampleMobHeat(const v3pos_t &position, float *heat)
{
	if (!heat)
		return false;
	const v3bpos_t block_pos = fmMobHeatBlockPos(position);
	const auto block = m_env.m_map->getBlock(block_pos, false, true);
	if (!block)
		return false;
	const uint64_t update_time = block->heat_last_update.load();
	const float heat_add = block->heat_add.load();
	const auto cached = m_mob_heat_samples.find(block_pos);
	if (update_time && cached != m_mob_heat_samples.end() &&
			cached->second.update_time == update_time &&
			cached->second.heat_add == heat_add) {
		*heat = cached->second.heat;
		return true;
	}
	const float sample = static_cast<float>(
			m_env.m_map->updateBlockHeat(&m_env, position, block.get(), nullptr, true));
	if (!block->heat_last_update.load())
		return false;
	if (m_mob_heat_samples.size() >= 2048)
		m_mob_heat_samples.clear();
	m_mob_heat_samples[block_pos] = {sample, static_cast<float>(block->heat_add.load()),
			block->heat_last_update.load()};
	*heat = sample;
	return true;
}

void fm_mob_player_footstep(ServerEnvironment &env, PlayerSAO &player,
		RemotePlayer &remote, const std::string &player_name, float &cooldown,
		float dtime)
{
	// fm: Let configured wildlife hear fast, grounded player movement through
	// the same short-lived event path used for animal alarm calls.
	cooldown = std::max(0.0f, cooldown - dtime);
	if (!player.isAttached() && player.getHP() > 0 && cooldown <= 0.0f) {
		const auto player_speed = remote.getSpeed();
		const v3opos_t speed(player_speed.X, player_speed.Y, player_speed.Z);
		const float horizontal_speed_sq = speed.X * speed.X + speed.Z * speed.Z;
		const float footstep_speed = 2.0f * BS;
		if (horizontal_speed_sq >= footstep_speed * footstep_speed && speed.Y > -BS &&
				speed.Y < BS) {
			const v3opos_t position = player.getBasePosition();
			const MapNode support = env.getMap().getNodeTry(
					oposToPos(position - v3opos_t(0.0f, 0.02f * BS, 0.0f), BS));
			if (support.getContent() != CONTENT_IGNORE &&
					env.getGameDef()->ndef()->get(support).walkable &&
					env.getGameDef()->ndef()->get(support).damage_per_second <= 0) {
				env.getMobEnvironment().publishMobAlarm("footstep/" + player_name, "", "",
						{}, position, position, 18.0f * BS, 1.0f, 0.8f, true);
				cooldown = 0.45f;
			}
		}
	}
	// ===
}
