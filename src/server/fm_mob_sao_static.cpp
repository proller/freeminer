#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

FmMobSAO::FmMobSAO(ServerEnvironment *env, v3f pos, const std::string &data,
		StaticDataTag) : FmMobSAORuntime(env, pos, data, StaticDataTag{})
{
	const std::string &state = getInitialState();
	if (state.size() < 7 || state.size() > FM_MOB_MAX_LUA_STATE +
												   FM_MOB_MAX_WIELDED_STATE +
												   FM_MOB_MAX_STATIC_EXTRA) {
		m_static_data_valid = false;
		return;
	}
	std::istringstream is(state, std::ios::binary);
	const u8 version = readU8(is);
	if (version < 1 || version > FM_MOB_STATE_VERSION) {
		m_static_data_valid = false;
		return;
	}
	m_saved_hp = readU16(is);
	m_rng_state = readU32(is);
	if (version >= 2) {
		m_saved_level = readU16(is);
		m_has_saved_level = true;
		m_saved_hunger = static_cast<float>(readU16(is)) / 100.0f;
		const s64 home_x = readS64(is);
		const s64 home_y = readS64(is);
		const s64 home_z = readS64(is);
		if (home_x < std::numeric_limits<pos_t>::min() ||
				home_x > std::numeric_limits<pos_t>::max() ||
				home_y < std::numeric_limits<pos_t>::min() ||
				home_y > std::numeric_limits<pos_t>::max() ||
				home_z < std::numeric_limits<pos_t>::min() ||
				home_z > std::numeric_limits<pos_t>::max())
			m_static_data_valid = false;
		m_home_position = {static_cast<pos_t>(home_x), static_cast<pos_t>(home_y),
				static_cast<pos_t>(home_z)};
		m_has_home = true;
		m_saved_lua_state = deSerializeString32(is);
	}
	if (version >= 3) {
		m_starvation_damage = readF1000(is);
		m_thermal_damage = readF1000(is);
	}
	if (version >= 4) {
		const u8 wild_flag = readU8(is);
		m_saved_is_wild = wild_flag == 1;
		if (wild_flag > 1)
			m_static_data_valid = false;
		m_saved_wild_age_ms = readU32(is);
		m_saved_wild_despawn_ms = readU32(is);
	}
	if (version >= 5) {
		m_growth_age_ms = readU32(is);
		m_saved_growth_scale = readF1000(is);
		m_has_saved_growth = true;
		if (m_growth_age_ms > 604800000 || !std::isfinite(m_saved_growth_scale) ||
				m_saved_growth_scale < 0.1f || m_saved_growth_scale > 1.0f)
			m_static_data_valid = false;
	}
	if (version >= 6) {
		const std::string item = deSerializeString32(is);
		if (item.size() > FM_MOB_MAX_WIELDED_STATE)
			m_static_data_valid = false;
		else
			m_wielded_item.deSerialize(item, env->getGameDef()->idef());
	}
	if (version >= 7) {
		m_overrides.visual_scale = readF1000(is);
		const u8 scale_collisionbox = readU8(is);
		if (scale_collisionbox > 1 || !std::isfinite(*m_overrides.visual_scale) ||
				*m_overrides.visual_scale < 0.1f || *m_overrides.visual_scale > 4.0f)
			m_static_data_valid = false;
		m_overrides.scale_collisionbox = scale_collisionbox == 1;
		m_overrides.faction = deSerializeString16(is);
		const u8 group_count = readU8(is);
		if (group_count > 16 || m_overrides.faction->size() > 64) {
			m_static_data_valid = false;
		} else {
			m_overrides.groups = std::vector<std::string>();
			m_overrides.groups->reserve(group_count);
			for (u8 i = 0; i < group_count; ++i) {
				const std::string group = deSerializeString16(is);
				if (group.empty() || group.size() > 64)
					m_static_data_valid = false;
				m_overrides.groups->push_back(group);
			}
		}
	}
	if (version >= 8) {
		const u8 count = readU8(is);
		if (count > 16)
			m_static_data_valid = false;
		m_saved_stat_values.reserve(count);
		for (u8 i = 0; i < count; ++i) {
			const std::string id = deSerializeString16(is);
			const float value = readF1000(is);
			if (!fm_mob_valid_stat_id(id) || !std::isfinite(value) || value < -1000.0f ||
					value > 1000.0f)
				m_static_data_valid = false;
			for (const auto &saved : m_saved_stat_values)
				if (saved.first == id)
					m_static_data_valid = false;
			m_saved_stat_values.emplace_back(id, value);
		}
	}
	if (version >= 9) {
		m_saved_breed_cooldown = readF1000(is);
		if (!std::isfinite(m_saved_breed_cooldown) || m_saved_breed_cooldown < 0.0f ||
				m_saved_breed_cooldown > 604800.0f)
			m_static_data_valid = false;
	}
	if (version >= 10) {
		m_has_saved_breath = true;
		m_saved_breath_remaining = readF1000(is);
		m_saved_drowning_damage = readF1000(is);
		if (!std::isfinite(m_saved_breath_remaining) || m_saved_breath_remaining < 0.0f ||
				m_saved_breath_remaining > 300.0f ||
				!std::isfinite(m_saved_drowning_damage) ||
				m_saved_drowning_damage < 0.0f || m_saved_drowning_damage >= 1.0f)
			m_static_data_valid = false;
	}
	if (version >= 11) {
		m_saved_node_contact_damage = readF1000(is);
		if (!std::isfinite(m_saved_node_contact_damage) ||
				m_saved_node_contact_damage < 0.0f || m_saved_node_contact_damage >= 1.0f)
			m_static_data_valid = false;
	}
	if (version >= 12) {
		m_saved_out_of_water_elapsed = readF1000(is);
		m_saved_out_of_water_damage = readF1000(is);
		if (!std::isfinite(m_saved_out_of_water_elapsed) ||
				m_saved_out_of_water_elapsed < 0.0f ||
				m_saved_out_of_water_elapsed > 604800.0f ||
				!std::isfinite(m_saved_out_of_water_damage) ||
				m_saved_out_of_water_damage < 0.0f || m_saved_out_of_water_damage >= 1.0f)
			m_static_data_valid = false;
	}
	if (version >= 13) {
		const u8 count = readU8(is);
		if (count > FM_MOB_MAX_ATTACKER_MEMORIES)
			m_static_data_valid = false;
		for (u8 i = 0; i < count; ++i) {
			AttackerMemory memory;
			memory.identity = deSerializeString16(is);
			const s64 x = readS64(is);
			const s64 y = readS64(is);
			const s64 z = readS64(is);
			memory.severity = readF1000(is);
			memory.remaining = readF1000(is);
			if (x < std::numeric_limits<pos_t>::min() ||
					x > std::numeric_limits<pos_t>::max() ||
					y < std::numeric_limits<pos_t>::min() ||
					y > std::numeric_limits<pos_t>::max() ||
					z < std::numeric_limits<pos_t>::min() ||
					z > std::numeric_limits<pos_t>::max() ||
					x < -fm_mob_limits::max_position_nodes ||
					x > fm_mob_limits::max_position_nodes ||
					y < -fm_mob_limits::max_position_nodes ||
					y > fm_mob_limits::max_position_nodes ||
					z < -fm_mob_limits::max_position_nodes ||
					z > fm_mob_limits::max_position_nodes || memory.identity.empty() ||
					memory.identity.size() > FM_MOB_MAX_ATTACKER_IDENTITY ||
					!std::isfinite(memory.severity) || memory.severity < 0.0f ||
					memory.severity > 4.0f || !std::isfinite(memory.remaining) ||
					memory.remaining < 0.0f || memory.remaining > 3600.0f)
				m_static_data_valid = false;
			memory.last_position = {
					static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z)};
			m_attacker_memories.push_back(std::move(memory));
		}
	}
	if (version >= 14) {
		const u8 has_hazard = readU8(is);
		if (has_hazard > 1)
			m_static_data_valid = false;
		if (has_hazard == 1) {
			m_hazard_memory.source = deSerializeString16(is);
			const s64 x = readS64(is);
			const s64 y = readS64(is);
			const s64 z = readS64(is);
			m_hazard_memory.severity = readF1000(is);
			m_hazard_memory.remaining = readF1000(is);
			if (x < std::numeric_limits<pos_t>::min() ||
					x > std::numeric_limits<pos_t>::max() ||
					y < std::numeric_limits<pos_t>::min() ||
					y > std::numeric_limits<pos_t>::max() ||
					z < std::numeric_limits<pos_t>::min() ||
					z > std::numeric_limits<pos_t>::max() ||
					x < -fm_mob_limits::max_position_nodes ||
					x > fm_mob_limits::max_position_nodes ||
					y < -fm_mob_limits::max_position_nodes ||
					y > fm_mob_limits::max_position_nodes ||
					z < -fm_mob_limits::max_position_nodes ||
					z > fm_mob_limits::max_position_nodes ||
					m_hazard_memory.source.empty() ||
					m_hazard_memory.source.size() > FM_MOB_MAX_HAZARD_SOURCE ||
					!std::isfinite(m_hazard_memory.severity) ||
					m_hazard_memory.severity < 0.0f || m_hazard_memory.severity > 4.0f ||
					!std::isfinite(m_hazard_memory.remaining) ||
					m_hazard_memory.remaining < 0.0f ||
					m_hazard_memory.remaining > 3600.0f)
				m_static_data_valid = false;
			m_hazard_memory.position = {
					static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z)};
		}
	}
	if (version >= 15) {
		m_birth_count = readU32(is);
		m_birth_identity = readU64(is);
		for (auto &parent_guid : m_parent_guids) {
			parent_guid = deSerializeString16(is);
			if (parent_guid.size() > 128 ||
					(parent_guid.empty() && m_birth_identity != 0))
				m_static_data_valid = false;
		}
		if (m_birth_identity == 0 &&
				(!m_parent_guids[0].empty() || !m_parent_guids[1].empty()))
			m_static_data_valid = false;
		if (m_birth_identity != 0 && m_parent_guids[0] == m_parent_guids[1] &&
				m_parent_guids[0].empty())
			m_static_data_valid = false;
		const u8 has_genome = readU8(is);
		if (has_genome > 1) {
			m_static_data_valid = false;
		} else if (has_genome) {
			m_genome.schema = readU8(is);
			m_genome.present = true;
			const std::size_t trait_count =
					version >= 26 && m_genome.schema >= 3
							? FM_MOB_GENOME_TRAIT_COUNT
							: (version >= 25 && m_genome.schema >= 2
											  ? static_cast<std::size_t>(
														FmMobGenomeTrait::HerdRange)
											  : static_cast<std::size_t>(
														FmMobGenomeTrait::Caution));
			for (std::size_t i = 0; i < trait_count; ++i)
				for (auto &allele : m_genome.alleles[i])
					allele = readS16(is);
			if (trait_count < FM_MOB_GENOME_TRAIT_COUNT) {
				// Older saved genomes did not store all current habit alleles.
				for (std::size_t i = trait_count; i < FM_MOB_GENOME_TRAIT_COUNT; ++i)
					m_genome.alleles[i] = {{0, 0}};
			}
			m_genome.schema = FM_MOB_GENOME_SCHEMA;
			if (!fm_mob_genome::valid(m_genome))
				m_static_data_valid = false;
		}
		const u8 has_brain = readU8(is);
		if (has_brain > 1) {
			m_static_data_valid = false;
		} else if (has_brain) {
			const std::string encoded = deSerializeString32(is);
			if (encoded.compare(0, 4, "FMI2") == 0) {
				fm_mob_brain::ModelV2 model;
				if (encoded.size() > fm_mob_brain::FMB2_INHERITED_MODEL_SIZE ||
						!fm_mob_brain::decodeInheritanceV2(encoded, model)) {
					m_static_data_valid = false;
				} else {
					m_saved_brain_model_v2 =
							std::make_shared<const fm_mob_brain::ModelV2>(
									std::move(model));
					m_has_inherited_brain = true;
				}
			} else {
				fm_mob_brain::Model model;
				if (encoded.size() > fm_mob_brain::INHERITED_MODEL_SIZE ||
						!fm_mob_brain::decodeInheritance(encoded, model)) {
					m_static_data_valid = false;
				} else {
					m_saved_brain_model =
							std::make_shared<const fm_mob_brain::Model>(std::move(model));
					m_has_inherited_brain = true;
				}
			}
		}
	}
	if (version >= 16) {
		const u8 has_roost = readU8(is);
		if (has_roost > 1)
			m_static_data_valid = false;
		if (has_roost == 1) {
			const s64 x = readS64(is);
			const s64 y = readS64(is);
			const s64 z = readS64(is);
			bool valid = m_has_home && x >= std::numeric_limits<pos_t>::min() &&
						 x <= std::numeric_limits<pos_t>::max() &&
						 y >= std::numeric_limits<pos_t>::min() &&
						 y <= std::numeric_limits<pos_t>::max() &&
						 z >= std::numeric_limits<pos_t>::min() &&
						 z <= std::numeric_limits<pos_t>::max() &&
						 x >= -fm_mob_limits::max_position_nodes &&
						 x <= fm_mob_limits::max_position_nodes &&
						 y >= -fm_mob_limits::max_position_nodes &&
						 y <= fm_mob_limits::max_position_nodes &&
						 z >= -fm_mob_limits::max_position_nodes &&
						 z <= fm_mob_limits::max_position_nodes &&
						 m_home_position.X >= -fm_mob_limits::max_position_nodes &&
						 m_home_position.X <= fm_mob_limits::max_position_nodes &&
						 m_home_position.Y >= -fm_mob_limits::max_position_nodes &&
						 m_home_position.Y <= fm_mob_limits::max_position_nodes &&
						 m_home_position.Z >= -fm_mob_limits::max_position_nodes &&
						 m_home_position.Z <= fm_mob_limits::max_position_nodes;
			if (valid) {
				const s64 dx = x - static_cast<s64>(m_home_position.X);
				const s64 dy = y - static_cast<s64>(m_home_position.Y);
				const s64 dz = z - static_cast<s64>(m_home_position.Z);
				valid = dx >= -2 && dx <= 2 && dy >= 0 && dy <= 2 && dz >= -2 && dz <= 2;
			}
			if (!valid)
				m_static_data_valid = false;
			else {
				m_roost_position =
						intToFloat(v3pos_t(static_cast<pos_t>(x), static_cast<pos_t>(y),
										   static_cast<pos_t>(z)),
								BS);
				m_has_roost_position = true;
			}
		}
	}
	if (version >= 17) {
		const u8 has_home_anchor = readU8(is);
		if (has_home_anchor > 1)
			m_static_data_valid = false;
		if (has_home_anchor == 1) {
			const s64 x = readS64(is);
			const s64 y = readS64(is);
			const s64 z = readS64(is);
			if (!m_has_home || x < std::numeric_limits<pos_t>::min() ||
					x > std::numeric_limits<pos_t>::max() ||
					y < std::numeric_limits<pos_t>::min() ||
					y > std::numeric_limits<pos_t>::max() ||
					z < std::numeric_limits<pos_t>::min() ||
					z > std::numeric_limits<pos_t>::max() ||
					x < -fm_mob_limits::max_position_nodes ||
					x > fm_mob_limits::max_position_nodes ||
					y < -fm_mob_limits::max_position_nodes ||
					y > fm_mob_limits::max_position_nodes ||
					z < -fm_mob_limits::max_position_nodes ||
					z > fm_mob_limits::max_position_nodes) {
				m_static_data_valid = false;
			} else {
				m_home_anchor = {static_cast<pos_t>(x), static_cast<pos_t>(y),
						static_cast<pos_t>(z)};
				m_has_home_anchor = true;
			}
		}
		const u8 home_is_den = readU8(is);
		if (home_is_den > 1 || (home_is_den == 1 && !m_has_home_anchor))
			m_static_data_valid = false;
		m_home_is_den = home_is_den == 1 && m_has_home_anchor;
	}
	if (version >= 18) {
		std::string carried = deSerializeString32(is);
		if (carried.size() > FM_MOB_MAX_CARRIED_FOOD) {
			m_static_data_valid = false;
		} else if (!carried.empty()) {
			try {
				m_carried_food.deSerialize(carried, m_env->getGameDef()->idef());
			} catch (const std::exception &) {
				m_static_data_valid = false;
			}
			if (m_carried_food.empty() || m_carried_food.count != 1)
				m_static_data_valid = false;
		}
	}
	if (version >= 19) {
		const u8 pending_death_drop = readU8(is);
		if (pending_death_drop > 1 || (pending_death_drop == 1 && m_carried_food.empty()))
			m_static_data_valid = false;
		m_saved_pending_death_drop = pending_death_drop == 1;
	}
	if (version >= 20) {
		const u8 count = readU8(is);
		const bool count_valid = count <= FM_MOB_MAX_FAILED_FOOD_MEMORIES;
		if (!count_valid)
			m_static_data_valid = false;
		for (u8 i = 0; i < count; ++i) {
			FailedFoodMemory memory;
			memory.guid = deSerializeString16(is);
			const s64 x = readS64(is);
			const s64 y = readS64(is);
			const s64 z = readS64(is);
			memory.remaining = readF1000(is);
			const bool valid_position = x >= std::numeric_limits<pos_t>::min() &&
										x <= std::numeric_limits<pos_t>::max() &&
										y >= std::numeric_limits<pos_t>::min() &&
										y <= std::numeric_limits<pos_t>::max() &&
										z >= std::numeric_limits<pos_t>::min() &&
										z <= std::numeric_limits<pos_t>::max() &&
										x >= -fm_mob_limits::max_position_nodes &&
										x <= fm_mob_limits::max_position_nodes &&
										y >= -fm_mob_limits::max_position_nodes &&
										y <= fm_mob_limits::max_position_nodes &&
										z >= -fm_mob_limits::max_position_nodes &&
										z <= fm_mob_limits::max_position_nodes;
			if (!valid_position || memory.guid.size() > FM_MOB_MAX_FAILED_FOOD_GUID ||
					!std::isfinite(memory.remaining) || memory.remaining <= 0.0f ||
					memory.remaining > FM_MOB_FAILED_FOOD_MEMORY_SECONDS) {
				m_static_data_valid = false;
				continue;
			}
			memory.position = {
					static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z)};
			if (count_valid)
				m_failed_food.push_back(std::move(memory));
		}
	}
	if (version >= 21) {
		m_deferred_birth_id = readU64(is);
		m_birth_receipt_id = readU64(is);
		const s64 x = readS64(is);
		const s64 y = readS64(is);
		const s64 z = readS64(is);
		if (x < std::numeric_limits<pos_t>::min() ||
				x > std::numeric_limits<pos_t>::max() ||
				y < std::numeric_limits<pos_t>::min() ||
				y > std::numeric_limits<pos_t>::max() ||
				z < std::numeric_limits<pos_t>::min() ||
				z > std::numeric_limits<pos_t>::max())
			m_static_data_valid = false;
		else
			m_deferred_birth_owner = {
					static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z)};
	}
	if (version >= 23) {
		const u8 count = readU8(is);
		if (count > FM_MOB_MAX_FOOD_RECEIPTS)
			m_static_data_valid = false;
		for (u8 i = 0; i < count; ++i) {
			std::string receipt = deSerializeString16(is);
			if (receipt.empty() || receipt.size() > 128 ||
					std::find(m_food_receipts.begin(), m_food_receipts.end(), receipt) !=
							m_food_receipts.end()) {
				m_static_data_valid = false;
				continue;
			}
			m_food_receipts.push_back(std::move(receipt));
		}
	} else if (version >= 22) {
		std::string receipt = deSerializeString16(is);
		if (receipt.size() > 128)
			m_static_data_valid = false;
		else if (!receipt.empty())
			m_food_receipts.push_back(std::move(receipt));
	}
	if (version >= 24) {
		const u8 count = readU8(is);
		const bool count_valid = count <= FM_MOB_MAX_BIRTH_RECEIPTS;
		if (!count_valid)
			m_static_data_valid = false;
		for (u8 i = 0; i < count; ++i) {
			const std::uint64_t receipt = readU64(is);
			if (receipt == 0 ||
					std::find(m_birth_receipts.begin(), m_birth_receipts.end(),
							receipt) != m_birth_receipts.end()) {
				m_static_data_valid = false;
				continue;
			}
			if (count_valid)
				m_birth_receipts.push_back(receipt);
		}
		if (count_valid &&
				((m_birth_receipt_id == 0) != m_birth_receipts.empty() ||
						(!m_birth_receipts.empty() &&
								m_birth_receipt_id != m_birth_receipts.back())))
			m_static_data_valid = false;
	} else if (m_birth_receipt_id != 0) {
		m_birth_receipts.push_back(m_birth_receipt_id);
	}
	if (version >= 27) {
		m_saved_water_need = readF1000(is);
		m_has_saved_water_need = std::isfinite(m_saved_water_need) &&
								 m_saved_water_need >= 0.0f &&
								 m_saved_water_need <= 100.0f;
		const u8 has_watering_position = readU8(is);
		if (has_watering_position > 1)
			m_static_data_valid = false;
		if (has_watering_position == 1) {
			const s64 x = readS64(is);
			const s64 y = readS64(is);
			const s64 z = readS64(is);
			if (x < std::numeric_limits<pos_t>::min() ||
					x > std::numeric_limits<pos_t>::max() ||
					y < std::numeric_limits<pos_t>::min() ||
					y > std::numeric_limits<pos_t>::max() ||
					z < std::numeric_limits<pos_t>::min() ||
					z > std::numeric_limits<pos_t>::max() ||
					x < -fm_mob_limits::max_position_nodes ||
					x > fm_mob_limits::max_position_nodes ||
					y < -fm_mob_limits::max_position_nodes ||
					y > fm_mob_limits::max_position_nodes ||
					z < -fm_mob_limits::max_position_nodes ||
					z > fm_mob_limits::max_position_nodes) {
				m_static_data_valid = false;
			} else {
				m_watering_position = {static_cast<pos_t>(x), static_cast<pos_t>(y),
						static_cast<pos_t>(z)};
				m_has_watering_position = true;
			}
		}
	}
	if (version >= 28) {
		m_saved_lava_contact_elapsed = readF1000(is);
		if (!std::isfinite(m_saved_lava_contact_elapsed) ||
				m_saved_lava_contact_elapsed < 0.0f ||
				m_saved_lava_contact_elapsed > 60.0f)
			m_static_data_valid = false;
	}
	if (version >= 29) {
		const u8 habitat_lost = readU8(is);
		const u8 habitat_escape = readU8(is);
		if (habitat_lost > 1 || habitat_escape > 1 ||
				(habitat_escape == 1 && habitat_lost == 0)) {
			m_static_data_valid = false;
		} else {
			m_saved_lava_habitat_lost = habitat_lost == 1;
			m_saved_lava_habitat_escape = habitat_escape == 1;
		}
		if (habitat_escape == 1) {
			const s64 x = readS64(is);
			const s64 y = readS64(is);
			const s64 z = readS64(is);
			if (x < -fm_mob_limits::max_position_nodes ||
					x > fm_mob_limits::max_position_nodes ||
					y < -fm_mob_limits::max_position_nodes ||
					y > fm_mob_limits::max_position_nodes ||
					z < -fm_mob_limits::max_position_nodes ||
					z > fm_mob_limits::max_position_nodes) {
				m_static_data_valid = false;
			} else {
				m_saved_lava_habitat_escape_origin = {static_cast<pos_t>(x),
						static_cast<pos_t>(y), static_cast<pos_t>(z)};
			}
		}
	}
	if (version >= 30) {
		const u8 has_last_prey = readU8(is);
		if (has_last_prey > 1) {
			m_static_data_valid = false;
		} else if (has_last_prey == 1) {
			const s64 x = readS64(is);
			const s64 y = readS64(is);
			const s64 z = readS64(is);
			m_last_prey_memory_remaining = readF1000(is);
			if (x < std::numeric_limits<pos_t>::min() ||
					x > std::numeric_limits<pos_t>::max() ||
					y < std::numeric_limits<pos_t>::min() ||
					y > std::numeric_limits<pos_t>::max() ||
					z < std::numeric_limits<pos_t>::min() ||
					z > std::numeric_limits<pos_t>::max() ||
					x < -fm_mob_limits::max_position_nodes ||
					x > fm_mob_limits::max_position_nodes ||
					y < -fm_mob_limits::max_position_nodes ||
					y > fm_mob_limits::max_position_nodes ||
					z < -fm_mob_limits::max_position_nodes ||
					z > fm_mob_limits::max_position_nodes ||
					!std::isfinite(m_last_prey_memory_remaining) ||
					m_last_prey_memory_remaining <= 0.0f ||
					m_last_prey_memory_remaining > FM_MOB_LAST_PREY_MEMORY_SECONDS) {
				m_static_data_valid = false;
			} else {
				m_last_prey_memory_position = {static_cast<pos_t>(x),
						static_cast<pos_t>(y), static_cast<pos_t>(z)};
				m_has_last_prey_memory = true;
			}
		}
	}
	if (version >= 31) {
		m_legacy_source_guid = deSerializeString16(is);
		if (m_legacy_source_guid.size() > FM_MOB_MAX_LEGACY_SOURCE_GUID)
			m_static_data_valid = false;
	}
	if (version >= 32) {
		const u8 has_npc_state = readU8(is);
		if (has_npc_state > 1) {
			m_static_data_valid = false;
		} else if (has_npc_state == 1) {
			m_has_saved_npc_state = true;
			m_npc_display_name = deSerializeString16(is);
			const u8 count = readU8(is);
			if (m_npc_display_name.size() > 64 || count > 16)
				m_static_data_valid = false;
			m_npc_familiar.reserve(count);
			for (u8 i = 0; i < count; ++i) {
				std::string familiar = deSerializeString16(is);
				if (familiar.empty() || familiar.size() > 64)
					m_static_data_valid = false;
				else
					m_npc_familiar.push_back(std::move(familiar));
			}
		}
	}
	if (version >= 33) {
		const u8 is_earth_citizen = readU8(is);
		if (is_earth_citizen > 1) {
			m_static_data_valid = false;
		} else if (is_earth_citizen == 1) {
			m_earth_citizen = true;
			m_earth_home_key = deSerializeString16(is);
			if (m_earth_home_key.empty() || m_earth_home_key.size() > 192)
				m_static_data_valid = false;
		}
	}
	if (version >= 34) {
		const u8 has_villager_identity = readU8(is);
		if (has_villager_identity > 1)
			m_static_data_valid = false;
		if (has_villager_identity == 1) {
			m_village_id = deSerializeString16(is);
			m_resident_id = deSerializeString16(is);
		}
		const auto valid_id = [](const std::string &id) {
			return id.size() <= 64 &&
				   std::all_of(id.begin(), id.end(), [](unsigned char ch) {
					   return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
							  (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
				   });
		};
		if (has_villager_identity == 1 &&
				(!valid_id(m_village_id) || !valid_id(m_resident_id) ||
						m_village_id.empty() || m_resident_id.empty()))
			m_static_data_valid = false;
	}
	if (m_saved_hp == 0 || m_rng_state == 0 || !is.good() ||
			m_saved_lua_state.size() > FM_MOB_MAX_LUA_STATE ||
			!std::isfinite(m_starvation_damage) || m_starvation_damage < 0.0f ||
			m_starvation_damage >= 1.0f || !std::isfinite(m_thermal_damage) ||
			m_thermal_damage < 0.0f || m_thermal_damage >= 1.0f ||
			m_saved_wild_despawn_ms > FM_MOB_WILD_DESPAWN_GRACE_MS ||
			(!m_saved_is_wild &&
					(m_saved_wild_age_ms != 0 || m_saved_wild_despawn_ms != 0)) ||
			is.rdbuf()->in_avail() != 0)
		m_static_data_valid = false;
}

void FmMobSAO::syncStaticState()
{
	if (!m_env || !m_static_exists || isGone() || !isStaticAllowed())
		return;
	FmMobPhaseTimer phase_timer(m_env, FmMobTimingPhase::StaticSync);
	MapBlock *block = nullptr;
	try {
		block = m_env->getServerMap().emergeBlock(m_static_block, false);
	} catch (const InvalidPositionException &) {
		return;
	}
	if (!block)
		return;

	StaticObject current(this, oposToV3f(getBasePosition()));
	phase_timer.setSerializedBytes(current.data.size());
	const auto &active_objects = block->m_static_objects.getAllActives();
	const auto existing = active_objects.find(m_id);
	if (existing != active_objects.end() && existing->second.pos == current.pos &&
			existing->second.data == current.data)
		return;
	if (m_env->getActiveObject(m_id) != this || isGone())
		return;

	block->m_static_objects.setActive(m_id, current);
	block->raiseModified(MOD_STATE_WRITE_NEEDED, MOD_REASON_STATIC_DATA_CHANGED, true);
}

bool FmMobSAO::persistStaticState()
{
	if (!m_env || !m_static_exists || !isStaticAllowed() || isGone() ||
			m_env->getActiveObject(m_id) != this)
		return false;
	syncStaticState();
	auto block = m_env->getServerMap().getBlock(m_static_block, false, true);
	if (!block)
		return false;
	const StaticObject expected(this, oposToV3f(getBasePosition()));
	const auto &active_objects = block->m_static_objects.getAllActives();
	const auto current = active_objects.find(m_id);
	if (current == active_objects.end() || current->second.pos != expected.pos ||
			current->second.data != expected.data)
		return false;
	const bool trace_save = static_cast<bool>(tracestream);
	const auto save_started = trace_save ? std::chrono::steady_clock::now()
										 : std::chrono::steady_clock::time_point{};
	const bool saved = m_env->getMobEnvironment().saveMobMapBlock(block.get());
	if (trace_save) {
		const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
				std::chrono::steady_clock::now() - save_started);
		m_env->getMobEnvironment().recordMobSaoPhaseTiming(FmMobTimingPhase::MapBlockSave,
				static_cast<std::uint64_t>(elapsed.count()), expected.data.size());
	}
	return saved;
}

std::string FmMobSAO::getStaticState() const
{
	std::string lua_state = m_saved_lua_state;
	if (m_instance_callbacks.has_get_staticdata_callback && m_native_lua_instance_added &&
			m_env && m_env->getScriptIface())
		lua_state = m_env->getScriptIface()->fm_mob_GetStaticdata(m_id);
	if (lua_state.size() > FM_MOB_MAX_LUA_STATE) {
		warningstream << "[fm_mob] refusing oversized Lua static data"
					  << " species=" << m_init_name << " guid=" << getGUID()
					  << " size=" << lua_state.size() << " limit=" << FM_MOB_MAX_LUA_STATE
					  << std::endl;
		lua_state.clear();
	}
	std::ostringstream os(std::ios::binary);
	writeU8(os, FM_MOB_STATE_VERSION);
	writeU16(os, m_pending_death_drop ? 1 : getHP());
	writeU32(os, m_rng_state ? m_rng_state : 1);
	writeU16(os, m_level);
	writeU16(os, static_cast<u16>(std::clamp(m_hunger, 0.0f, 100.0f) * 100.0f));
	writeS64(os, m_home_position.X);
	writeS64(os, m_home_position.Y);
	writeS64(os, m_home_position.Z);
	os << serializeString32(lua_state);
	writeF1000(os, m_starvation_damage);
	writeF1000(os, m_thermal_damage);
	writeU8(os, m_is_wild ? 1 : 0);
	writeU32(os, m_wild_age_ms);
	writeU32(os, m_wild_despawn_ms);
	writeU32(os, m_growth_age_ms);
	writeF1000(os, m_growth_scale);
	os << serializeString32(m_wielded_item.getItemString());
	writeF1000(os, m_overrides.visual_scale.value_or(1.0f));
	writeU8(os, m_overrides.scale_collisionbox.value_or(false) ? 1 : 0);
	os << serializeString16(m_faction);
	writeU8(os, static_cast<u8>(m_groups.size()));
	for (const std::string &group : m_groups)
		os << serializeString16(group);
	writeU8(os, static_cast<u8>(std::min(
						m_stat_values.size(), m_definition->stat_defaults.size())));
	for (size_t i = 0;
			i < std::min(m_stat_values.size(), m_definition->stat_defaults.size()); ++i) {
		const auto &stat = m_definition->stat_defaults[i];
		os << serializeString16(stat.id);
		writeF1000(os, std::clamp(m_stat_values[i], stat.minimum, stat.maximum));
	}
	writeF1000(
			os, std::clamp(m_breed_cooldown, 0.0f, m_definition->reproduction.cooldown));
	writeF1000(os, std::clamp(m_breath_remaining, 0.0f, m_definition->breath_max));
	writeF1000(os, std::clamp(m_drowning_damage, 0.0f, 0.999f));
	writeF1000(os, std::clamp(m_node_contact_damage, 0.0f, 0.999f));
	writeF1000(os, std::clamp(m_out_of_water_elapsed, 0.0f, 604800.0f));
	writeF1000(os, std::clamp(m_out_of_water_damage, 0.0f, 0.999f));
	const auto valid_memory = [&](const AttackerMemory &memory) {
		return m_definition->attacker_memory_seconds > 0.0f && !memory.identity.empty() &&
			   memory.identity.size() <= FM_MOB_MAX_ATTACKER_IDENTITY &&
			   memory.last_position.X >= -fm_mob_limits::max_position_nodes &&
			   memory.last_position.X <= fm_mob_limits::max_position_nodes &&
			   memory.last_position.Y >= -fm_mob_limits::max_position_nodes &&
			   memory.last_position.Y <= fm_mob_limits::max_position_nodes &&
			   memory.last_position.Z >= -fm_mob_limits::max_position_nodes &&
			   memory.last_position.Z <= fm_mob_limits::max_position_nodes &&
			   std::isfinite(memory.severity) && memory.severity > 0.0f &&
			   std::isfinite(memory.remaining) && memory.remaining > 0.0f;
	};
	u8 memory_count = 0;
	for (const auto &memory : m_attacker_memories)
		if (valid_memory(memory) && memory_count < FM_MOB_MAX_ATTACKER_MEMORIES)
			++memory_count;
	writeU8(os, memory_count);
	for (const auto &memory : m_attacker_memories) {
		if (!valid_memory(memory) || memory_count == 0)
			continue;
		--memory_count;
		os << serializeString16(memory.identity);
		writeS64(os, memory.last_position.X);
		writeS64(os, memory.last_position.Y);
		writeS64(os, memory.last_position.Z);
		writeF1000(os, std::clamp(memory.severity, 0.0f, 4.0f));
		writeF1000(os, std::clamp(memory.remaining, 0.0f,
							   m_definition->attacker_memory_seconds));
	}
	const bool save_hazard =
			m_definition->hazard_memory_seconds > 0.0f &&
			!m_hazard_memory.source.empty() &&
			m_hazard_memory.source.size() <= FM_MOB_MAX_HAZARD_SOURCE &&
			m_hazard_memory.position.X >= -fm_mob_limits::max_position_nodes &&
			m_hazard_memory.position.X <= fm_mob_limits::max_position_nodes &&
			m_hazard_memory.position.Y >= -fm_mob_limits::max_position_nodes &&
			m_hazard_memory.position.Y <= fm_mob_limits::max_position_nodes &&
			m_hazard_memory.position.Z >= -fm_mob_limits::max_position_nodes &&
			m_hazard_memory.position.Z <= fm_mob_limits::max_position_nodes &&
			std::isfinite(m_hazard_memory.severity) && m_hazard_memory.severity > 0.0f &&
			std::isfinite(m_hazard_memory.remaining) && m_hazard_memory.remaining > 0.0f;
	writeU8(os, save_hazard ? 1 : 0);
	if (save_hazard) {
		os << serializeString16(m_hazard_memory.source);
		writeS64(os, m_hazard_memory.position.X);
		writeS64(os, m_hazard_memory.position.Y);
		writeS64(os, m_hazard_memory.position.Z);
		writeF1000(os, std::clamp(m_hazard_memory.severity, 0.0f, 4.0f));
		writeF1000(os, std::clamp(m_hazard_memory.remaining, 0.0f,
							   m_definition->hazard_memory_seconds));
	}
	writeU32(os, m_birth_count);
	writeU64(os, m_birth_identity);
	for (const auto &parent_guid : m_parent_guids)
		os << serializeString16(parent_guid);
	const bool save_genome = m_genome.present && fm_mob_genome::valid(m_genome);
	writeU8(os, save_genome ? 1 : 0);
	if (save_genome) {
		writeU8(os, m_genome.schema);
		const std::size_t trait_count =
				m_genome.schema == 1
						? static_cast<std::size_t>(FmMobGenomeTrait::Caution)
						: (m_genome.schema == 2 ? static_cast<std::size_t>(
														  FmMobGenomeTrait::HerdRange)
												: FM_MOB_GENOME_TRAIT_COUNT);
		for (std::size_t i = 0; i < trait_count; ++i)
			for (std::int16_t allele : m_genome.alleles[i])
				writeS16(os, allele);
	}
	std::string inherited_brain;
	bool save_brain = false;
	if (m_has_inherited_brain) {
		if (m_brain_model)
			save_brain = fm_mob_brain::encodeInheritance(*m_brain_model, inherited_brain);
		else if (m_brain_model_v2)
			save_brain =
					fm_mob_brain::encodeInheritanceV2(*m_brain_model_v2, inherited_brain);
		else if (m_saved_brain_model)
			save_brain = fm_mob_brain::encodeInheritance(
					*m_saved_brain_model, inherited_brain);
		else if (m_saved_brain_model_v2)
			save_brain = fm_mob_brain::encodeInheritanceV2(
					*m_saved_brain_model_v2, inherited_brain);
	}
	writeU8(os, save_brain ? 1 : 0);
	if (save_brain)
		os << serializeString32(inherited_brain);
	v3pos_t roost_node;
	bool save_roost = m_has_roost_position && m_has_home;
	if (save_roost) {
		roost_node = oposToPos(m_roost_position, BS);
		const s64 dx = static_cast<s64>(roost_node.X) - m_home_position.X;
		const s64 dy = static_cast<s64>(roost_node.Y) - m_home_position.Y;
		const s64 dz = static_cast<s64>(roost_node.Z) - m_home_position.Z;
		save_roost = roost_node.X >= -fm_mob_limits::max_position_nodes &&
					 roost_node.X <= fm_mob_limits::max_position_nodes &&
					 roost_node.Y >= -fm_mob_limits::max_position_nodes &&
					 roost_node.Y <= fm_mob_limits::max_position_nodes &&
					 roost_node.Z >= -fm_mob_limits::max_position_nodes &&
					 roost_node.Z <= fm_mob_limits::max_position_nodes && dx >= -2 &&
					 dx <= 2 && dy >= 0 && dy <= 2 && dz >= -2 && dz <= 2;
	}
	writeU8(os, save_roost ? 1 : 0);
	if (save_roost) {
		writeS64(os, roost_node.X);
		writeS64(os, roost_node.Y);
		writeS64(os, roost_node.Z);
	}
	const bool save_home_anchor = m_has_home && m_has_home_anchor &&
								  m_home_anchor.X >= -fm_mob_limits::max_position_nodes &&
								  m_home_anchor.X <= fm_mob_limits::max_position_nodes &&
								  m_home_anchor.Y >= -fm_mob_limits::max_position_nodes &&
								  m_home_anchor.Y <= fm_mob_limits::max_position_nodes &&
								  m_home_anchor.Z >= -fm_mob_limits::max_position_nodes &&
								  m_home_anchor.Z <= fm_mob_limits::max_position_nodes;
	writeU8(os, save_home_anchor ? 1 : 0);
	if (save_home_anchor) {
		writeS64(os, m_home_anchor.X);
		writeS64(os, m_home_anchor.Y);
		writeS64(os, m_home_anchor.Z);
	}
	writeU8(os, m_home_is_den && save_home_anchor ? 1 : 0);
	const std::string carried_food = m_carried_food.getItemString();
	const bool save_carried_food = !carried_food.empty() &&
								   carried_food.size() <= FM_MOB_MAX_CARRIED_FOOD &&
								   m_carried_food.count == 1;
	os << serializeString32(save_carried_food ? carried_food : std::string());
	writeU8(os, m_pending_death_drop ? 1 : 0);
	u8 failed_food_count = 0;
	for (const FailedFoodMemory &memory : m_failed_food) {
		if (failed_food_count >= FM_MOB_MAX_FAILED_FOOD_MEMORIES)
			break;
		if (!std::isfinite(memory.remaining) || memory.remaining <= 0.0f ||
				memory.remaining > FM_MOB_FAILED_FOOD_MEMORY_SECONDS ||
				memory.guid.size() > FM_MOB_MAX_FAILED_FOOD_GUID ||
				memory.position.X < -fm_mob_limits::max_position_nodes ||
				memory.position.X > fm_mob_limits::max_position_nodes ||
				memory.position.Y < -fm_mob_limits::max_position_nodes ||
				memory.position.Y > fm_mob_limits::max_position_nodes ||
				memory.position.Z < -fm_mob_limits::max_position_nodes ||
				memory.position.Z > fm_mob_limits::max_position_nodes)
			continue;
		++failed_food_count;
	}
	writeU8(os, failed_food_count);
	for (const FailedFoodMemory &memory : m_failed_food) {
		if (failed_food_count == 0)
			break;
		if (!std::isfinite(memory.remaining) || memory.remaining <= 0.0f ||
				memory.remaining > FM_MOB_FAILED_FOOD_MEMORY_SECONDS ||
				memory.guid.size() > FM_MOB_MAX_FAILED_FOOD_GUID ||
				memory.position.X < -fm_mob_limits::max_position_nodes ||
				memory.position.X > fm_mob_limits::max_position_nodes ||
				memory.position.Y < -fm_mob_limits::max_position_nodes ||
				memory.position.Y > fm_mob_limits::max_position_nodes ||
				memory.position.Z < -fm_mob_limits::max_position_nodes ||
				memory.position.Z > fm_mob_limits::max_position_nodes)
			continue;
		--failed_food_count;
		os << serializeString16(memory.guid);
		writeS64(os, memory.position.X);
		writeS64(os, memory.position.Y);
		writeS64(os, memory.position.Z);
		writeF1000(os,
				std::clamp(memory.remaining, 0.0f, FM_MOB_FAILED_FOOD_MEMORY_SECONDS));
	}
	writeU64(os, m_deferred_birth_id);
	writeU64(os, m_birth_receipt_id);
	writeS64(os, m_deferred_birth_owner.X);
	writeS64(os, m_deferred_birth_owner.Y);
	writeS64(os, m_deferred_birth_owner.Z);
	const u8 food_receipt_count =
			static_cast<u8>(std::min(m_food_receipts.size(), FM_MOB_MAX_FOOD_RECEIPTS));
	writeU8(os, food_receipt_count);
	for (u8 i = 0; i < food_receipt_count; ++i)
		os << serializeString16(m_food_receipts[i].substr(0, 128));
	const u8 birth_receipt_count =
			static_cast<u8>(std::min(m_birth_receipts.size(), FM_MOB_MAX_BIRTH_RECEIPTS));
	writeU8(os, birth_receipt_count);
	for (u8 i = 0; i < birth_receipt_count; ++i)
		writeU64(os, m_birth_receipts[i]);
	writeF1000(os, std::clamp(m_water_need, 0.0f, 100.0f));
	const bool save_watering_position =
			m_definition->water_max > 0.0f && m_has_watering_position &&
			m_watering_position.X >= -fm_mob_limits::max_position_nodes &&
			m_watering_position.X <= fm_mob_limits::max_position_nodes &&
			m_watering_position.Y >= -fm_mob_limits::max_position_nodes &&
			m_watering_position.Y <= fm_mob_limits::max_position_nodes &&
			m_watering_position.Z >= -fm_mob_limits::max_position_nodes &&
			m_watering_position.Z <= fm_mob_limits::max_position_nodes;
	writeU8(os, save_watering_position ? 1 : 0);
	if (save_watering_position) {
		writeS64(os, m_watering_position.X);
		writeS64(os, m_watering_position.Y);
		writeS64(os, m_watering_position.Z);
	}
	writeF1000(os, std::clamp(m_lava_contact_elapsed, 0.0f, 60.0f));
	writeU8(os, m_lava_habitat_lost ? 1 : 0);
	writeU8(os, m_lava_habitat_escape ? 1 : 0);
	if (m_lava_habitat_escape) {
		const v3pos_t origin = oposToPos(m_lava_habitat_escape_origin, BS);
		writeS64(os, origin.X);
		writeS64(os, origin.Y);
		writeS64(os, origin.Z);
	}
	const bool save_last_prey =
			m_has_last_prey_memory && std::isfinite(m_last_prey_memory_remaining) &&
			m_last_prey_memory_remaining > 0.0f &&
			m_last_prey_memory_remaining <= FM_MOB_LAST_PREY_MEMORY_SECONDS &&
			m_last_prey_memory_position.X >= -fm_mob_limits::max_position_nodes &&
			m_last_prey_memory_position.X <= fm_mob_limits::max_position_nodes &&
			m_last_prey_memory_position.Y >= -fm_mob_limits::max_position_nodes &&
			m_last_prey_memory_position.Y <= fm_mob_limits::max_position_nodes &&
			m_last_prey_memory_position.Z >= -fm_mob_limits::max_position_nodes &&
			m_last_prey_memory_position.Z <= fm_mob_limits::max_position_nodes;
	writeU8(os, save_last_prey ? 1 : 0);
	if (save_last_prey) {
		writeS64(os, m_last_prey_memory_position.X);
		writeS64(os, m_last_prey_memory_position.Y);
		writeS64(os, m_last_prey_memory_position.Z);
		writeF1000(os, std::clamp(m_last_prey_memory_remaining, 0.0f,
							   FM_MOB_LAST_PREY_MEMORY_SECONDS));
	}
	os << serializeString16(
			m_legacy_source_guid.substr(0, FM_MOB_MAX_LEGACY_SOURCE_GUID));
	const bool save_npc_state = !m_definition->npc_name_choices.empty();
	writeU8(os, save_npc_state ? 1 : 0);
	if (save_npc_state) {
		const std::string display_name =
				m_npc_display_name.size() <= 64 ? m_npc_display_name : std::string();
		os << serializeString16(display_name);
		u8 familiar_count = 0;
		for (const auto &familiar : m_npc_familiar)
			if (!familiar.empty() && familiar.size() <= 64 && familiar_count < 16)
				++familiar_count;
		writeU8(os, familiar_count);
		for (const auto &familiar : m_npc_familiar) {
			if (familiar.empty() || familiar.size() > 64 || familiar_count == 0)
				continue;
			os << serializeString16(familiar);
			--familiar_count;
		}
	}
	const bool save_earth_identity = m_earth_citizen && !m_earth_home_key.empty() &&
									 m_earth_home_key.size() <= 192;
	writeU8(os, save_earth_identity ? 1 : 0);
	if (save_earth_identity)
		os << serializeString16(m_earth_home_key);
	const bool save_villager_identity = !m_village_id.empty() && !m_resident_id.empty() &&
										m_village_id.size() <= 64 &&
										m_resident_id.size() <= 64;
	writeU8(os, save_villager_identity ? 1 : 0);
	if (save_villager_identity) {
		os << serializeString16(m_village_id);
		os << serializeString16(m_resident_id);
	}
	return os.str();
}
