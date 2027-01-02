// Freeminer mob SAO shared implementation details.
#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao.h"
#include "server/fm_mob_limits.h"
#include "server/fm_mob_brain.h"
#include "server/fm_mob_level.h"
#include "server/fm_mob_path.h"
#include "server/fm_mob_trace.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <exception>
#include <functional>
#include <iterator>
#include <limits>
#include <queue>
#include <sstream>
#include <unordered_map>
#include <vector>

#include "collision.h"
#include "constants.h"
#include "contrib/itemsao.h"
#include "gamedef.h"
#include "inventory.h"
#include "itemgroup.h"
#include "log.h"
#include "map.h"
#include "mapblock.h"
#include "nodedef.h"
#include "player.h"
#include "remoteplayer.h"
#include "server/player_sao.h"
#include "servermap.h"
#include "serverenvironment.h"
#include "scripting_server.h"
#include "settings.h"
#include "staticobject.h"
#include "tool.h"
#include "util/numeric.h"
#include "util/serialize.h"

namespace fm_mob_sao_detail
{

class FmMobPhaseTimer
{
public:
	FmMobPhaseTimer(ServerEnvironment *env, FmMobTimingPhase phase) :
			m_env(env), m_phase(phase), m_enabled(static_cast<bool>(tracestream))
	{
		if (m_enabled)
			m_started = std::chrono::steady_clock::now();
	}
	void setSerializedBytes(std::uint64_t bytes) { m_serialized_bytes = bytes; }
	~FmMobPhaseTimer()
	{
		if (!m_enabled)
			return;
		const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
				std::chrono::steady_clock::now() - m_started);
		m_env->getMobEnvironment().recordMobSaoPhaseTiming(
				m_phase, static_cast<std::uint64_t>(elapsed.count()), m_serialized_bytes);
	}

private:
	ServerEnvironment *m_env;
	FmMobTimingPhase m_phase;
	bool m_enabled;
	std::uint64_t m_serialized_bytes = 0;
	std::chrono::steady_clock::time_point m_started;
};

constexpr u8 FM_MOB_STATE_VERSION = 34;
constexpr std::size_t FM_MOB_MAX_LEGACY_SOURCE_GUID = 128;
constexpr float FM_MOB_LAST_PREY_MEMORY_SECONDS = 10.0f;
constexpr std::size_t FM_MOB_MAX_LUA_STATE = 16384;
constexpr std::size_t FM_MOB_MAX_WIELDED_STATE = 4096;
constexpr std::size_t FM_MOB_MAX_ATTACKER_MEMORIES = 4;
constexpr std::size_t FM_MOB_MAX_ATTACKER_IDENTITY = 128;
constexpr std::size_t FM_MOB_MAX_FAILED_FOOD_MEMORIES = 16;
constexpr std::size_t FM_MOB_MAX_FAILED_FOOD_GUID = 128;
constexpr float FM_MOB_FAILED_FOOD_MEMORY_SECONDS = 8.0f;
constexpr std::size_t FM_MOB_MAX_HAZARD_SOURCE = 128;
constexpr std::size_t FM_MOB_MAX_CARRIED_FOOD = 4096;
constexpr std::size_t FM_MOB_MAX_FOOD_RECEIPTS = 32;
constexpr std::size_t FM_MOB_MAX_BIRTH_RECEIPTS = 64;
constexpr std::size_t FM_MOB_MAX_STATIC_EXTRA =
		16000 + FM_MOB_MAX_LEGACY_SOURCE_GUID + sizeof(u16);
constexpr u32 FM_MOB_WILD_MIN_AGE_MS = 1800000;
constexpr float FM_MOB_WILD_DESPAWN_DISTANCE = 96.0f * BS;
// fm:
constexpr float FM_MOB_WILD_DESPAWN_HYSTERESIS = 8.0f * BS;
// ===
constexpr u32 FM_MOB_WILD_DESPAWN_GRACE_MS = 120000;
constexpr std::size_t FM_MOB_MAX_PERCEPTION_CANDIDATES = 128;
constexpr float FM_MOB_HAZARD_SNAPSHOT_INTERVAL = 2.0f;
constexpr pos_t FM_MOB_WATER_DEPTH_SAMPLE_NODES = 48;

inline unsigned int mobMaxJumpNodes(float jump_height)
{
	return static_cast<unsigned int>(std::clamp(
			static_cast<int>(std::floor(std::clamp(jump_height, 0.0f, 4.0f))), 0, 4));
}

inline std::uint64_t makeMobBirthIdentity(std::uint64_t world_seed,
		const std::string &first_guid, u32 first_birth_count,
		const std::string &second_guid, u32 second_birth_count)
{
	std::array<std::pair<std::string, u32>, 2> parents = {
			{{first_guid, first_birth_count}, {second_guid, second_birth_count}}};
	std::sort(parents.begin(), parents.end(),
			[](const auto &a, const auto &b) { return a.first < b.first; });
	const std::uint64_t sequence =
			(std::uint64_t(parents[0].second) << 32) | parents[1].second;
	std::uint64_t identity = fm_mob_genome::mix(
			world_seed ^ sequence ^ fm_mob_genome::hashString(parents[0].first) ^
			fm_mob_genome::mix(fm_mob_genome::hashString(parents[1].first)) ^
			0x4249525448494431ULL);
	return identity ? identity : 1;
}

inline u32 nextMobBirthCount(u32 count)
{
	return count == std::numeric_limits<u32>::max() ? 1 : count + 1;
}

inline u32 hashGuid(const std::string &guid)
{
	u32 hash = 2166136261u;
	for (unsigned char value : guid) {
		hash ^= value;
		hash *= 16777619u;
	}
	return hash ? hash : 1;
}

inline v3bpos_t nodeBlockPos(const v3pos_t &pos)
{
	auto coordinate = [](pos_t value) {
		pos_t quotient = value / MAP_BLOCKSIZE;
		if (value % MAP_BLOCKSIZE < 0)
			--quotient;
		return static_cast<bpos_t>(quotient);
	};
	return {coordinate(pos.X), coordinate(pos.Y), coordinate(pos.Z)};
}

inline bool mobHasAnyGroup(
		const std::string &value, const std::vector<std::string> &wanted)
{
	return !value.empty() &&
		   std::find(wanted.begin(), wanted.end(), value) != wanted.end();
}

inline bool mobHasAnyGroup(
		const std::vector<std::string> &values, const std::vector<std::string> &wanted)
{
	return std::any_of(wanted.begin(), wanted.end(), [&](const std::string &group) {
		return std::find(values.begin(), values.end(), group) != values.end();
	});
}

inline std::string mobMemoryIdentity(ServerActiveObject *object)
{
	if (!object)
		return {};
	if (object->getType() == ACTIVEOBJECT_TYPE_PLAYER) {
		auto *player_sao = dynamic_cast<PlayerSAO *>(object);
		RemotePlayer *player = player_sao ? player_sao->getPlayer() : nullptr;
		if (!player || player->getName().empty())
			return {};
		return "player/" + player->getName();
	}
	if (object->getType() != ACTIVEOBJECT_TYPE_FM_MOB &&
			object->getType() != ACTIVEOBJECT_TYPE_LUAENTITY)
		return {};
	const std::string guid = object->getGUID();
	return guid.empty() ? std::string() : "object/" + guid;
}

inline bool mobIsShallowGroundWater(Map &map, const v3pos_t &pos, const MapNode &node,
		const ContentFeatures &features)
{
	const NodeDefManager *ndef = map.getNodeDefManager();
	if (features.liquid_type == LIQUID_NONE || features.walkable ||
			features.damage_per_second > 0 ||
			itemgroup_get(features.groups, "water") <= 0 ||
			itemgroup_get(features.groups, "lava") > 0 || node.getLevel(ndef) == 0 ||
			node.getLevel(ndef) > 8)
		return false;
	const MapNode below = map.getNodeTry(pos + v3pos_t(0, -1, 0));
	const MapNode above = map.getNodeTry(pos + v3pos_t(0, 1, 0));
	const ContentFeatures &floor = ndef->get(below);
	const ContentFeatures &head = ndef->get(above);
	return below.getContent() != CONTENT_IGNORE && above.getContent() != CONTENT_IGNORE &&
		   floor.walkable && floor.liquid_type == LIQUID_NONE &&
		   floor.damage_per_second <= 0 && head.liquid_type == LIQUID_NONE;
}

inline bool mobHasSupport(Map &map, const v3opos_t &point)
{
	const v3opos_t sample_point = point - v3opos_t(0, 0.02f * BS, 0);
	const v3pos_t center = oposToPos(sample_point, BS);
	const NodeDefManager *ndef = map.getNodeDefManager();
	const float tolerance = 0.08f * BS;
	// Rounding a floating foot position to one voxel before checking support
	// loses the floor beneath a raised body. Check the floor boxes in the three
	// closest vertical candidate cells, without changing the measured foot point.
	for (pos_t offset = -1; offset <= 1; ++offset) {
		const v3pos_t pos = center + v3pos_t(0, offset, 0);
		const MapNode node = map.getNodeTry(pos);
		const ContentFeatures &features = ndef->get(node);
		if (node.getContent() != CONTENT_IGNORE &&
				mobIsShallowGroundWater(map, pos, node, features))
			return true;
		if (node.getContent() == CONTENT_IGNORE || !features.walkable ||
				features.damage_per_second > 0)
			continue;
		u8 neighbors = 0;
		if (features.drawtype == NDT_NODEBOX &&
				features.node_box.type == NODEBOX_CONNECTED) {
			const v3pos_t offsets[] = {
					{0, 1, 0}, {0, -1, 0}, {0, 0, -1}, {-1, 0, 0}, {0, 0, 1}, {1, 0, 0}};
			bool available = true;
			for (u8 i = 0; i < 6; ++i) {
				const MapNode neighbor = map.getNodeTry(pos + offsets[i]);
				if (neighbor.getContent() == CONTENT_IGNORE) {
					available = false;
					break;
				}
				const u8 bit = 1u << i;
				if (ndef->nodeboxConnects(node, neighbor, bit))
					neighbors |= bit;
			}
			if (!available)
				continue;
		}
		std::vector<aabb3f> boxes;
		node.getCollisionBoxes(ndef, &boxes, neighbors);
		const v3opos_t relative = sample_point - intToFloat(pos, BS);
		for (const aabb3f &box : boxes) {
			if (relative.X >= box.MinEdge.X && relative.X <= box.MaxEdge.X &&
					relative.Z >= box.MinEdge.Z && relative.Z <= box.MaxEdge.Z &&
					relative.Y >= box.MaxEdge.Y - tolerance &&
					relative.Y <= box.MaxEdge.Y + tolerance)
				return true;
		}
	}
	return false;
}

// Resolve a supported base position from collision-box floors. The input is a
// cell-corner body base used during path choice, not a ground contact point.
inline bool mobFindStandingHeight(Map &map, const v3opos_t &body_position,
		const aabb3f &box, pos_t floor_y, v3opos_t *result)
{
	const float margin = 0.02f * BS;
	const NodeDefManager *ndef = map.getNodeDefManager();
	const opos_t center_y = static_cast<opos_t>(floor_y) * BS;
	bool found = false;
	v3opos_t adjusted = body_position;
	adjusted.Y = center_y - box.MinEdge.Y * BS;
	const opos_t min_x = body_position.X + box.MinEdge.X * BS + margin;
	const opos_t max_x = body_position.X + box.MaxEdge.X * BS - margin;
	const opos_t min_z = body_position.Z + box.MinEdge.Z * BS + margin;
	const opos_t max_z = body_position.Z + box.MaxEdge.Z * BS - margin;
	const v3pos_t low = oposToPos(v3opos_t(min_x, center_y, min_z), BS);
	const v3pos_t high = oposToPos(v3opos_t(max_x, center_y, max_z), BS);
	for (pos_t x = low.X; x <= high.X; ++x)
		for (pos_t z = low.Z; z <= high.Z; ++z) {
			const v3pos_t pos(x, floor_y, z);
			const MapNode node = map.getNodeTry(pos);
			const ContentFeatures &features = ndef->get(node);
			if (node.getContent() == CONTENT_IGNORE || !features.walkable ||
					features.damage_per_second > 0)
				return false;
			std::vector<aabb3f> boxes;
			node.getCollisionBoxes(ndef, &boxes);
			for (const aabb3f &floor_box : boxes)
				for (opos_t foot_x : {min_x, max_x})
					for (opos_t foot_z : {min_z, max_z}) {
						const v3opos_t relative =
								v3opos_t(foot_x, center_y, foot_z) - intToFloat(pos, BS);
						if (relative.X < floor_box.MinEdge.X ||
								relative.X > floor_box.MaxEdge.X ||
								relative.Z < floor_box.MinEdge.Z ||
								relative.Z > floor_box.MaxEdge.Z)
							continue;
						const opos_t top = intToFloat(pos, BS).Y + floor_box.MaxEdge.Y;
						adjusted.Y = std::max(adjusted.Y, top - box.MinEdge.Y * BS);
						found = true;
					}
		}
	if (!found)
		return false;
	adjusted.Y += margin;
	*result = adjusted;
	return true;
}

} // namespace fm_mob_sao_detail
