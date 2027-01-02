#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

void FmMobSAO::setGrowthScale(float scale)
{
	m_growth_scale = scale;
	m_has_periodic_stats = m_definition->water_max > 0.0f ||
						   m_definition->hunger_max > 0.0f ||
						   !m_definition->stat_defaults.empty() ||
						   (m_definition->growth_seconds > 0.0f && scale < 1.0f);
	m_prop.collisionbox.MinEdge = m_adult_collisionbox.MinEdge * scale;
	m_prop.collisionbox.MaxEdge = m_adult_collisionbox.MaxEdge * scale;
	m_prop.selectionbox.MinEdge = m_adult_selectionbox.MinEdge * scale;
	m_prop.selectionbox.MaxEdge = m_adult_selectionbox.MaxEdge * scale;
	m_prop.visual_size = m_adult_visual_size * scale;
	notifyObjectPropertiesModified();
}

void FmMobSAO::updateGrowth(float elapsed)
{
	if (m_definition->growth_seconds <= 0.0f || m_growth_scale >= 1.0f)
		return;
	const u32 duration =
			static_cast<u32>(std::ceil(m_definition->growth_seconds * 1000.0f));
	const u32 delta = static_cast<u32>(std::lround(elapsed * 1000.0f));
	const u32 candidate_age = std::min(duration, m_growth_age_ms + delta);
	const float progress = static_cast<float>(candidate_age) / duration;
	const float scale = m_definition->growth_initial_scale +
						(1.0f - m_definition->growth_initial_scale) * progress;
	if (scale <= m_growth_scale || (scale < 1.0f && scale - m_growth_scale < 0.025f)) {
		// Accumulate age until there is enough progress for a physical size step.
		m_growth_age_ms = candidate_age;
		return;
	}
	if (isAttached() || m_is_flying)
		return;
	v3opos_t pos = getBasePosition();
	pos.Y += (m_adult_collisionbox.MinEdge.Y * (m_growth_scale - scale)) * BS;
	aabb3f box = m_adult_collisionbox;
	box.MinEdge *= scale;
	box.MaxEdge *= scale;
	if (m_prop.physical) {
		if (m_definition->swims && !canSwimAt(pos, box))
			return;
		if (!m_definition->swims && !(m_definition->amphibious && canSwimAt(pos, box))) {
			const float margin = 0.02f * BS;
			const opos_t bottom = pos.Y + box.MinEdge.Y * BS;
			for (opos_t x : {pos.X + box.MinEdge.X * BS + margin,
						 pos.X + box.MaxEdge.X * BS - margin}) {
				for (opos_t z : {pos.Z + box.MinEdge.Z * BS + margin,
							 pos.Z + box.MaxEdge.Z * BS - margin}) {
					if (!mobHasSupport(m_env->getMap(), v3opos_t(x, bottom, z)))
						return;
				}
			}
		}
		aabb3f scaled_box = box;
		scaled_box.MinEdge *= BS;
		scaled_box.MaxEdge *= BS;
		if (collision_check_intersection(m_env, m_env->getGameDef(), scaled_box,
					oposToV3f(pos), this, m_prop.collideWithObjects))
			return;
	}
	setGrowthScale(scale);
	m_growth_age_ms = candidate_age;
	moveTo(oposToV3f(pos), true);
}

void FmMobSAO::updateStats(float dtime)
{
	m_stats_timer += dtime;
	if (m_stats_timer < m_stats_interval)
		return;
	const float elapsed = std::min(m_stats_timer, 4.0f);
	m_stats_timer = std::fmod(m_stats_timer, m_stats_interval);
	updateGrowth(elapsed);
	const float metabolism =
			m_definition->genome
							.traits[static_cast<std::size_t>(
									FmMobGenomeTrait::Metabolism)]
							.enabled
					? fm_mob_genome::multiplier(m_genome, FmMobGenomeTrait::Metabolism)
					: 1.0f;
	if (m_definition->water_max > 0.0f) {
		m_water_need = std::clamp(
				m_water_need + m_definition->water_drain * metabolism * elapsed, 0.0f,
				100.0f);
		if (m_definition->water_damage > 0.0f &&
				m_water_need >= m_definition->water_max *
										m_definition->water_damage_start_fraction) {
			m_water_damage += m_definition->water_damage * elapsed;
			const int damage = static_cast<int>(m_water_damage);
			if (damage > 0) {
				m_water_damage -= damage;
				setHP(static_cast<s32>(getHP()) - damage,
						PlayerHPChangeReason(PlayerHPChangeReason::NODE_DAMAGE));
			}
		} else if (m_water_need <
				   m_definition->water_max * m_definition->water_damage_start_fraction) {
			m_water_damage = 0.0f;
		}
	}
	for (size_t i = 0;
			i < std::min(m_stat_values.size(), m_definition->stat_defaults.size()); ++i) {
		const auto &stat = m_definition->stat_defaults[i];
		m_stat_values[i] = std::clamp(
				m_stat_values[i] + stat.rate * elapsed, stat.minimum, stat.maximum);
	}
	if (m_definition->hunger_max > 0.0f) {
		m_hunger = std::max(
				0.0f, m_hunger - m_definition->hunger_drain * metabolism * elapsed);
		if (m_hunger == 0.0f && m_definition->starvation_damage > 0.0f) {
			m_starvation_damage += m_definition->starvation_damage * elapsed;
			const int damage = static_cast<int>(m_starvation_damage);
			if (damage > 0) {
				m_starvation_damage -= damage;
				setHP(static_cast<s32>(getHP()) - damage,
						PlayerHPChangeReason(PlayerHPChangeReason::NODE_DAMAGE));
			}
		}
	}
}

bool FmMobSAO::seekWater(const v3opos_t &position)
{
	if (!m_env || m_definition->water_max <= 0.0f ||
			m_definition->water_drink_amount <= 0.0f || m_definition->swims ||
			m_water_need < m_definition->water_max * m_definition->water_seek_fraction)
		return false;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	auto valid_water = [&](const v3pos_t &water_pos, v3pos_t *bank_pos) {
		const MapNode water = m_env->getMap().getNodeTry(water_pos);
		const ContentFeatures &water_features = ndef->get(water);
		if (water.getContent() == CONTENT_IGNORE ||
				water_features.liquid_type == LIQUID_NONE ||
				water_features.getGroup("water") <= 0 ||
				water_features.getGroup("mob_water_unfit") > 0 ||
				water_features.getGroup("lava") > 0 ||
				water_features.damage_per_second > 0)
			return false;
		const int tagged_quality = water_features.getGroup("mob_water_quality");
		const float quality = tagged_quality > 0
									  ? static_cast<float>(std::min(tagged_quality, 100))
									  : 100.0f;
		if (quality < m_definition->water_min_quality)
			return false;
		float nearest_bank_distance = std::numeric_limits<float>::max();
		bool found_bank = false;
		for (const v3pos_t &offset : {v3pos_t(1, 0, 0), v3pos_t(-1, 0, 0),
					 v3pos_t(0, 0, 1), v3pos_t(0, 0, -1)}) {
			const v3pos_t bank = water_pos + offset;
			const MapNode floor = m_env->getMap().getNodeTry(bank + v3pos_t(0, -1, 0));
			const MapNode feet = m_env->getMap().getNodeTry(bank);
			const MapNode head = m_env->getMap().getNodeTry(bank + v3pos_t(0, 1, 0));
			if (floor.getContent() == CONTENT_IGNORE ||
					feet.getContent() == CONTENT_IGNORE ||
					head.getContent() == CONTENT_IGNORE || !ndef->get(floor).walkable ||
					ndef->get(feet).walkable || ndef->get(head).walkable ||
					ndef->get(feet).liquid_type != LIQUID_NONE ||
					ndef->get(head).liquid_type != LIQUID_NONE ||
					ndef->get(floor).damage_per_second > 0 ||
					ndef->get(feet).damage_per_second > 0 ||
					ndef->get(head).damage_per_second > 0)
				continue;
			const float bank_distance =
					static_cast<float>(position.getDistanceFrom(intToFloat(bank, BS)));
			if (bank_distance < nearest_bank_distance) {
				nearest_bank_distance = bank_distance;
				*bank_pos = bank;
				found_bank = true;
			}
		}
		return found_bank;
	};
	if (m_has_watering_position) {
		v3pos_t bank;
		if (!valid_water(m_watering_position, &bank) ||
				position.getDistanceFrom(intToFloat(bank, BS)) >
						m_definition->water_seek_radius * BS * 1.5f) {
			m_has_watering_position = false;
			m_water_search_remaining = 1.0f;
		} else if (position.getDistanceFrom(intToFloat(bank, BS)) <= 1.25f * BS) {
			m_water_need =
					std::max(0.0f, m_water_need - m_definition->water_drink_amount);
			m_current_goal = "drink";
			m_path.clear();
			v3f velocity = getVelocity();
			velocity.X = velocity.Z = 0.0f;
			setVelocity(velocity);
			persistStaticState();
			return true;
		} else if (m_current_goal == "seek_water" && m_path_failed) {
			m_has_watering_position = false;
			m_water_search_remaining = 3.0f;
			return false;
		}
	}
	if (!m_has_watering_position) {
		if (m_water_search_remaining > 0.0f) {
			m_water_search_remaining =
					std::max(0.0f, m_water_search_remaining - m_decision_interval);
			return false;
		}
		const v3pos_t center = oposToPos(position, BS);
		const int radius = std::clamp(
				static_cast<int>(std::ceil(m_definition->water_seek_radius)), 1, 32);
		for (int ring = 0; ring <= radius && !m_has_watering_position; ++ring) {
			float best_distance = std::numeric_limits<float>::max();
			for (int dx = -ring; dx <= ring; ++dx) {
				for (int dz = -ring; dz <= ring; ++dz) {
					if (std::max(std::abs(dx), std::abs(dz)) != ring ||
							dx * dx + dz * dz > radius * radius)
						continue;
					for (const int dy : {0, 1, -1, 2, -2}) {
						const v3pos_t water = center + v3pos_t(dx, dy, dz);
						v3pos_t bank;
						if (!valid_water(water, &bank))
							continue;
						const float distance =
								position.getDistanceFrom(intToFloat(bank, BS));
						if (distance < best_distance) {
							best_distance = distance;
							m_watering_position = water;
							m_has_watering_position = true;
						}
					}
				}
			}
		}
	}
	if (!m_has_watering_position) {
		m_water_search_remaining = 3.0f;
		return false;
	}
	v3pos_t bank;
	if (!valid_water(m_watering_position, &bank)) {
		m_has_watering_position = false;
		m_water_search_remaining = 1.0f;
		return false;
	}
	m_current_goal = "seek_water";
	moveToward(intToFloat(bank, BS), false);
	return true;
}

void FmMobSAO::updateWeather(float dtime)
{
	const v3opos_t mob_position = getBasePosition();
	const v3pos_t contact_pos = oposToPos(mob_position, BS);
	if (m_definition->lava_habitat_radius > 0.0f) {
		m_lava_habitat_check_timer -= dtime;
		if (m_lava_habitat_check_timer <= 0.0f) {
			m_lava_habitat_check_timer = 5.0f;
			bool sample_available = false;
			const bool has_lava = sampleNearbyLava(
					static_cast<pos_t>(std::ceil(m_definition->lava_habitat_radius)),
					&sample_available);
			if (sample_available) {
				if (has_lava) {
					const bool habitat_restored = m_lava_habitat_lost;
					m_lava_habitat_lost = false;
					if (m_lava_habitat_escape) {
						m_lava_habitat_escape = false;
						m_temperature_seeking = false;
						m_has_comfort_goal = false;
						m_path.clear();
					}
					if (habitat_restored &&
							isLogSelected(FmMobTraceFamily::Environment) && tracestream)
						tracestream
								<< "[fm_mob] event=lava_habitat state=restored species="
								<< m_init_name << " guid=" << getGUID() << " id=" << m_id
								<< " radius=" << m_definition->lava_habitat_radius
								<< " pos=" << contact_pos.X << ',' << contact_pos.Y << ','
								<< contact_pos.Z << std::endl;
				} else if (!m_lava_habitat_lost) {
					m_lava_habitat_lost = true;
					m_lava_habitat_escape = true;
					m_lava_habitat_escape_origin = mob_position;
					m_temperature_seeking = true;
					m_comfort_seek_elapsed = 0.0f;
					m_comfort_dwell_elapsed = 0.0f;
					m_comfort_search_remaining = 0.0f;
					m_has_comfort_goal = false;
					m_path.clear();
					if (isLogSelected(FmMobTraceFamily::Environment) && tracestream)
						tracestream
								<< "[fm_mob] event=lava_habitat state=lost species="
								<< m_init_name << " guid=" << getGUID() << " id=" << m_id
								<< " radius=" << m_definition->lava_habitat_radius
								<< " pos=" << contact_pos.X << ',' << contact_pos.Y << ','
								<< contact_pos.Z << std::endl;
				}
			}
		}
	}
	const bool weather_enabled = m_definition->cold_damage_rate > 0.0f ||
								 m_definition->hot_damage_rate > 0.0f ||
								 m_definition->water_cold_damage_rate > 0.0f ||
								 m_definition->water_hot_damage_rate > 0.0f ||
								 m_definition->temperature_seek;
	const bool sample_water = weather_enabled || m_definition->lava_contact_grace > 0.0f;
	const bool sample_breathing_water =
			m_definition->breathes_in_water && !m_definition->breathes_in_air;
	const bool sample_immersion = sample_water || sample_breathing_water;
	const bool sample_lava = sample_water;
	const bool sample_water_movement = m_definition->amphibious || m_definition->swims;
	const v3bpos_t contact_block = nodeBlockPos(contact_pos);
	bool contact_sample_due = false;
	if (!m_definition->contact_damage_immune) {
		m_node_contact_sample_timer += dtime;
		contact_sample_due = !m_contact_sample_attempted ||
							 contact_block != m_last_contact_block ||
							 m_node_contact_sample_timer >= 1.0f;
	}
	ContactStateSample contact_sample;
	if (sample_immersion || sample_lava || contact_sample_due || sample_water_movement) {
		contact_sample = sampleContactState(mob_position, sample_immersion, sample_lava,
				contact_sample_due, false, sample_water_movement);
	}
	if (sample_immersion) {
		m_step_water_sampled = true;
		m_step_water_available = contact_sample.water_available;
		m_step_water_immersion = contact_sample.immersion;
	}
	if (sample_water_movement) {
		m_step_water_navigation_sampled = true;
		m_step_water_navigable = contact_sample.water_navigable;
	}
	if (m_definition->amphibious)
		m_amphibious_in_water = contact_sample.water_navigable;
	const bool was_lava_contact = m_lava_contact;
	const bool lava_contact = sample_lava && contact_sample.lava_contact;
	const bool lava_changed = lava_contact != was_lava_contact;
	m_lava_contact = lava_contact;
	if (lava_contact)
		m_lava_contact_elapsed = std::min(60.0f, m_lava_contact_elapsed + dtime);
	else
		m_lava_contact_elapsed = 0.0f;
	const bool lava_grace = lava_contact && m_definition->lava_contact_grace > 0.0f &&
							m_lava_contact_elapsed <= m_definition->lava_contact_grace;
	const float lava_damage_fraction =
			lava_contact && m_definition->lava_contact_grace > 0.0f && dtime > 0.0f
					? std::clamp((m_lava_contact_elapsed -
										 m_definition->lava_contact_grace) /
										 dtime,
							  0.0f, 1.0f)
					: 1.0f;
	const auto apply_contact_damage = [&] {
		const int damage = static_cast<int>(m_node_contact_damage);
		if (damage > 0) {
			const float accumulated_contact = m_node_contact_damage;
			m_node_contact_damage -= damage;
			rememberHazard(contact_pos, "node_contact", damage);
			setHP(static_cast<s32>(getHP()) - damage,
					PlayerHPChangeReason(PlayerHPChangeReason::NODE_DAMAGE));
			if (isLogSelected(FmMobTraceFamily::Environment) && tracestream)
				tracestream << "[fm_mob] event=environment_damage reason=node_contact"
							<< " species=" << m_init_name << " guid=" << getGUID()
							<< " id=" << m_id << " seq=" << m_diag_decision_sequence
							<< " damage=" << damage
							<< " contact_rate=" << m_last_node_contact_rate
							<< " contact_exposure=" << accumulated_contact
							<< " pos=" << contact_pos.X << ',' << contact_pos.Y << ','
							<< contact_pos.Z << std::endl;
		}
	};
	if (!m_definition->contact_damage_immune) {
		if (contact_sample_due) {
			m_last_node_contact_rate = contact_sample.contact_available
											   ? contact_sample.node_contact_damage
											   : 0.0f;
			m_contact_sample_attempted = true;
			m_last_contact_block = contact_block;
			m_node_contact_sample_timer = std::fmod(m_node_contact_sample_timer, 1.0f);
		}
		if (lava_grace) {
			// Contact exposure accumulated from the lava node itself is covered by
			// the species' short grace window. Other contact damage resumes after it.
			m_node_contact_damage = 0.0f;
		} else if (m_last_node_contact_rate > 0.0f) {
			const float active_contact_fraction =
					lava_contact && m_definition->lava_contact_grace > 0.0f
							? lava_damage_fraction
							: 1.0f;
			m_node_contact_damage +=
					m_last_node_contact_rate * dtime * active_contact_fraction;
		}
	}
	if (m_definition->cold_damage_rate <= 0.0f && m_definition->hot_damage_rate <= 0.0f &&
			m_definition->water_cold_damage_rate <= 0.0f &&
			m_definition->water_hot_damage_rate <= 0.0f &&
			!m_definition->temperature_seek && m_definition->lava_contact_grace <= 0.0f) {
		apply_contact_damage();
		return;
	}
	m_weather_timer += dtime;
	const v3pos_t pos = contact_pos;
	const v3bpos_t block_pos = nodeBlockPos(pos);
	const bool water_available = contact_sample.water_available;
	const float immersion = contact_sample.immersion;
	m_water_liquid_heat_offset = contact_sample.liquid_heat_offset;
	if (!water_available) {
		m_has_water_immersion = false;
		m_has_heat_sample = false;
		apply_contact_damage();
		return;
	}
	const bool medium_changed =
			!m_has_water_immersion || std::abs(immersion - m_water_immersion) > 0.001f;
	m_water_immersion = immersion;
	m_has_water_immersion = true;
	const bool block_changed =
			!m_weather_sample_attempted || block_pos != m_last_heat_block;
	if (block_changed || medium_changed || lava_changed ||
			m_weather_timer >= m_weather_interval) {
		m_weather_timer = std::fmod(m_weather_timer, m_weather_interval);
		m_weather_sample_attempted = true;
		m_last_heat_block = block_pos;
		m_has_heat_sample = false;
		float heat = 0.0f;
		if (!sampleHeatAt(pos, &heat)) {
			apply_contact_damage();
			return;
		}
		m_last_heat = lava_contact ? std::max(heat, m_definition->lava_heat_floor) : heat;
		m_has_heat_sample = true;
		m_water_depth = 0.0f;
		m_has_water_depth = false;
		if (immersion > 0.0f && m_definition->water_depth_heat_per_node != 0.0f)
			m_has_water_depth = sampleWaterDepth(mob_position, &m_water_depth);
	}
	if (!m_has_heat_sample) {
		apply_contact_damage();
		return;
	}
	if (m_definition->home_rest_hot_above > 0.0f) {
		if (m_last_heat >= m_definition->home_rest_hot_above)
			m_heat_resting = true;
		else if (m_last_heat <= m_definition->home_rest_hot_above - 2.0f)
			m_heat_resting = false;
	}
	float damage_rate = 0.0f;
	const float air_fraction = std::max(0.0f, 1.0f - m_water_immersion);
	if (m_definition->cold_damage_rate > 0.0f && m_last_heat < m_definition->cold_below)
		damage_rate += m_definition->cold_damage_rate * air_fraction;
	if (m_definition->hot_damage_rate > 0.0f && m_last_heat > m_definition->hot_above)
		damage_rate += m_definition->hot_damage_rate * air_fraction;
	if (m_water_immersion > 0.0f) {
		const float water_heat =
				m_last_heat + m_definition->water_heat_offset +
				m_water_liquid_heat_offset +
				(m_has_water_depth
								? m_water_depth * m_definition->water_depth_heat_per_node
								: 0.0f);
		if (m_definition->water_cold_damage_rate > 0.0f &&
				water_heat < m_definition->water_cold_below)
			damage_rate += m_definition->water_cold_damage_rate * m_water_immersion;
		if (m_definition->water_hot_damage_rate > 0.0f &&
				water_heat > m_definition->water_hot_above)
			damage_rate += m_definition->water_hot_damage_rate * m_water_immersion;
	}
	const float combined_contact_exposure =
			lava_contact && !lava_grace ? m_node_contact_damage : 0.0f;
	if (lava_contact && !lava_grace) {
		m_thermal_damage += m_node_contact_damage;
		m_node_contact_damage = 0.0f;
	}
	if (!lava_grace)
		m_thermal_damage += damage_rate * dtime * lava_damage_fraction;
	if (!lava_contact)
		apply_contact_damage();
	const int damage = static_cast<int>(m_thermal_damage);
	if (damage > 0) {
		const float accumulated_thermal_exposure = m_thermal_damage;
		m_thermal_damage -= damage;
		const char *source = lava_contact
									 ? "lava"
									 : (m_water_immersion > 0.0f ? "water_temperature"
																 : "temperature");
		rememberHazard(pos, source, damage);
		setHP(static_cast<s32>(getHP()) - damage,
				PlayerHPChangeReason(PlayerHPChangeReason::NODE_DAMAGE));
		if (isLogSelected(FmMobTraceFamily::Environment) && tracestream) {
			const float effective_water_heat =
					m_last_heat + m_definition->water_heat_offset +
					m_water_liquid_heat_offset +
					(m_has_water_depth ? m_water_depth *
												 m_definition->water_depth_heat_per_node
									   : 0.0f);
			tracestream << "[fm_mob] event=environment_damage reason=" << source
						<< " species=" << m_init_name << " guid=" << getGUID()
						<< " id=" << m_id << " seq=" << m_diag_decision_sequence
						<< " damage=" << damage << " medium="
						<< (lava_contact ? "lava"
										 : (m_water_immersion > 0.0f ? "water" : "air"))
						<< " heat=" << m_last_heat
						<< " effective_water_heat=" << effective_water_heat
						<< " immersion=" << m_water_immersion
						<< " contact_exposure=" << combined_contact_exposure
						<< " thermal_exposure=" << accumulated_thermal_exposure
						<< " pos=" << pos.X << ',' << pos.Y << ',' << pos.Z << std::endl;
		}
	}
	if (!m_definition->temperature_seek)
		return;
	const float temperature =
			m_last_heat +
			m_water_immersion *
					(m_definition->water_heat_offset + m_water_liquid_heat_offset +
							(m_has_water_depth
											? m_water_depth *
													  m_definition
															  ->water_depth_heat_per_node
											: 0.0f));
	const float margin = std::min(m_definition->comfort_return_margin,
			std::max(0.0f, (m_definition->comfort_max_temperature -
								   m_definition->comfort_min_temperature) *
								   0.5f));
	if (m_temperature_seeking) {
		const bool returned =
				temperature >= m_definition->comfort_min_temperature + margin &&
				temperature <= m_definition->comfort_max_temperature - margin;
		if (returned) {
			if (!m_lava_habitat_escape)
				m_comfort_dwell_elapsed += dtime;
			else
				m_comfort_dwell_elapsed = 0.0f;
			if (!m_lava_habitat_escape &&
					m_comfort_dwell_elapsed >= m_definition->comfort_dwell_seconds) {
				m_temperature_seeking = false;
				m_comfort_seek_elapsed = 0.0f;
				m_comfort_dwell_elapsed = 0.0f;
				m_has_comfort_goal = false;
				m_path.clear();
			}
		} else {
			m_comfort_dwell_elapsed = 0.0f;
		}
	} else if (temperature < m_definition->comfort_min_temperature ||
			   temperature > m_definition->comfort_max_temperature) {
		const float urgency_margin =
				std::min(2.0f, std::max(1.0f, m_definition->comfort_return_margin));
		const float water_temperature =
				m_last_heat + m_definition->water_heat_offset +
				m_water_liquid_heat_offset +
				(m_has_water_depth
								? m_water_depth * m_definition->water_depth_heat_per_node
								: 0.0f);
		const bool near_damage_threshold =
				(m_definition->cold_damage_rate > 0.0f &&
						m_last_heat <= m_definition->cold_below + urgency_margin) ||
				(m_definition->hot_damage_rate > 0.0f &&
						m_last_heat >= m_definition->hot_above - urgency_margin) ||
				(m_water_immersion > 0.0f &&
						((m_definition->water_cold_damage_rate > 0.0f &&
								 water_temperature <= m_definition->water_cold_below +
															  urgency_margin) ||
								(m_definition->water_hot_damage_rate > 0.0f &&
										water_temperature >=
												m_definition->water_hot_above -
														urgency_margin)));
		m_comfort_seek_elapsed += dtime;
		if (damage_rate > 0.0f || near_damage_threshold ||
				m_comfort_seek_elapsed >= m_definition->comfort_seek_delay) {
			m_temperature_seeking = true;
			m_comfort_dwell_elapsed = 0.0f;
			m_comfort_search_remaining = 0.0f;
		}
	} else {
		m_comfort_seek_elapsed = 0.0f;
	}
}
