#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

void FmMobSAO::clearRetaliation()
{
	m_retaliation_target_id = 0;
	m_retaliation_target_guid.clear();
	m_retaliation_remaining = 0.0f;
}

void FmMobSAO::rememberAttacker(ServerActiveObject *attacker, float damage)
{
	if (m_definition->attacker_memory_seconds <= 0.0f || !attacker || attacker->isGone())
		return;
	const std::string identity = attackerMemoryIdentity(attacker);
	if (identity.empty() || identity.size() > FM_MOB_MAX_ATTACKER_IDENTITY)
		return;
	const v3pos_t position = oposToPos(attacker->getBasePosition(), BS);
	const float damage_fraction =
			m_prop.hp_max > 0 ? std::clamp(damage / m_prop.hp_max, 0.0f, 1.0f) : 0.0f;
	const float added_severity = damage > 0.0f ? std::max(0.5f, damage_fraction) : 0.25f;
	auto memory = std::find_if(m_attacker_memories.begin(), m_attacker_memories.end(),
			[&](const AttackerMemory &entry) { return entry.identity == identity; });
	if (memory == m_attacker_memories.end()) {
		if (m_attacker_memories.size() >= FM_MOB_MAX_ATTACKER_MEMORIES) {
			memory = std::min_element(m_attacker_memories.begin(),
					m_attacker_memories.end(),
					[](const AttackerMemory &a, const AttackerMemory &b) {
						return a.severity * a.remaining < b.severity * b.remaining;
					});
			*memory = {};
		} else {
			m_attacker_memories.emplace_back();
			memory = std::prev(m_attacker_memories.end());
		}
		memory->identity = identity;
	}
	memory->last_position = position;
	memory->severity = std::min(4.0f, memory->severity + added_severity);
	memory->remaining = m_definition->attacker_memory_seconds;
}

float FmMobSAO::rememberedAttackerSeverity(ServerActiveObject *attacker)
{
	if (m_attacker_memories.empty())
		return 0.0f;
	const std::string identity = attackerMemoryIdentity(attacker);
	if (identity.empty())
		return 0.0f;
	auto memory = std::find_if(m_attacker_memories.begin(), m_attacker_memories.end(),
			[&](const AttackerMemory &entry) {
				return entry.identity == identity && entry.remaining > 0.0f &&
					   entry.severity > 0.0f;
			});
	if (memory == m_attacker_memories.end())
		return 0.0f;
	memory->last_position = oposToPos(attacker->getBasePosition(), BS);
	return memory->severity;
}

std::string FmMobSAO::attackerMemoryIdentity(ServerActiveObject *attacker)
{
	std::string identity = mobMemoryIdentity(attacker);
	if (identity.empty() || !attacker ||
			attacker->getType() != ACTIVEOBJECT_TYPE_LUAENTITY)
		return identity;
	const std::string owner =
			m_env->getScriptIface()->fm_mob_LuaEntityOwner(attacker->getId());
	return owner.empty() ? identity : "player/" + owner;
}

bool FmMobSAO::hasRecentPlayerAttacker(const std::string &player_name) const
{
	if (player_name.empty() || player_name.size() > 64)
		return false;
	const std::string identity = "player/" + player_name;
	return std::any_of(m_attacker_memories.begin(), m_attacker_memories.end(),
			[&](const AttackerMemory &memory) {
				return memory.identity == identity && memory.remaining > 0.0f &&
					   memory.severity > 0.0f;
			});
}

void FmMobSAO::rememberHazard(
		const v3pos_t &position, const std::string &source, float damage)
{
	if (m_definition->hazard_memory_seconds <= 0.0f || source.empty() ||
			source.size() > FM_MOB_MAX_HAZARD_SOURCE || !std::isfinite(damage) ||
			damage <= 0.0f || position.X < -fm_mob_limits::max_position_nodes ||
			position.X > fm_mob_limits::max_position_nodes ||
			position.Y < -fm_mob_limits::max_position_nodes ||
			position.Y > fm_mob_limits::max_position_nodes ||
			position.Z < -fm_mob_limits::max_position_nodes ||
			position.Z > fm_mob_limits::max_position_nodes)
		return;
	const bool same_hazard =
			m_hazard_memory.source == source &&
			m_hazard_memory.position.getDistanceFrom(position) <=
					std::max(1.0f, m_definition->hazard_memory_radius) * 2.0f;
	const float added_severity =
			m_prop.hp_max > 0 ? std::clamp(damage / m_prop.hp_max, 0.1f, 1.0f) : 0.1f;
	if (!same_hazard)
		m_hazard_memory = {};
	m_hazard_memory.source = source;
	m_hazard_memory.position = position;
	m_hazard_memory.severity = std::min(4.0f, m_hazard_memory.severity + added_severity);
	m_hazard_memory.remaining = m_definition->hazard_memory_seconds;
}

void FmMobSAO::updateAttackerMemories(float elapsed)
{
	if (elapsed <= 0.0f ||
			(m_attacker_memories.empty() && m_hazard_memory.remaining <= 0.0f))
		return;
	for (auto &memory : m_attacker_memories) {
		const float previous_remaining = memory.remaining;
		memory.remaining = std::max(0.0f, memory.remaining - elapsed);
		if (previous_remaining > 0.0f)
			memory.severity *= memory.remaining / previous_remaining;
	}
	std::erase_if(m_attacker_memories, [](const AttackerMemory &memory) {
		return memory.remaining <= 0.0f || memory.severity <= 0.0f;
	});
	const float previous_hazard_remaining = m_hazard_memory.remaining;
	m_hazard_memory.remaining = std::max(0.0f, m_hazard_memory.remaining - elapsed);
	if (previous_hazard_remaining > 0.0f)
		m_hazard_memory.severity *= m_hazard_memory.remaining / previous_hazard_remaining;
	if (m_hazard_memory.remaining <= 0.0f || m_hazard_memory.severity <= 0.0f)
		m_hazard_memory = {};
}

void FmMobSAO::cancelHunt(bool remember, const char *reason)
{
	const bool had_target = m_hunt_target_id != 0;
	if (had_target && isLogSelected(FmMobTraceFamily::Combat) && tracestream)
		tracestream << "[fm_mob] event=hunt_target_cleared species=" << m_init_name
					<< " id=" << m_id << " hunt_seq=" << m_hunt_trace_sequence
					<< " target_id=" << m_hunt_target_id
					<< " reason=" << (reason ? reason : "cancelled") << std::endl;
	if (remember && m_hunt_target_id) {
		if (m_failed_hunts.size() >= 16)
			m_failed_hunts.erase(m_failed_hunts.begin());
		m_failed_hunts.emplace_back(m_hunt_target_guid, 10.0f);
		const bool investigate =
				reason && (std::strcmp(reason, "target_invalid") == 0 ||
								  std::strcmp(reason, "route_failed") == 0);
		if (investigate && !m_hunt_target_was_player &&
				m_hunt_target_last_position_valid) {
			m_last_prey_memory_position = m_hunt_target_last_position;
			m_last_prey_memory_remaining = FM_MOB_LAST_PREY_MEMORY_SECONDS;
			m_has_last_prey_memory = true;
			if (isLogSelected(FmMobTraceFamily::Combat) && tracestream)
				tracestream << "[fm_mob] event=prey_memory state=recorded species="
							<< m_init_name << " id=" << m_id
							<< " hunt_seq=" << m_hunt_trace_sequence
							<< " pos=" << m_last_prey_memory_position.X << ','
							<< m_last_prey_memory_position.Y << ','
							<< m_last_prey_memory_position.Z
							<< " seconds=" << m_last_prey_memory_remaining << std::endl;
		}
	}
	m_hunt_target_last_position_valid = false;
	m_hunt_target_was_player = false;
	m_hunt_target_id = 0;
	m_hunt_target_guid.clear();
	m_hunt_remaining = 0.0f;
	m_hunt_warning_remaining = 0.0f;
	m_hunt_route_failed = false;
	m_hunt_shore_ground_leg = false;
	m_hunt_shore_has_bank = false;
	m_hunt_shore_has_water_approach = false;
	if (had_target)
		m_path.clear();
}

bool FmMobSAO::isWithinHuntTime() const
{
	if (m_definition->hunt_time_min < 0.0f || m_definition->hunt_time_max < 0.0f)
		return true;
	const float time = static_cast<float>(m_env->getTimeOfDay() % 24000) / 24000.0f;
	if (m_definition->hunt_time_min <= m_definition->hunt_time_max)
		return time >= m_definition->hunt_time_min && time < m_definition->hunt_time_max;
	return time >= m_definition->hunt_time_min || time < m_definition->hunt_time_max;
}

bool FmMobSAO::isWithinActivityTime() const
{
	if (!m_definition->activity_time_enabled)
		return true;
	const s32 variation = static_cast<s32>(m_definition->activity_time_variation);
	const s32 offset = variation > 0
							   ? static_cast<s32>(hashGuid(getGUID()) %
												  (static_cast<u32>(variation) * 2 + 1)) -
										 variation
							   : 0;
	auto shift_time = [offset](float configured) {
		return static_cast<u32>((static_cast<s32>(configured) + offset + 24000) % 24000);
	};
	const u32 start = shift_time(m_definition->activity_time_start);
	const u32 end = shift_time(m_definition->activity_time_end);
	const u32 time = m_env->getTimeOfDay() % 24000;
	if (start == end)
		return false;
	return start < end ? time >= start && time < end : time >= start || time < end;
}

bool FmMobSAO::startTaskMovement(const v3opos_t &target, float reach)
{
	if (isGone() || m_definition->behavior != "npc" ||
			m_task_movement_status == "moving" || !std::isfinite(reach) ||
			reach < 0.25f || reach > 3.0f)
		return false;
	m_task_target = target;
	m_task_reach = reach;
	m_task_best_distance = std::numeric_limits<float>::max();
	m_task_stalled = 0.0f;
	m_task_escape_retry = 0.0f;
	// A cheap read-only footprint check distinguishes unsupported ledge contacts
	// from subsequent path and motion failures in the selected trace log.
	const v3opos_t position = getBasePosition();
	const aabb3f &box = m_prop.collisionbox;
	const float margin = 0.02f * BS;
	const opos_t min_x = position.X + box.MinEdge.X * BS + margin;
	const opos_t max_x = position.X + box.MaxEdge.X * BS - margin;
	const opos_t min_z = position.Z + box.MinEdge.Z * BS + margin;
	const opos_t max_z = position.Z + box.MaxEdge.Z * BS - margin;
	const opos_t bottom = position.Y + box.MinEdge.Y * BS;
	std::size_t supported_corners = 0;
	for (const opos_t x : {min_x, max_x})
		for (const opos_t z : {min_z, max_z})
			if (mobHasSupport(m_env->getMap(), v3opos_t(x, bottom, z)))
				++supported_corners;
	tracePathEvent("task_support_check", "ground", m_path_active_request,
			oposToPos(position, BS), oposToPos(target, BS),
			supported_corners == 4 ? "fully_supported" : "partial_support",
			supported_corners);
	m_task_movement_status = "moving";
	m_path.clear();
	m_path_retry_timer = 0.0f;
	return true;
}

void FmMobSAO::cancelTaskMovement()
{
	if (m_task_movement_status == "moving") {
		v3f velocity = getVelocity();
		velocity.X = velocity.Z = 0.0f;
		setVelocity(velocity);
	}
	m_path.clear();
	m_task_movement_status = "idle";
}
