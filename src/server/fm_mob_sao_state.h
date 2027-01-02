// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "server/luaentity_sao.h"
#include "server/fm_mob_definition.h"
#include "server/fm_mob_worker.h"
#include "server/fm_mob_trace.h"
#include "server/fm_mob_path.h"
#include "mapnode.h"
#include "inventory.h"

// Definition, identity, growth, reproduction, home, and save/restore state.
class FmMobSAOState : public LuaEntitySAO
{
	friend class FmMobEnvironment;
	friend class TestFmMobLifecycle;

public:
	struct StaticDataTag
	{
	};

protected:
	FmMobSAOState(ServerEnvironment *env, v3f pos, const std::string &name,
			const std::string &initial_state, const FmMobInstanceOverrides &overrides,
			std::shared_ptr<const fm_mob_brain::Model> inherited_brain,
			std::uint64_t birth_identity, FmMobGenome inherited_genome,
			std::array<std::string, 2> parent_guids, std::string legacy_source_guid,
			std::shared_ptr<const fm_mob_brain::ModelV2> inherited_brain_v2 = {}) :
			LuaEntitySAO(env, pos, name, initial_state), m_overrides(overrides),
			m_genome(std::move(inherited_genome)),
			m_brain_model(std::move(inherited_brain)),
			m_brain_model_v2(std::move(inherited_brain_v2)),
			m_birth_identity(birth_identity), m_parent_guids(std::move(parent_guids)),
			m_legacy_source_guid(std::move(legacy_source_guid))
	{
	}
	FmMobSAOState(ServerEnvironment *env, v3f pos, const std::string &data,
			StaticDataTag) : LuaEntitySAO(env, pos, data), m_from_static(true)
	{
	}
	~FmMobSAOState() override = default;

public:
	bool staticDataIsValid() const { return m_static_data_valid; }
	const FmMobDefinition &getDefinition() const { return *m_definition; }
	const std::string &getFaction() const { return m_faction; }
	const std::string &getNpcDisplayName() const { return m_npc_display_name; }
	const std::string &getEarthHomeKey() const { return m_earth_home_key; }
	bool isEarthCitizen() const { return m_earth_citizen; }
	const std::string &getVillageId() const { return m_village_id; }
	const std::string &getResidentId() const { return m_resident_id; }
	const std::vector<std::string> &getGroups() const { return m_groups; }
	float getInstanceVisualScale() const
	{
		return m_overrides.visual_scale.value_or(1.0f) *
			   (m_definition->genome.traits[static_cast<std::size_t>(
													FmMobGenomeTrait::Size)]
									   .enabled
							   ? fm_mob_genome::multiplier(
										 m_genome, FmMobGenomeTrait::Size)
							   : 1.0f);
	}
	bool getInstanceCollisionScaling() const
	{
		return m_overrides.scale_collisionbox.value_or(false) ||
			   m_definition->genome
					   .traits[static_cast<std::size_t>(FmMobGenomeTrait::Size)]
					   .enabled;
	}
	v3pos_t getHomePosition() const { return m_home_position; }
	bool isHomeDen() const { return m_home_is_den; }
	float getHunger() const { return m_hunger; }
	float getWaterNeed() const { return m_water_need; }
	float getBreedCooldown() const { return m_breed_cooldown; }
	float getGestationRemaining() const { return m_gestation_remaining; }
	bool isGestationStarted() const { return m_gestation_started; }
	bool isBirthPending() const { return m_birth_pending; }
	u16 getLevel() const { return m_level; }
	u16 getMaxHP() const { return m_prop.hp_max; }
	bool isWild() const { return m_is_wild; }
	u32 getBrainModelId() const
	{
		return m_brain_model_v2	  ? m_brain_model_v2->id
			   : m_brain_model_v3 ? m_brain_model_v3->id
			   : m_brain_model	  ? m_brain_model->id
								  : 0;
	}
	bool hasBrainModel() const
	{
		return static_cast<bool>(m_brain_model) || static_cast<bool>(m_brain_model_v2) ||
			   static_cast<bool>(m_brain_model_v3);
	}
	const std::string &getBrainSchema() const { return m_definition->brain_schema; }
	const std::string &getBrainMode() const { return m_definition->brain_mode; }
	bool hasInheritedBrain() const { return m_has_inherited_brain; }
	u32 getBirthCount() const { return m_birth_count; }
	std::uint64_t getDeferredBirthId() const { return m_deferred_birth_id; }
	std::uint64_t getBirthReceiptId() const { return m_birth_receipt_id; }
	bool hasBirthReceipt(std::uint64_t birth_id) const
	{
		return birth_id != 0 &&
			   std::find(m_birth_receipts.begin(), m_birth_receipts.end(), birth_id) !=
					   m_birth_receipts.end();
	}
	const v3bpos_t &getDeferredBirthOwner() const { return m_deferred_birth_owner; }
	std::uint64_t getBirthIdentity() const { return m_birth_identity; }
	const std::array<std::string, 2> &getParentGUIDs() const { return m_parent_guids; }
	const std::string &getLegacySourceGUID() const { return m_legacy_source_guid; }
	u32 getWildAge() const { return m_wild_age_ms / 1000; }
	u32 getWildDespawnTimer() const { return m_wild_despawn_ms / 1000; }
	float getGrowthScale() const { return m_growth_scale; }
	float getGrowthAge() const { return static_cast<float>(m_growth_age_ms) / 1000.0f; }
	float getGrowthDuration() const { return m_definition->growth_seconds; }
	const FmMobGenome &getGenome() const { return m_genome; }
	bool canDeferBirth(std::uint64_t birth_id) const
	{
		return birth_id != 0 &&
			   (m_deferred_birth_id == 0 || m_deferred_birth_id == birth_id);
	}
	void deferBirth(std::uint64_t birth_id, const v3bpos_t &owner)
	{
		m_deferred_birth_id = birth_id;
		m_deferred_birth_owner = owner;
	}
	bool clearDeferredBirth(std::uint64_t birth_id)
	{
		if (birth_id == 0 || m_deferred_birth_id != birth_id)
			return false;
		m_deferred_birth_id = 0;
		m_deferred_birth_owner = v3bpos_t();
		return true;
	}
	bool hasPendingBirthFrom(u16 partner_id, const std::string &partner_guid) const
	{
		return m_birth_pending && m_mate_id == partner_id && m_mate_guid == partner_guid;
	}

protected:
	float m_saved_breath_remaining = 0.0f;
	float m_saved_drowning_damage = 0.0f;
	float m_saved_node_contact_damage = 0.0f;
	float m_saved_lava_contact_elapsed = 0.0f;
	v3pos_t m_saved_lava_habitat_escape_origin;
	float m_saved_out_of_water_elapsed = 0.0f;
	float m_saved_out_of_water_damage = 0.0f;
	float m_breed_cooldown = 0.0f;
	float m_gestation_remaining = 0.0f;
	bool m_gestation_started = false;
	bool m_saved_lava_habitat_lost = false;
	bool m_saved_lava_habitat_escape = false;
	float m_water_need = 0.0f;
	float m_saved_water_need = 0.0f;
	bool m_has_saved_water_need = false;
	u32 m_rng_state = 1;
	u16 m_saved_hp = 0;
	u16 m_level = 0;
	u16 m_saved_level = 0;
	u32 m_wild_age_ms = 0;
	u32 m_saved_wild_age_ms = 0;
	u32 m_wild_despawn_ms = 0;
	u32 m_saved_wild_despawn_ms = 0;
	u32 m_day_return_failure_ms = 0;
	float m_static_sync_timer = 0.0f;
	float m_hunger = 0.0f;
	std::vector<float> m_stat_values;
	std::vector<std::pair<std::string, float>> m_saved_stat_values;
	float m_growth_scale = 1.0f;
	float m_saved_growth_scale = 1.0f;
	u32 m_growth_age_ms = 0;
	aabb3f m_adult_collisionbox;
	aabb3f m_adult_selectionbox;
	v3f m_adult_visual_size;
	float m_saved_hunger = 0.0f;
	float m_saved_breed_cooldown = 0.0f;
	std::string m_saved_lua_state;
	ItemStack m_wielded_item;
	std::shared_ptr<const FmMobDefinition> m_definition;
	FmMobInstanceCallbacks m_instance_callbacks;
	FmMobInstanceOverrides m_overrides;
	std::vector<std::string> m_npc_familiar;
	std::string m_npc_display_name;
	bool m_earth_citizen = false;
	std::string m_earth_home_key;
	std::string m_village_id;
	std::string m_resident_id;
	bool m_has_saved_npc_state = false;
	FmMobGenome m_genome;
	std::shared_ptr<const fm_mob_brain::Model> m_saved_brain_model;
	std::shared_ptr<const fm_mob_brain::ModelV2> m_saved_brain_model_v2;
	std::string m_faction;
	std::vector<std::string> m_groups;
	std::vector<std::string> m_ally_alarm_factions;
	std::shared_ptr<const fm_mob_brain::Model> m_brain_model;
	std::shared_ptr<const fm_mob_brain::ModelV2> m_brain_model_v2;
	std::shared_ptr<const fm_mob_brain::ModelV3> m_brain_model_v3;
	bool m_has_inherited_brain = false;
	u32 m_birth_count = 0;
	std::uint64_t m_birth_identity = 0;
	std::array<std::string, 2> m_parent_guids{};
	std::string m_legacy_source_guid;
	std::uint64_t m_deferred_birth_id = 0;
	v3bpos_t m_deferred_birth_owner;
	std::uint64_t m_birth_receipt_id = 0;
	std::vector<std::uint64_t> m_birth_receipts;
	v3pos_t m_home_position;
	v3pos_t m_home_anchor;
	bool m_has_home_anchor = false;
	bool m_home_is_den = false;
	std::string m_mate_guid;
	u16 m_mate_id = 0;
	bool m_from_static = false;
	bool m_has_saved_level = false;
	bool m_has_saved_breath = false;
	bool m_has_saved_growth = false;
	bool m_is_wild = false;
	bool m_birth_pending = false;
	bool m_saved_is_wild = false;
	bool m_saved_pending_death_drop = false;
	bool m_has_home = false;
	bool m_static_data_valid = true;
	bool m_native_instance_added = false;
	bool m_native_lua_instance_added = false;
	bool m_deactivate_dispatched = false;
	bool m_death_dispatched = false;
	bool m_pending_death_drop = false;
};
