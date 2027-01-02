#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"
#include "inventory.h"
#include "server.h"
#include "util/string.h"

using namespace fm_mob_sao_detail;

u32 FmMobSAO::punch(v3f dir, const ToolCapabilities &toolcap, ServerActiveObject *puncher,
		float time_from_last_punch, u16 initial_wear)
{
	if (m_env->getMobEnvironment().isMobFoodTransferCommitPending(getGUID()))
		return 0;
	if (isGone())
		return 0;
	m_engagement_timer = 10.0f;
	m_distance_tier = 0;
	m_decision_interval = 0.25f;
	m_stats_interval = 1.0f;
	m_decision_timer = m_decision_interval;
	ItemStack selected_item, hand_item;
	ItemStack tool_item;
	if (puncher)
		tool_item = puncher->getWieldedItem(&selected_item, &hand_item);
	const PunchDamageResult damage = getPunchDamage(m_armor_groups, toolcap,
			puncher ? &tool_item : nullptr, time_from_last_punch, initial_wear);
	const u16 attacker_id =
			puncher && puncher != this && damage.did_punch ? puncher->getId() : 0;
	const std::string attacker_guid = attacker_id ? puncher->getGUID() : std::string();
	if (damage.did_punch &&
			(m_task_movement_status == "moving" || m_task_movement_status == "arrived"))
		m_task_movement_status = "interrupted";
	promoteToNearTier();
	if (damage.did_punch) {
		cancelFoodAction("punch_interrupted");
		cancelMating();
	}
	if (damage.did_punch && m_definition->knockback_enabled &&
			m_definition->weight > 0.0f) {
		v3f velocity = getVelocity();
		const float knockback =
				std::min(2.0f, m_definition->knockback_scale / m_definition->weight) * BS;
		velocity.X += dir.X * knockback;
		velocity.Z += dir.Z * knockback;
		setVelocity(velocity);
	}
	const bool handled = m_native_instance_added &&
						 m_env->getScriptIface()->fm_mob_Punch(m_id, this, puncher,
								 time_from_last_punch, toolcap, dir,
								 damage.did_punch ? damage.damage : 0,
								 m_instance_callbacks.has_on_punch_callback);
	if (!handled && damage.did_punch)
		setHP(static_cast<s32>(getHP()) - damage.damage,
				PlayerHPChangeReason(PlayerHPChangeReason::PLAYER_PUNCH, puncher));
	if (attacker_id && damage.did_punch && !isGone() && getHP() > 0 &&
			m_env->getActiveObject(attacker_id) == puncher && !puncher->isGone() &&
			puncher->getGUID() == attacker_guid) {
		rememberAttacker(puncher, damage.damage);
		if (m_definition->alarm_radius > 0.0f &&
				!publishAlarm(
						getBasePosition(), puncher->getBasePosition(), attacker_guid))
			return damage.wear;
		if (m_definition->attacker_memory_flee &&
				m_definition->attacker_memory_seconds > 0.0f) {
			m_nearest_threat = puncher->getBasePosition();
			m_threat_memory_remaining = std::max(m_threat_memory_remaining,
					std::min(3.0f, m_definition->attacker_memory_seconds));
		}
	}
	if (attacker_id && !attacker_guid.empty() &&
			m_definition->retaliation_seconds > 0.0f && !isGone() && getHP() > 0 &&
			m_env->getActiveObject(attacker_id) == puncher && !puncher->isGone() &&
			puncher->getGUID() == attacker_guid) {
		m_retaliation_target_id = attacker_id;
		m_retaliation_target_guid = attacker_guid;
		m_retaliation_remaining = m_definition->retaliation_seconds;
	}
	return damage.wear;
}

void FmMobSAO::rightClick(ServerActiveObject *clicker)
{
	if (!m_env->getMobEnvironment().isMobFoodTransferCommitPending(getGUID()) &&
			!isGone() && m_native_instance_added) {
		promoteToNearTier();
		if (m_definition->feed_on_rightclick && clicker &&
				clicker->getType() == ACTIVEOBJECT_TYPE_PLAYER) {
			ItemStack wielded = clicker->getWieldedItem(nullptr, nullptr);
			if (canFeedFoodItem(wielded)) {
				ItemStack remaining = wielded;
				ItemStack consumed = remaining.takeItem(1);
				if (clicker->setWieldedItem(remaining)) {
					if (feedFoodItem(consumed))
						return;
					clicker->setWieldedItem(wielded);
				}
			}
		}
		if (!m_definition->rightclick_message.empty()) {
			auto *player = dynamic_cast<PlayerSAO *>(clicker);
			if (player && player->getPlayer() && m_env->getServer()) {
				const std::string &name = player->getPlayer()->getName();
				m_env->getServer()->notifyPlayer(
						name.c_str(), utf8_to_wide(m_definition->rightclick_message));
			}
		}
		const bool callback_handled = m_env->getScriptIface()->fm_mob_Rightclick(m_id,
				this, clicker, m_init_name, m_npc_display_name, m_earth_citizen,
				m_earth_home_key, m_instance_callbacks.has_on_rightclick_callback);
		if (!callback_handled && !m_definition->npc_name_choices.empty()) {
			auto *player = dynamic_cast<PlayerSAO *>(clicker);
			if (player && player->getPlayer() && m_env->getServer()) {
				const std::string &name = player->getPlayer()->getName();
				const bool known = std::find(m_npc_familiar.begin(), m_npc_familiar.end(),
										   name) != m_npc_familiar.end();
				if (!known && m_npc_familiar.size() < 16) {
					m_npc_familiar.push_back(name);
				}
				const std::string greeting = m_prop.nametag + ": " +
											 (known ? "Welcome back, " : "Hello, ") +
											 name + ".";
				m_env->getServer()->notifyPlayer(name.c_str(), utf8_to_wide(greeting));
			}
		}
	}
}

void FmMobSAO::setHP(s32 hp, const PlayerHPChangeReason &reason)
{
	if (isImmortal() || isGone())
		return;
	m_hp = rangelim(hp, 0, static_cast<s32>(m_prop.hp_max));
	sendPunchCommand();
	if (m_hp == 0 && !m_death_dispatched) {
		m_death_dispatched = true;
		clearRetaliation();
		ServerActiveObject *killer = reason.type == PlayerHPChangeReason::PLAYER_PUNCH
											 ? reason.object
											 : nullptr;
		if (m_native_instance_added) {
			for (const std::string &item : m_definition->death_drops) {
				ItemStack stack(item, 1, 0, m_env->getGameDef()->idef());
				if (!stack.empty())
					m_env->spawnItemActiveObject(item, getBasePosition(), stack);
			}
		}
		if (m_native_instance_added)
			m_env->getScriptIface()->fm_mob_Death(
					m_id, this, killer, m_instance_callbacks.has_on_death_callback);
		if (!m_carried_food.empty() && !dropCarriedFood(getBasePosition(), true)) {
			m_pending_death_drop = true;
			syncStaticState();
			return;
		}
		markForRemoval();
	}
}

void FmMobSAO::onMarkedForDeactivation()
{
	dispatchDeactivate(false);
	LuaEntitySAO::onMarkedForDeactivation();
	if (m_env)
		m_env->getMobEnvironment().getMobPopulationIndex().removeActive(m_id);
}

void FmMobSAO::onMarkedForRemoval()
{
	dispatchDeactivate(true);
	LuaEntitySAO::onMarkedForRemoval();
	if (m_env)
		m_env->getMobEnvironment().getMobPopulationIndex().removeActive(m_id);
}

void FmMobSAO::cancelWorkerJobs()
{
	if (m_brain_cancel)
		m_brain_cancel->store(true, std::memory_order_relaxed);
	if (m_path_cancel)
		m_path_cancel->store(true, std::memory_order_relaxed);
	if (m_comfort_route_cancel)
		m_comfort_route_cancel->store(true, std::memory_order_relaxed);
	if (m_food_route_cancel)
		m_food_route_cancel->store(true, std::memory_order_relaxed);
}

void FmMobSAO::dispatchDeactivate(bool removal)
{
	if (m_deactivate_dispatched)
		return;
	m_deactivate_dispatched = true;
	m_env->getMobEnvironment().cancelMobDecision(m_id, getGUID());
	m_decision_queued = false;
	cancelWorkerJobs();
	m_brain_cancel.reset();
	m_comfort_route_pending = false;
	m_food_route_pending = false;
	m_food_route_candidates.clear();
	cancelFoodAction(removal ? "removed" : "unloaded");
	clearRetaliation();
	cancelMating();
	if (m_native_instance_added)
		m_env->getScriptIface()->fm_mob_NotifyDeactivate(this, removal);
	if (isLogSelected(FmMobTraceFamily::Lifecycle) && verbosestream) {
		const char *reason =
				m_death_dispatched
						? "death"
						: (m_wild_despawn_ms >= FM_MOB_WILD_DESPAWN_GRACE_MS
										  ? "wild_distance"
										  : (removal ? "removed" : "unloaded"));
		verbosestream << "[fm_mob] event=deactivate reason=" << reason
					  << " species=" << m_init_name << " guid=" << getGUID()
					  << " id=" << m_id << std::endl;
	}
	if (m_instance_callbacks.has_on_deactivate_callback && m_native_lua_instance_added)
		m_env->getScriptIface()->fm_mob_Deactivate(m_id, removal);
}

ItemStack FmMobSAO::getWieldedItem(ItemStack *selected, ItemStack *hand) const
{
	const auto lock = lock_shared_rec();
	if (selected)
		*selected = m_wielded_item;
	if (hand)
		*hand = ItemStack();
	return m_wielded_item;
}

bool FmMobSAO::setWieldedItem(const ItemStack &item)
{
	if (item.getItemString().size() > FM_MOB_MAX_WIELDED_STATE)
		return false;
	const auto lock = lock_unique_rec();
	m_wielded_item = item;
	return true;
}

bool FmMobSAO::interactionLineClear(const v3opos_t &target, bool target_is_node)
{
	const v3opos_t origin = getBasePosition();
	const v3opos_t delta = target - origin;
	v3pos_t node_pos = oposToPos(origin, BS);
	const v3pos_t target_node = oposToPos(target, BS);
	const double start[] = {origin.X, origin.Y, origin.Z};
	const double direction[] = {delta.X, delta.Y, delta.Z};
	const pos_t initial[] = {node_pos.X, node_pos.Y, node_pos.Z};
	int step[3];
	double next[3];
	double increment[3];
	for (unsigned int axis = 0; axis < 3; ++axis) {
		step[axis] = direction[axis] > 0 ? 1 : direction[axis] < 0 ? -1 : 0;
		if (!step[axis]) {
			next[axis] = increment[axis] = std::numeric_limits<double>::infinity();
			continue;
		}
		const double boundary =
				(static_cast<double>(initial[axis]) + step[axis] * 0.5) * BS;
		next[axis] = (boundary - start[axis]) / direction[axis];
		increment[axis] = BS / std::abs(direction[axis]);
	}
	// Interaction ranges are short; this also bounds work if a caller changes one.
	for (unsigned int count = 0; count < 64; ++count) {
		if (!target_is_node || node_pos != target_node) {
			const MapNode node = m_env->getMap().getNodeTry(node_pos);
			if (node.getContent() == CONTENT_IGNORE ||
					m_env->getGameDef()->ndef()->get(node).walkable)
				return false;
		}
		if (node_pos == target_node)
			return true;
		const unsigned int axis = next[0] <= next[1] && next[0] <= next[2] ? 0
								  : next[1] <= next[2]					   ? 1
																		   : 2;
		if (next[axis] > 1.0 || !step[axis])
			return false;
		if (axis == 0)
			node_pos.X += step[axis];
		else if (axis == 1)
			node_pos.Y += step[axis];
		else
			node_pos.Z += step[axis];
		next[axis] += increment[axis];
	}
	return false;
}
