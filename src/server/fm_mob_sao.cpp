#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"
#include "server/fm_mob_behavior_tree.h"

#include <stdexcept>

using namespace fm_mob_sao_detail;

std::string FmMobSAO::getBrainTreeProfile() const
{
	return std::string(fm_mob_behavior_tree::wildlife_profile_name(m_behavior_tree.kind));
}

bool FmMobSAO::luaEntityHasAnyGroup(
		LuaEntitySAO *entity, const std::vector<std::string> &groups) const
{
	if (!entity || groups.empty())
		return false;
	if (entity->hasFmEntityGroups())
		return entity->fmHasAnyEntityGroup(groups);
	return m_env->getScriptIface()->fm_mob_LuaGroupsMatch(entity->getId(), groups);
}

namespace
{
class FmMobStepTimer
{
public:
	explicit FmMobStepTimer(ServerEnvironment *env) :
			m_env(env), m_enabled(static_cast<bool>(tracestream))
	{
		if (m_enabled)
			m_started = std::chrono::steady_clock::now();
	}
	~FmMobStepTimer()
	{
		if (!m_enabled)
			return;
		const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
				std::chrono::steady_clock::now() - m_started);
		m_env->getMobEnvironment().recordMobSaoStepTiming(
				static_cast<std::uint64_t>(elapsed.count()));
	}

private:
	ServerEnvironment *m_env;
	bool m_enabled;
	std::chrono::steady_clock::time_point m_started;
};
} // namespace

FmMobSAO::FmMobSAO(ServerEnvironment *env, v3opos_t pos, const std::string &name,
		bool wild, const std::string &initial_state,
		const FmMobInstanceOverrides &overrides,
		std::shared_ptr<const fm_mob_brain::Model> inherited_brain,
		std::uint64_t birth_identity, FmMobGenome inherited_genome,
		std::array<std::string, 2> parent_guids, std::string legacy_source_guid,
		std::shared_ptr<const fm_mob_brain::ModelV2> inherited_brain_v2) :
		FmMobSAORuntime(env, oposToV3f(pos), name, initial_state, overrides,
				std::move(inherited_brain), birth_identity, std::move(inherited_genome),
				std::move(parent_guids), std::move(legacy_source_guid),
				std::move(inherited_brain_v2))
{
	m_has_inherited_brain =
			static_cast<bool>(m_brain_model) || static_cast<bool>(m_brain_model_v2);
	m_rng_state = hashGuid(getGUID());
	m_is_wild = wild;
	if (m_overrides.npc_display_name)
		m_npc_display_name = *m_overrides.npc_display_name;
	if (m_overrides.earth_home_key) {
		m_earth_citizen = true;
		m_earth_home_key = *m_overrides.earth_home_key;
	}
	if (m_overrides.village_id)
		m_village_id = *m_overrides.village_id;
	if (m_overrides.resident_id)
		m_resident_id = *m_overrides.resident_id;
}

FmMobSAO::~FmMobSAO()
{
	if (m_path_cancel)
		m_path_cancel->store(true, std::memory_order_relaxed);
	cancelFoodAction();
	if (m_native_lua_instance_added && m_env && m_env->getScriptIface())
		m_env->getScriptIface()->fm_mob_Remove(m_id);
}

void FmMobSAO::addedToEnvironment(u32 dtime_s)
{
	const v3opos_t static_source_position = getBasePosition();
	ServerActiveObject::addedToEnvironment(dtime_s);
	if (g_settings) {
		m_trace_selection = FmMobTraceSelection::fromSettings();
		std::string species_filter, guid_filter;
		g_settings->getNoEx("fm_mob_log_species", species_filter);
		g_settings->getNoEx("fm_mob_log_guid", guid_filter);
		m_diag_selected = (species_filter.empty() || species_filter == m_init_name) &&
						  (guid_filter.empty() || guid_filter == getGUID());
	}
	bool has_lua_instance = false;
	if (!m_static_data_valid ||
			!m_env->getScriptIface()->fm_mob_Add(m_id, m_init_name, &has_lua_instance)) {
		warningstream << "Native mob definition '" << m_init_name
					  << "' is unavailable; preserving stored mob when possible"
					  << std::endl;
		if (m_from_static)
			markForDeactivation();
		else {
			m_prop.static_save = false;
			markForRemoval();
		}
		return;
	}
	m_native_instance_added = true;
	m_native_lua_instance_added = has_lua_instance;

	try {
		m_env->getScriptIface()->fm_mob_GetProperties(m_id, this, &m_prop, m_init_name);
		m_definition = m_env->getScriptIface()->fm_mob_GetSharedDefinition(
				m_id, m_init_name, &m_instance_callbacks);
		if (!m_definition)
			throw std::runtime_error("shared mob definition is unavailable");
		m_behavior_tree = fm_mob_behavior_tree::wildlife_tree(m_definition->behavior,
				usesWaterMovement(), m_definition->home_radius > 0.0f,
				m_definition->hunt_damage > 0.0f && m_definition->hunt_radius > 0.0f,
				m_definition->amphibious,
				m_definition->follow_radius > 0.0f &&
						(m_definition->follow_players ||
								!m_definition->follow_species.empty() ||
								!m_definition->follow_factions.empty() ||
								!m_definition->follow_groups.empty() ||
								!m_definition->follow_lua_entities.empty() ||
								!m_definition->follow_lua_groups.empty()));
	} catch (const std::exception &e) {
		errorstream << "Native mob definition '" << m_init_name
					<< "' has invalid properties: " << e.what() << std::endl;
		if (m_from_static) {
			markForDeactivation();
		} else {
			m_prop.static_save = false;
			markForRemoval();
		}
		return;
	}
	if (!m_instance_callbacks.has_lua_instance_callbacks) {
		m_env->getScriptIface()->fm_mob_Remove(m_id);
		m_native_lua_instance_added = false;
	}
	m_has_periodic_stats = m_definition->water_max > 0.0f ||
						   m_definition->hunger_max > 0.0f ||
						   !m_definition->stat_defaults.empty();
	if (m_definition->attacker_memory_seconds <= 0.0f) {
		m_attacker_memories.clear();
	} else {
		for (auto &memory : m_attacker_memories)
			memory.remaining =
					std::min(memory.remaining, m_definition->attacker_memory_seconds);
		std::erase_if(m_attacker_memories, [](const AttackerMemory &memory) {
			return memory.identity.empty() || memory.remaining <= 0.0f;
		});
	}
	if (m_definition->hazard_memory_seconds <= 0.0f) {
		m_hazard_memory = {};
	} else {
		m_hazard_memory.remaining =
				std::min(m_hazard_memory.remaining, m_definition->hazard_memory_seconds);
		if (m_hazard_memory.remaining <= 0.0f || m_hazard_memory.source.empty())
			m_hazard_memory = {};
	}
	m_prop.validate();
	if (m_definition->brain_schema == "fmb3") {
		if (m_definition->brain_mode != "rules" || m_definition->brain_inherit)
			m_brain_model_v3 = m_env->getMobEnvironment().getMobWorkerPool().loadModelV3(
					m_definition->brain_model,
					fm_mob_behavior_tree::wildlife_profile_name(m_behavior_tree.kind));
		m_brain_model.reset();
		m_brain_model_v2.reset();
	} else if (m_definition->brain_schema == "fmb2") {
		if (m_definition->brain_mode != "rules" || m_definition->brain_inherit)
			m_brain_model_v2 = m_env->getMobEnvironment().getMobWorkerPool().loadModelV2(
					m_definition->brain_model,
					fm_mob_behavior_tree::wildlife_profile_name(m_behavior_tree.kind));
		m_brain_model.reset();
		m_brain_model_v3.reset();
	} else if (m_definition->brain_mode != "rules" || m_definition->brain_inherit) {
		m_brain_model = m_env->getMobEnvironment().getMobWorkerPool().loadModel(
				m_definition->brain_model,
				fm_mob_behavior_tree::wildlife_profile_name(m_behavior_tree.kind));
		m_brain_model_v2.reset();
		m_brain_model_v3.reset();
	}
	const bool brains_enabled =
			m_env->getMobEnvironment().getMobWorkerPool().brainsEnabled();
	if (brains_enabled && m_saved_brain_model && m_definition->brain_schema == "fmb1")
		m_brain_model = std::move(m_saved_brain_model);
	if (brains_enabled && m_saved_brain_model_v2 && m_definition->brain_schema == "fmb2")
		m_brain_model_v2 = std::move(m_saved_brain_model_v2);
	m_properties_sent = false;
	if (m_from_static) {
		m_is_wild = m_saved_is_wild;
		m_wild_age_ms = m_saved_wild_age_ms;
		m_wild_despawn_ms = m_saved_wild_despawn_ms;
		m_breed_cooldown = std::clamp(
				m_saved_breed_cooldown, 0.0f, m_definition->reproduction.cooldown);
		m_breath_remaining = m_has_saved_breath ? std::clamp(m_saved_breath_remaining,
														  0.0f, m_definition->breath_max)
												: m_definition->breath_max;
		m_drowning_damage = m_saved_drowning_damage;
		m_node_contact_damage = m_saved_node_contact_damage;
		m_lava_contact_elapsed = m_saved_lava_contact_elapsed;
		m_lava_habitat_lost = m_saved_lava_habitat_lost;
		m_lava_habitat_escape = m_saved_lava_habitat_escape;
		if (m_lava_habitat_escape) {
			m_lava_habitat_escape_origin =
					intToFloat(m_saved_lava_habitat_escape_origin, BS);
			m_temperature_seeking = true;
		}
		m_out_of_water_elapsed = m_saved_out_of_water_elapsed;
		m_out_of_water_damage = m_saved_out_of_water_damage;
	} else
		m_breath_remaining = m_definition->breath_max;
	m_walk_speed = m_definition->walk_speed;
	m_run_speed = m_definition->run_speed > 0.0f ? m_definition->run_speed
												 : m_definition->walk_speed * 1.35f;
	m_decision_interval = m_definition->decision_interval;
	m_wander = m_definition->wander;
	m_hunger = m_from_static && m_has_saved_level
					   ? std::clamp(m_saved_hunger, 0.0f, m_definition->hunger_max)
					   : std::clamp(m_overrides.initial_hunger.value_or(
											m_definition->hunger_initial),
								 0.0f, m_definition->hunger_max);
	m_water_need = m_from_static && m_has_saved_water_need
						   ? std::clamp(m_saved_water_need, 0.0f, 100.0f)
						   : std::clamp(m_definition->water_initial, 0.0f, 100.0f);
	if (m_definition->water_max <= 0.0f) {
		m_water_need = 0.0f;
		m_has_watering_position = false;
	} else {
		m_water_need = std::min(m_water_need, 100.0f);
	}
	m_stat_values.clear();
	for (const auto &stat : m_definition->stat_defaults)
		m_stat_values.push_back(stat.initial);
	if (m_from_static) {
		for (const auto &[id, value] : m_saved_stat_values) {
			const size_t index = findStat(id);
			if (index < m_stat_values.size())
				m_stat_values[index] =
						std::clamp(value, m_definition->stat_defaults[index].minimum,
								m_definition->stat_defaults[index].maximum);
		}
	} else {
		std::string last_id;
		for (const auto &[id, value] : m_overrides.initial_stats) {
			const size_t index = findStat(id);
			if (!fm_mob_valid_stat_id(id) || !std::isfinite(value) ||
					index >= m_stat_values.size() || (last_id == id && !id.empty())) {
				warningstream << "Native mob '" << m_init_name
							  << "' has invalid initial stat overrides" << std::endl;
				m_prop.static_save = false;
				markForRemoval();
				return;
			}
			last_id = id;
			m_stat_values[index] =
					std::clamp(value, m_definition->stat_defaults[index].minimum,
							m_definition->stat_defaults[index].maximum);
		}
	}
	if (m_from_static && m_has_saved_level) {
		m_level = m_saved_level;
	} else if (m_overrides.level) {
		m_level = std::clamp<u16>(*m_overrides.level,
				std::max(0, m_definition->spawn_min_level),
				std::min(65535, std::max(0, m_definition->spawn_max_level)));
	} else {
		m_level = fm_mob_sample_level(m_env->getServerMap().getSeed(), m_init_name,
				*m_definition, oposToPos(getBasePosition(), BS));
	}
	if (!m_has_home) {
		m_home_position = m_overrides.home.value_or(oposToPos(getBasePosition(), BS));
		m_has_home = true;
	}
	if (!m_has_home_anchor) {
		m_home_anchor = m_home_position;
		m_has_home_anchor = true;
	}
	m_faction = m_overrides.faction.value_or(m_definition->faction);
	m_groups = m_overrides.groups.value_or(m_definition->groups);
	m_ally_alarm_factions = m_definition->ally_factions;
	if (!m_faction.empty())
		m_ally_alarm_factions.push_back(m_faction);
	std::sort(m_ally_alarm_factions.begin(), m_ally_alarm_factions.end());
	m_ally_alarm_factions.erase(
			std::unique(m_ally_alarm_factions.begin(), m_ally_alarm_factions.end()),
			m_ally_alarm_factions.end());
	std::sort(m_groups.begin(), m_groups.end());
	m_groups.erase(std::unique(m_groups.begin(), m_groups.end()), m_groups.end());
	if (m_genome.present) {
		if (!fm_mob_genome::normalize(m_definition->genome, &m_genome)) {
			warningstream << "Native mob '" << m_init_name << "' has invalid saved genome"
						  << std::endl;
			if (m_from_static)
				markForDeactivation();
			else
				markForRemoval();
			return;
		}
	} else if (m_definition->genome.enabled()) {
		fm_mob_genome::founder(m_definition->genome, m_env->getServerMap().getSeed(),
				getGUID(), &m_genome);
	}
	m_food_node_ids.clear();
	for (const std::string &name : m_definition->food_nodes) {
		if (!m_env->getGameDef()->ndef()->getIds(name, m_food_node_ids))
			warningstream << "Native mob '" << m_init_name
						  << "' references unavailable food node '" << name << "'"
						  << std::endl;
	}
	std::sort(m_food_node_ids.begin(), m_food_node_ids.end());
	m_food_node_ids.erase(std::unique(m_food_node_ids.begin(), m_food_node_ids.end()),
			m_food_node_ids.end());
	m_avoid_node_ids.clear();
	for (const std::string &name : m_definition->avoid_nodes) {
		if (!m_env->getGameDef()->ndef()->getIds(name, m_avoid_node_ids))
			warningstream << "Native mob '" << m_init_name
						  << "' references unavailable avoidance node '" << name << "'"
						  << std::endl;
	}
	std::sort(m_avoid_node_ids.begin(), m_avoid_node_ids.end());
	m_avoid_node_ids.erase(std::unique(m_avoid_node_ids.begin(), m_avoid_node_ids.end()),
			m_avoid_node_ids.end());
	m_avoid_soft_node_ids.clear();
	for (const std::string &name : m_definition->avoid_soft_nodes) {
		if (!m_env->getGameDef()->ndef()->getIds(name, m_avoid_soft_node_ids))
			warningstream << "Native mob '" << m_init_name
						  << "' references unavailable soft avoidance node '" << name
						  << "'" << std::endl;
	}
	std::sort(m_avoid_soft_node_ids.begin(), m_avoid_soft_node_ids.end());
	m_avoid_soft_node_ids.erase(
			std::unique(m_avoid_soft_node_ids.begin(), m_avoid_soft_node_ids.end()),
			m_avoid_soft_node_ids.end());
	m_food_node_top_only_ids.clear();
	for (const std::string &name : m_definition->food_nodes_top_only) {
		if (!m_env->getGameDef()->ndef()->getIds(name, m_food_node_top_only_ids))
			warningstream << "Native mob '" << m_init_name
						  << "' references unavailable top-only food node '" << name
						  << "'" << std::endl;
	}
	std::sort(m_food_node_top_only_ids.begin(), m_food_node_top_only_ids.end());
	m_food_node_top_only_ids.erase(
			std::unique(m_food_node_top_only_ids.begin(), m_food_node_top_only_ids.end()),
			m_food_node_top_only_ids.end());
	m_food_node_regrowth.clear();
	for (const auto &[source_name, target_name] : m_definition->food_node_regrowth) {
		content_t source;
		content_t target;
		if (m_env->getGameDef()->ndef()->getId(source_name, source) &&
				m_env->getGameDef()->ndef()->getId(target_name, target)) {
			m_food_node_regrowth.emplace_back(source, target);
		} else {
			warningstream << "Native mob '" << m_init_name
						  << "' has unavailable forage regrowth nodes '" << source_name
						  << "' -> '" << target_name << "'" << std::endl;
		}
	}

	if (m_rng_state == 0)
		m_rng_state = hashGuid(getGUID());
	const float level_steps = static_cast<float>(
			m_level -
			std::min<u16>(m_level, static_cast<u16>(m_definition->spawn_min_level)));
	m_prop.hp_max = static_cast<u16>(std::clamp(
			std::lround(m_prop.hp_max *
						(1.0f + level_steps * m_definition->level_hp_multiplier)),
			1L, 65535L));
	const float speed_scale =
			(1.0f + level_steps * m_definition->level_speed_multiplier) *
			fm_mob_genome::multiplier(m_genome, FmMobGenomeTrait::Speed);
	m_walk_speed = std::clamp(m_definition->walk_speed * speed_scale, 0.0f, 16.0f);
	m_run_speed = std::clamp(
			(m_definition->run_speed > 0.0f ? m_definition->run_speed
											: m_definition->walk_speed * 1.35f) *
					speed_scale,
			0.0f, 24.0f);
	if (m_from_static)
		m_hp = std::min<u16>(m_saved_hp, m_prop.hp_max);
	else
		m_hp = m_prop.hp_max;
	if (m_saved_pending_death_drop) {
		m_hp = 0;
		m_pending_death_drop = true;
		m_death_dispatched = true;
	}
	const float genome_size_scale =
			m_definition->genome.traits[static_cast<std::size_t>(FmMobGenomeTrait::Size)]
							.enabled
					? fm_mob_genome::multiplier(m_genome, FmMobGenomeTrait::Size)
					: 1.0f;
	const float instance_scale =
			m_overrides.visual_scale.value_or(1.0f) * genome_size_scale;
	m_prop.visual_size *= instance_scale;
	const bool scale_collisionbox =
			m_overrides.scale_collisionbox.value_or(false) ||
			m_definition->genome.traits[static_cast<std::size_t>(FmMobGenomeTrait::Size)]
					.enabled;
	if (scale_collisionbox && instance_scale != 1.0f) {
		m_prop.collisionbox.MinEdge *= instance_scale;
		m_prop.collisionbox.MaxEdge *= instance_scale;
		m_prop.selectionbox.MinEdge *= instance_scale;
		m_prop.selectionbox.MaxEdge *= instance_scale;
		m_prop.stepheight *= instance_scale;
		if (!m_from_static) {
			v3opos_t pos = getBasePosition();
			pos.Y += m_prop.collisionbox.MinEdge.Y * (1.0f / instance_scale - 1.0f) * BS;
			setBasePosition(oposToV3f(pos));
		}
	}
	m_decision_timer =
			static_cast<float>(nextRandom() % 1000) / 1000.0f * m_decision_interval;
	refreshDistanceTier();
	const v3bpos_t static_block(m_static_block.X, m_static_block.Y, m_static_block.Z);
	m_env->getMobEnvironment().getMobPopulationIndex().addActive(m_id, m_init_name,
			getGUID(), m_is_wild, getBasePosition(), m_from_static, static_block,
			static_source_position, m_distance_tier, getLegacySourceGUID());

	const bool legacy_npc_state =
			m_init_name == "freeminer:npc" &&
			(m_from_static ? !m_saved_lua_state.empty() : !getInitialState().empty());
	if (m_init_name == "freeminer_villagers:villager" && m_native_lua_instance_added) {
		if (!m_village_id.empty())
			m_env->getScriptIface()->fm_mob_SetStringField(
					m_id, "village_id", m_village_id);
		if (!m_resident_id.empty())
			m_env->getScriptIface()->fm_mob_SetStringField(
					m_id, "resident_id", m_resident_id);
	}
	if (m_instance_callbacks.has_on_activate_callback &&
			(m_init_name != "freeminer:npc" || legacy_npc_state))
		m_env->getScriptIface()->fm_mob_Activate(
				m_id, m_from_static ? m_saved_lua_state : getInitialState(), dtime_s);
	if (m_init_name == "freeminer:npc" && legacy_npc_state) {
		FmMobLegacyNpcState legacy_state;
		if (m_env->getScriptIface()->fm_mob_DeserializeLegacyNpcState(
					m_from_static ? m_saved_lua_state : getInitialState(),
					&legacy_state)) {
			if (!m_earth_citizen && legacy_state.earth_citizen &&
					!legacy_state.earth_home_key.empty()) {
				m_earth_citizen = true;
				m_earth_home_key = std::move(legacy_state.earth_home_key);
			}
			if (m_npc_display_name.empty())
				m_npc_display_name = std::move(legacy_state.display_name);
			if (m_npc_familiar.empty())
				m_npc_familiar = std::move(legacy_state.familiar);
		}
	}
	if (m_init_name == "freeminer_villagers:villager" && m_native_lua_instance_added) {
		if (m_village_id.empty())
			m_village_id =
					m_env->getScriptIface()->fm_mob_GetStringField(m_id, "village_id");
		if (m_resident_id.empty())
			m_resident_id =
					m_env->getScriptIface()->fm_mob_GetStringField(m_id, "resident_id");
		const auto valid_id = [](const std::string &id) {
			return !id.empty() && id.size() <= 64 &&
				   std::all_of(id.begin(), id.end(), [](unsigned char ch) {
					   return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
							  (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
				   });
		};
		if (!valid_id(m_village_id) || !valid_id(m_resident_id)) {
			m_village_id.clear();
			m_resident_id.clear();
		}
	}
	if ((m_init_name == "freeminer:npc" ||
				m_init_name == "freeminer_villagers:villager") &&
			m_native_lua_instance_added) {
		m_env->getScriptIface()->fm_mob_Remove(m_id);
		m_native_lua_instance_added = false;
	}
	if (m_init_name == "freeminer:npc" || m_init_name == "freeminer_villagers:villager")
		// Legacy Lua payload has been imported into native fields above.
		m_saved_lua_state.clear();
	if (!m_definition->npc_name_choices.empty() && !isGone()) {
		std::string display_name = m_npc_display_name;
		if (display_name.empty() || display_name.size() > 64) {
			display_name =
					m_definition->npc_name_choices[nextRandom() %
												   m_definition->npc_name_choices.size()];
		}
		m_npc_display_name = display_name;
		m_prop.nametag = display_name;
		notifyObjectPropertiesModified();
	}
	m_adult_collisionbox = m_prop.collisionbox;
	m_adult_selectionbox = m_prop.selectionbox;
	m_adult_visual_size = m_prop.visual_size;
	if (!isGone() && m_definition->growth_seconds > 0.0f) {
		const float scale = m_from_static
									? (m_has_saved_growth ? m_saved_growth_scale : 1.0f)
									: m_definition->growth_initial_scale;
		if (!m_from_static) {
			v3opos_t pos = getBasePosition();
			pos.Y += (m_adult_collisionbox.MinEdge.Y * (1.0f - scale)) * BS;
			setBasePosition(oposToV3f(pos));
		}
		setGrowthScale(scale);
	}
	if (!m_from_static && !isGone() && !validateSpawnPosition()) {
		m_prop.static_save = false;
		markForRemoval();
		return;
	}
	if (!isGone() && isLogSelected(FmMobTraceFamily::Lifecycle) && verbosestream) {
		const v3pos_t pos = oposToPos(getBasePosition(), BS);
		verbosestream << "[fm_mob] event=activate reason="
					  << (m_from_static ? "restore"
										: (m_is_wild ? "wild_spawn" : "spawn"))
					  << " species=" << m_init_name << " guid=" << getGUID()
					  << " id=" << m_id << " level=" << m_level << " pos_nodes=" << pos.X
					  << "," << pos.Y << "," << pos.Z << std::endl;
	}

	// Follow the world's gravity field and refresh only when changing blocks.
	m_gravity_block = nodeBlockPos(oposToPos(getBasePosition(), BS));
	setAcceleration(m_env->getFallingGravity(m_gravity_block));
	m_has_gravity_block = true;
	m_fall_damage_has_support_state = true;
	m_fall_damage_was_supported =
			!m_prop.physical ||
			(!(m_definition->fall_damage_enabled || m_definition->alarm_on_impact) ||
					hasGroundSupport(getBasePosition()));
}

void FmMobSAO::step(float dtime, bool send_recommended)
{
	if (m_env->getMobEnvironment().isMobFoodTransferCommitPending(getGUID()))
		return;
	FmMobStepTimer step_timer(m_env);
	m_step_water_sampled = false;
	m_step_water_available = false;
	m_step_water_navigation_sampled = false;
	m_step_water_navigable = false;
	const bool was_supported =
			m_fall_damage_has_support_state
					? m_fall_damage_was_supported
					: (!m_prop.physical ||
							  (!(m_definition->fall_damage_enabled ||
									  m_definition->alarm_on_impact)) ||
							  hasGroundSupport(getBasePosition()));
	if (!isGone()) {
		const float bounded_dtime = std::clamp(dtime, 0.0f, 1.0f);
		if (m_pending_death_drop) {
			if (dropCarriedFood(getBasePosition(), true)) {
				m_pending_death_drop = false;
				markForRemoval();
			}
			return;
		}
		m_roost_retry_remaining = std::max(0.0f, m_roost_retry_remaining - bounded_dtime);
		m_brain_shelter_retry_remaining =
				std::max(0.0f, m_brain_shelter_retry_remaining - bounded_dtime);
		continueFoodAction(bounded_dtime);
		m_goal_elapsed += bounded_dtime;
		if (m_goal_elapsed_name != m_current_goal) {
			m_goal_elapsed_name = m_current_goal;
			m_goal_elapsed = 0.0f;
		}
		if (m_brain_future.valid() || m_brain_future_v2.valid() ||
				m_brain_future_v3.valid()) {
			m_brain_pending_remaining =
					std::max(0.0f, m_brain_pending_remaining - bounded_dtime);
		}
		if (isLogSelected(FmMobTraceFamily::Decision) && verbosestream &&
				m_diag_goal_cooldown > 0.0f)
			m_diag_goal_cooldown = std::max(0.0f, m_diag_goal_cooldown - bounded_dtime);
		if (isLogSelected(FmMobTraceFamily::Decision) && verbosestream &&
				m_diag_goal_cooldown <= 0.0f && m_diag_goal_suppressed) {
			verbosestream << "[fm_mob] event=goal_suppressed reason=rate_limit species="
						  << m_init_name << " guid=" << getGUID() << " id=" << m_id
						  << " count=" << m_diag_goal_suppressed
						  << " current=" << m_current_goal << std::endl;
			m_diag_goal_suppressed = 0;
		}
		if (isLogSelected(FmMobTraceFamily::Decision) && tracestream)
			m_diag_trace_elapsed += bounded_dtime;
		if (isLogSelected(FmMobTraceFamily::Decision) && tracestream)
			m_relationship_trace_elapsed += bounded_dtime;
		if (isLogSelected(FmMobTraceFamily::Brain) && tracestream &&
				m_definition->behavior == "rat")
			m_brain_trace_elapsed += bounded_dtime;
		m_hunt_cooldown = std::max(0.0f, m_hunt_cooldown - bounded_dtime);
		m_attack_animation_remaining =
				std::max(0.0f, m_attack_animation_remaining - bounded_dtime);
		m_follow_target_dwell_remaining =
				std::max(0.0f, m_follow_target_dwell_remaining - bounded_dtime);
		m_heat_rest_search_remaining =
				std::max(0.0f, m_heat_rest_search_remaining - bounded_dtime);
		m_heat_rest_validate_remaining =
				std::max(0.0f, m_heat_rest_validate_remaining - bounded_dtime);
		m_hunt_withdraw_remaining =
				std::max(0.0f, m_hunt_withdraw_remaining - bounded_dtime);
		m_water_depth_seek_retry_remaining =
				std::max(0.0f, m_water_depth_seek_retry_remaining - bounded_dtime);
		m_alarm_cooldown = std::max(0.0f, m_alarm_cooldown - bounded_dtime);
		m_breed_cooldown = std::max(0.0f, m_breed_cooldown - bounded_dtime);
		m_mate_retry_remaining = std::max(0.0f, m_mate_retry_remaining - bounded_dtime);
		if (m_gestation_started)
			m_gestation_remaining = std::max(0.0f, m_gestation_remaining - bounded_dtime);
		m_mate_remaining = std::max(0.0f, m_mate_remaining - bounded_dtime);
		if (m_mate_id != 0 && m_mate_remaining <= 0.0f)
			failBirth("mate_timeout");
		if (!m_retaliation_target_guid.empty()) {
			m_retaliation_remaining =
					std::max(0.0f, m_retaliation_remaining - bounded_dtime);
			if (m_retaliation_remaining <= 0.0f) {
				if (m_hunt_target_id == m_retaliation_target_id &&
						m_hunt_target_guid == m_retaliation_target_guid)
					cancelHunt(false, "retaliation_expired");
				clearRetaliation();
			}
		}
		m_threat_memory_remaining =
				std::max(0.0f, m_threat_memory_remaining - bounded_dtime);
		updateAttackerMemories(bounded_dtime);
		for (auto &failure : m_failed_food)
			failure.remaining -= bounded_dtime;
		for (auto &failure : m_failed_hunts)
			failure.second -= bounded_dtime;
		m_last_prey_memory_remaining =
				std::max(0.0f, m_last_prey_memory_remaining - bounded_dtime);
		if (m_last_prey_memory_remaining <= 0.0f)
			m_has_last_prey_memory = false;
		m_failed_food.erase(std::remove_if(m_failed_food.begin(), m_failed_food.end(),
									[](const FailedFoodMemory &failure) {
										return failure.remaining <= 0.0f;
									}),
				m_failed_food.end());
		m_failed_hunts.erase(
				std::remove_if(m_failed_hunts.begin(), m_failed_hunts.end(),
						[](const auto &failure) { return failure.second <= 0.0f; }),
				m_failed_hunts.end());
		if (m_hunt_target_id) {
			m_hunt_remaining = std::max(0.0f, m_hunt_remaining - bounded_dtime);
			m_hunt_warning_remaining =
					std::max(0.0f, m_hunt_warning_remaining - bounded_dtime);
			const bool hunt_exhausted = m_hunt_remaining <= 0.0f ||
										getBasePosition().getDistanceFrom(m_hunt_origin) >
												m_definition->hunt_leash * BS;
			if (hunt_exhausted) {
				m_hunt_recovery_remaining = std::max(
						m_hunt_recovery_remaining, m_definition->hunt_recovery_seconds);
				m_has_hunt_recovery_position = false;
				cancelHunt(true, "hunt_timeout_or_leash");
			}
		}
		m_path_retry_timer = std::max(0.0f, m_path_retry_timer - bounded_dtime);
		m_path_lifetime = std::max(0.0f, m_path_lifetime - bounded_dtime);
		m_wander_remaining = std::max(0.0f, m_wander_remaining - bounded_dtime);
		m_flight_cooldown = std::max(0.0f, m_flight_cooldown - bounded_dtime);
		m_jump_cooldown = std::max(0.0f, m_jump_cooldown - bounded_dtime);
		if (m_is_jumping) {
			m_jump_remaining -= bounded_dtime;
			if (m_jump_remaining <= 0.0f) {
				m_is_jumping = false;
				m_is_dropping = false;
			}
		}
		m_engagement_timer = std::max(0.0f, m_engagement_timer - bounded_dtime);
		m_den_search_timer = std::max(0.0f, m_den_search_timer - bounded_dtime);
		m_den_cache_refresh_timer =
				std::max(0.0f, m_den_cache_refresh_timer - bounded_dtime);
		m_food_cooldown = std::max(0.0f, m_food_cooldown - bounded_dtime);
		m_breath_escape_search_remaining =
				std::max(0.0f, m_breath_escape_search_remaining - bounded_dtime);
		m_water_rescue_search_remaining =
				std::max(0.0f, m_water_rescue_search_remaining - bounded_dtime);
		m_comfort_goal_remaining =
				std::max(0.0f, m_comfort_goal_remaining - bounded_dtime);
		m_comfort_search_remaining =
				std::max(0.0f, m_comfort_search_remaining - bounded_dtime);
		for (auto &failure : m_failed_comfort_goals)
			failure.second -= bounded_dtime;
		m_failed_comfort_goals.erase(
				std::remove_if(m_failed_comfort_goals.begin(),
						m_failed_comfort_goals.end(),
						[](const auto &failure) { return failure.second <= 0.0f; }),
				m_failed_comfort_goals.end());
		for (auto &failure : m_failed_breath_escape_goals)
			failure.remaining -= bounded_dtime;
		m_failed_breath_escape_goals.erase(
				std::remove_if(m_failed_breath_escape_goals.begin(),
						m_failed_breath_escape_goals.end(),
						[](const auto &failure) { return failure.remaining <= 0.0f; }),
				m_failed_breath_escape_goals.end());
		if (m_has_periodic_stats) {
			FmMobPhaseTimer timer(m_env, FmMobTimingPhase::Stats);
			updateStats(bounded_dtime);
		}
		{
			FmMobPhaseTimer timer(m_env, FmMobTimingPhase::Weather);
			updateWeather(bounded_dtime);
		}
		{
			FmMobPhaseTimer timer(m_env, FmMobTimingPhase::Breathing);
			updateBreathing(bounded_dtime);
		}
		m_distance_tier_timer += bounded_dtime;
		m_perception_timer += bounded_dtime;
		m_hazard_snapshot_timer += bounded_dtime;
		const float tier_update_interval =
				m_env->getMobEnvironment().getMobTierSettings().updateInterval();
		if (m_distance_tier_timer >= tier_update_interval) {
			m_distance_tier_timer =
					std::fmod(m_distance_tier_timer, tier_update_interval);
			refreshDistanceTier();
		}
		if (m_is_wild) {
			const u32 elapsed_ms = static_cast<u32>(std::lround(bounded_dtime * 1000.0f));
			m_wild_age_ms = std::min<u32>(std::numeric_limits<u32>::max() - elapsed_ms,
									m_wild_age_ms) +
							elapsed_ms;
			if (m_wild_age_ms >= FM_MOB_WILD_MIN_AGE_MS) {
				// fm:
				const float despawn_cutoff =
						m_wild_despawn_ms > 0 ? FM_MOB_WILD_DESPAWN_DISTANCE -
														FM_MOB_WILD_DESPAWN_HYSTERESIS
											  : FM_MOB_WILD_DESPAWN_DISTANCE;
				// ===
				if (m_nearest_player_distance > despawn_cutoff) {
					m_wild_despawn_ms = std::min<u32>(
							FM_MOB_WILD_DESPAWN_GRACE_MS, m_wild_despawn_ms + elapsed_ms);
					if (m_wild_despawn_ms >= FM_MOB_WILD_DESPAWN_GRACE_MS)
						markForRemoval();
				} else {
					m_wild_despawn_ms = 0;
				}
			}
		}
		m_decision_timer += bounded_dtime;
		if (!m_is_jumping && !m_decision_queued &&
				m_decision_timer >= m_decision_interval) {
			m_decision_queued = m_env->getMobEnvironment().queueMobDecision(
					m_id, getGUID(), m_distance_tier, m_is_wild);
			// A full global queue must not make every rejected mob retry each
			// physics frame and let early active-object slots monopolize openings.
			m_decision_timer = std::fmod(m_decision_timer, m_decision_interval);
		}
		if (m_flight_timer > 0.0f) {
			m_flight_timer -= bounded_dtime;
			if (m_flight_timer <= 0.0f) {
				v3f velocity = getVelocity();
				velocity.Y = std::min(velocity.Y, -0.25f * BS);
				setVelocity(velocity);
			}
		}
		{
			FmMobPhaseTimer timer(m_env, FmMobTimingPhase::MovementControl);
			updateFlightMovement(bounded_dtime);
		}
		if (m_is_jumping) {
			v3f velocity = getVelocity();
			const v3opos_t remaining = m_jump_landing - getBasePosition();
			const float forward = static_cast<float>(
					remaining.X * m_jump_direction.X + remaining.Z * m_jump_direction.Z);
			const float speed =
					dtime > 0.0f ? std::clamp(forward / dtime, 0.0f, m_jump_speed) : 0.0f;
			velocity.X = m_jump_direction.X * speed;
			velocity.Z = m_jump_direction.Z * speed;
			setVelocity(velocity);
		}
		if (m_prop.physical && !m_is_flying && !m_is_jumping) {
			v3f velocity = getVelocity();
			const bool walking_to_shore = isWalkingToShore();
			const bool water_movement = usesWaterMovement();
			v3f direction(velocity.X,
					water_movement && !walking_to_shore ? velocity.Y : 0.0f, velocity.Z);
			if (direction.getLengthSQ() > 0.0001f) {
				direction.normalize();
				if (!canWalkToward(direction) && !tryStartJump(direction) &&
						!tryStartDrop(direction)) {
					velocity.X = velocity.Z = 0.0f;
					if (water_movement)
						velocity.Y = 0.0f;
					setVelocity(velocity);
					m_decision_timer = m_decision_interval;
					m_wander_remaining = 0.0f;
					m_last_decision_failure =
							water_movement ? "unsafe_water" : "unsafe_ground";
				}
			}
		}

		const v3bpos_t block = nodeBlockPos(oposToPos(getBasePosition(), BS));
		// The per-step contact sample provides this pose's amphibious water state;
		// movement/collision has not changed it before this gravity update.
		const bool in_water = m_step_water_navigation_sampled && m_step_water_navigable;
		if (m_definition->swims || (m_definition->amphibious && in_water)) {
			setAcceleration(in_water ? v3f(0, 0, 0) : m_env->getFallingGravity(block));
			m_gravity_block = block;
			m_has_gravity_block = true;
		} else {
			const bool powered_bird_flight = m_definition->behavior == "bird" &&
											 m_is_flying && m_flight_timer > 0.0f;
			if (powered_bird_flight) {
				if (!m_flight_gravity_disabled)
					setAcceleration(v3f(0.0f, 0.0f, 0.0f));
				m_flight_gravity_disabled = true;
			} else if (m_flight_gravity_disabled || !m_has_gravity_block ||
					   block != m_gravity_block) {
				setAcceleration(m_env->getFallingGravity(block));
				m_flight_gravity_disabled = false;
				m_gravity_block = block;
				m_has_gravity_block = true;
			}
		}
	}

	const v3opos_t amphibious_sample_position = getBasePosition();
	const aabb3f amphibious_sample_box = m_prop.collisionbox;
	CollisionMoveResult movement;
	{
		FmMobPhaseTimer timer(m_env, FmMobTimingPhase::Physics);
		stepWithCollision(dtime, send_recommended, &movement);
	}
	const aabb3f &current_collisionbox = m_prop.collisionbox;
	if (m_definition->amphibious &&
			(getBasePosition() != amphibious_sample_position ||
					current_collisionbox.MinEdge != amphibious_sample_box.MinEdge ||
					current_collisionbox.MaxEdge != amphibious_sample_box.MaxEdge))
		updateAmphibiousMode(getBasePosition(), current_collisionbox);
	applyFallDamage(movement, was_supported);
	if (m_is_jumping && movement.touching_ground && getVelocity().Y <= 0.0f &&
			(!m_is_dropping || (getBasePosition().Y <= m_jump_landing.Y + 0.1f * BS &&
									   hasGroundSupport(getBasePosition())))) {
		m_is_jumping = false;
		m_is_dropping = false;
		m_jump_cooldown = 0.4f;
		m_decision_timer = m_decision_interval;
		m_wander_remaining = 0.0f;
	}
	if (movement.collides) {
		for (const CollisionInfo &collision : movement.collisions) {
			if (m_is_flying && collision.axis == COLLISION_AXIS_Y) {
				if (collision.old_speed.Y < 0.0f) {
					m_is_flying = false;
					m_flight_timer = 0.0f;
					m_has_flight_landing = false;
					m_has_flight_waypoint = false;
					m_flight_route.clear();
					m_flight_route_index = 0;
					m_decision_timer = m_decision_interval;
				} else if (collision.old_speed.Y > 0.0f) {
					m_flight_timer = 0.0f;
				}
			}
			if (collision.axis == COLLISION_AXIS_X ||
					collision.axis == COLLISION_AXIS_Z) {
				m_decision_timer = m_decision_interval;
				m_wander_remaining = 0.0f;
				break;
			}
		}
	}
	if (!isGone() && m_static_exists && isStaticAllowed()) {
		m_static_sync_timer += std::clamp(dtime, 0.0f, 1.0f);
		if (m_static_sync_timer >= 30.0f) {
			m_static_sync_timer = std::fmod(m_static_sync_timer, 30.0f);
			syncStaticState();
		}
	}
	if (!isGone() && m_definition->animation_idle_fps > 0.0f &&
			m_definition->animation_walk_fps > 0.0f) {
		const v3f velocity = getVelocity();
		const bool settled_roost =
				m_definition->roost_animation_fps > 0.0f && m_current_goal == "roost" &&
				m_has_roost_position && !m_is_flying &&
				getBasePosition().getDistanceFrom(m_roost_position) <= 0.75f * BS &&
				velocity.X * velocity.X + velocity.Z * velocity.Z < 0.01f * BS * BS;
		const float vertical_speed_sq =
				usesWaterMovement() ? velocity.Y * velocity.Y : 0.0f;
		const bool running =
				m_definition->animation_run_fps > 0.0f &&
				velocity.X * velocity.X + velocity.Z * velocity.Z >
						m_walk_speed * m_walk_speed * BS * BS * 1.15f * 1.15f;
		const float horizontal_speed_sq =
				velocity.X * velocity.X + velocity.Z * velocity.Z;
		const int state = [&]() -> int {
			if (m_attack_animation_remaining > 0.0f &&
					m_definition->animation_attack_fps > 0.0f)
				return 3;
			if (settled_roost)
				return 2;
			if (m_sleep_pose_requested && m_task_movement_status == "arrived" &&
					!m_is_flying && !m_is_jumping &&
					horizontal_speed_sq < 0.01f * BS * BS)
				return 6;
			if (m_is_flying && m_definition->animation_flight_fps > 0.0f)
				return 5;
			if (running)
				return 4;
			return horizontal_speed_sq + vertical_speed_sq > 0.01f * BS * BS ||
				   m_is_flying;
		}();
		if (state != m_animation_state) {
			scene::TrackAnimSpec animation;
			animation.setFrameRange(state == 5	 ? m_definition->animation_flight_start
									: state == 4 ? m_definition->animation_run_start
									: state == 3 ? m_definition->animation_attack_start
									: state == 6 ? m_definition->animation_sleep_start
									: state == 2 ? m_definition->roost_animation_start
									: state		 ? m_definition->animation_walk_start
												 : m_definition->animation_idle_start,
					state == 5	 ? m_definition->animation_flight_end
					: state == 4 ? m_definition->animation_run_end
					: state == 3 ? m_definition->animation_attack_end
					: state == 6 ? m_definition->animation_sleep_end
					: state == 2 ? m_definition->roost_animation_end
					: state		 ? m_definition->animation_walk_end
								 : m_definition->animation_idle_end);
			animation.fps = state == 5	 ? m_definition->animation_flight_fps
							: state == 4 ? m_definition->animation_run_fps
							: state == 3 ? m_definition->animation_attack_fps
							: state == 6 ? m_definition->animation_sleep_fps
							: state == 2 ? m_definition->roost_animation_fps
							: state		 ? m_definition->animation_walk_fps
										 : m_definition->animation_idle_fps;
			animation.loop = state != 3 && state != 6;
			setAnimation(static_cast<u16>(0), animation);
			m_animation_state = state;
		}
	}
}
