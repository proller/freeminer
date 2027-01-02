#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

bool FmMobSAO::isAdultForMating() const
{
	return m_definition->growth_seconds <= 0.0f ||
		   static_cast<float>(m_growth_age_ms) / 1000.0f >= m_definition->growth_seconds;
}

float FmMobSAO::getHerdStrength() const
{
	if (m_definition->juvenile_herd_strength < 0.0f ||
			m_definition->growth_seconds <= 0.0f)
		return m_definition->herd_strength;
	const float growth_ms = m_definition->growth_seconds * 1000.0f;
	const float progress = std::clamp(m_growth_age_ms / growth_ms, 0.0f, 1.0f);
	return m_definition->juvenile_herd_strength +
		   (m_definition->herd_strength - m_definition->juvenile_herd_strength) *
				   progress;
}

float FmMobSAO::getHerdSpacing() const
{
	const float multiplier = std::clamp(
			1.0f + fm_mob_genome::expression(m_genome, FmMobGenomeTrait::HerdRange) /
							1000.0f,
			0.5f, 1.5f);
	return m_definition->herd_spacing * multiplier;
}

bool FmMobSAO::isHerdCompatibleWith(const FmMobSAO &other) const
{
	return this != &other &&
		   (m_init_name == other.m_init_name ||
				   mobHasAnyGroup(other.m_faction, m_definition->herd_factions) ||
				   mobHasAnyGroup(other.m_groups, m_definition->herd_groups));
}

void FmMobSAO::cancelMating()
{
	if (m_birth_pending && m_mate_id != 0) {
		std::array<std::string, 2> parents = {{getGUID(), m_mate_guid}};
		std::sort(parents.begin(), parents.end());
		m_env->getMobEnvironment().cancelMobBirth(parents);
	}
	if (m_mate_id != 0) {
		auto *partner = dynamic_cast<FmMobSAO *>(m_env->getActiveObject(m_mate_id));
		if (partner && partner != this && partner->getGUID() == m_mate_guid &&
				partner->m_mate_id == m_id && partner->m_mate_guid == getGUID()) {
			partner->m_mate_id = 0;
			partner->m_mate_guid.clear();
			partner->m_mate_remaining = 0.0f;
			partner->m_gestation_remaining = 0.0f;
			partner->m_gestation_started = false;
			partner->m_mate_retry_remaining = 0.0f;
			partner->m_birth_pending = false;
		}
	}
	m_mate_id = 0;
	m_mate_guid.clear();
	m_mate_remaining = 0.0f;
	m_gestation_remaining = 0.0f;
	m_gestation_started = false;
	m_mate_retry_remaining = 0.0f;
	m_birth_pending = false;
}

bool FmMobSAO::canMateWith(const FmMobSAO &other) const
{
	return canMateWithDeferredBirth(other, 0);
}

bool FmMobSAO::canMateWithDeferredBirth(
		const FmMobSAO &other, std::uint64_t birth_id) const
{
	const auto &config = m_definition->reproduction;
	const bool self_division = &other == this && config.asexual;
	const bool active_gestation =
			birth_id == 0 && m_gestation_started && other.m_gestation_started;
	if (m_deferred_birth_id || other.m_deferred_birth_id) {
		if (!birth_id || m_deferred_birth_id != birth_id ||
				other.m_deferred_birth_id != birth_id)
			return false;
	}
	if (!config.enabled || !other.m_definition->reproduction.enabled ||
			(config.asexual != other.m_definition->reproduction.asexual) ||
			(config.asexual && &other != this) || !m_native_instance_added ||
			!other.m_native_instance_added || (&other == this && !self_division) ||
			isGone() || other.isGone() || getHP() == 0 || other.getHP() == 0 ||
			m_init_name != other.m_init_name || other.getId() == 0 ||
			!isAdultForMating() || !other.isAdultForMating() || m_breed_cooldown > 0.0f ||
			other.m_breed_cooldown > 0.0f || m_definition->hunger_max <= 0.0f ||
			other.m_definition->hunger_max <= 0.0f)
		return false;
	if (!active_gestation &&
			(m_hunger < m_definition->hunger_max * config.satiety / 100.0f ||
					other.m_hunger < other.m_definition->hunger_max *
											 other.m_definition->reproduction.satiety /
											 100.0f))
		return false;
	if ((!config.allow_wild && (m_is_wild || other.m_is_wild)) ||
			(!m_faction.empty() && !other.m_faction.empty() &&
					m_faction != other.m_faction))
		return false;
	const bool own_claim = m_mate_id == 0 ||
						   (m_mate_id == other.getId() && m_mate_guid == other.getGUID());
	const bool partner_claim =
			other.m_mate_id == 0 ||
			(other.m_mate_id == m_id && other.m_mate_guid == getGUID());
	return own_claim && partner_claim;
}

size_t FmMobSAO::chooseBirthPositions(
		const FmMobSAO &partner, std::array<v3opos_t, 9> *positions) const
{
	const v3pos_t own_pos = oposToPos(getBasePosition(), BS);
	const v3pos_t partner_pos = oposToPos(partner.getBasePosition(), BS);
	const v3bpos_t own_block = getNodeBlockPos(own_pos);
	const v3bpos_t partner_block = getNodeBlockPos(partner_pos);
	// Placement may inspect loaded terrain, but must never emerge a new block.
	if (!m_env->getMap().getBlock(own_block, false, true) ||
			!m_env->getMap().getBlock(partner_block, false, true))
		return 0;
	const float reach = m_definition->reproduction.reach * BS;
	const v3opos_t offsets[] = {v3opos_t(0, 0, 0), v3opos_t(BS, 0, 0),
			v3opos_t(-BS, 0, 0), v3opos_t(0, 0, BS), v3opos_t(0, 0, -BS),
			v3opos_t(BS, 0, BS), v3opos_t(-BS, 0, -BS), v3opos_t(BS, 0, -BS),
			v3opos_t(-BS, 0, BS)};
	std::array<v3opos_t, 9> candidates;
	size_t candidate_count = 0;
	for (const auto &offset : offsets) {
		const v3opos_t candidate = getBasePosition() + offset;
		if (candidate.getDistanceFrom(getBasePosition()) > reach ||
				candidate.getDistanceFrom(partner.getBasePosition()) > reach ||
				getNodeBlockPos(oposToPos(candidate, BS)) != own_block ||
				((&partner == this) && candidate == getBasePosition()) ||
				(m_prop.physical && m_prop.collideWithObjects &&
						(candidate == getBasePosition() ||
								candidate == partner.getBasePosition())))
			continue;
		if (m_prop.physical && !hasGroundSupport(candidate))
			continue;
		candidates[candidate_count++] = candidate;
	}
	std::vector<v3pos_t> protection_positions;
	protection_positions.reserve(candidate_count + 2);
	protection_positions.push_back(own_pos);
	protection_positions.push_back(partner_pos);
	for (std::size_t i = 0; i < candidate_count; ++i)
		protection_positions.push_back(oposToPos(candidates[i], BS));
	std::vector<bool> protection_results;
	m_env->getScriptIface()->fm_mob_AreProtected(
			protection_positions, &protection_results);
	if (protection_results.size() != protection_positions.size() ||
			protection_results[0] || protection_results[1])
		return 0;
	size_t count = 0;
	for (std::size_t i = 0; i < candidate_count; ++i) {
		if (!protection_results[i + 2] && count < positions->size())
			(*positions)[count++] = candidates[i];
	}
	std::stable_sort(positions->begin(), positions->begin() + count,
			[&](const auto &a, const auto &b) {
				return a.getDistanceFrom(getBasePosition()) <
					   b.getDistanceFrom(getBasePosition());
			});
	return count;
}

bool FmMobSAO::commitBirth(FmMobSAO &partner, std::uint64_t birth_id)
{
	const bool self_division = &partner == this && m_definition->reproduction.asexual;
	if (m_mate_id != partner.getId() || m_mate_guid != partner.getGUID() ||
			(!self_division &&
					(partner.m_mate_id != m_id || partner.m_mate_guid != getGUID())) ||
			!canMateWithDeferredBirth(partner, birth_id) ||
			!partner.canMateWithDeferredBirth(*this, birth_id))
		return false;
	const auto &own_config = m_definition->reproduction;
	m_hunger = std::clamp(m_hunger - m_definition->hunger_max * own_config.cost / 100.0f,
			0.0f, m_definition->hunger_max);
	m_breed_cooldown = own_config.cooldown;
	m_birth_count = nextMobBirthCount(m_birth_count);
	if (!self_division) {
		const auto &partner_config = partner.m_definition->reproduction;
		partner.m_hunger =
				std::clamp(partner.m_hunger - partner.m_definition->hunger_max *
													  partner_config.cost / 100.0f,
						0.0f, partner.m_definition->hunger_max);
		partner.m_breed_cooldown = partner_config.cooldown;
		partner.m_birth_count = nextMobBirthCount(partner.m_birth_count);
	}
	const auto remember_receipt = [&](FmMobSAO &mob) {
		if (birth_id == 0) {
			mob.m_birth_receipt_id =
					mob.m_birth_receipts.empty() ? 0 : mob.m_birth_receipts.back();
			return;
		}
		mob.m_birth_receipts.erase(std::remove(mob.m_birth_receipts.begin(),
										   mob.m_birth_receipts.end(), birth_id),
				mob.m_birth_receipts.end());
		if (mob.m_birth_receipts.size() >= FM_MOB_MAX_BIRTH_RECEIPTS)
			mob.m_birth_receipts.erase(mob.m_birth_receipts.begin());
		mob.m_birth_receipts.push_back(birth_id);
		mob.m_birth_receipt_id = birth_id;
	};
	remember_receipt(*this);
	if (!self_division)
		remember_receipt(partner);
	cancelMating();
	return true;
}

bool FmMobSAO::canApplyBirthReceipt(
		std::uint64_t birth_id, u32 expected_birth_count) const
{
	if (birth_id == 0)
		return false;
	if (hasBirthReceipt(birth_id))
		return true;
	return m_birth_count == expected_birth_count &&
		   expected_birth_count < std::numeric_limits<u32>::max();
}

bool FmMobSAO::applyBirthReceipt(std::uint64_t birth_id, u32 expected_birth_count)
{
	if (hasBirthReceipt(birth_id))
		return birth_id != 0;
	if (!canApplyBirthReceipt(birth_id, expected_birth_count))
		return false;
	const auto &reproduction = m_definition->reproduction;
	m_hunger =
			std::clamp(m_hunger - m_definition->hunger_max * reproduction.cost / 100.0f,
					0.0f, m_definition->hunger_max);
	m_breed_cooldown = reproduction.cooldown;
	m_birth_count = nextMobBirthCount(m_birth_count);
	m_birth_receipts.erase(
			std::remove(m_birth_receipts.begin(), m_birth_receipts.end(), birth_id),
			m_birth_receipts.end());
	if (m_birth_receipts.size() >= FM_MOB_MAX_BIRTH_RECEIPTS)
		m_birth_receipts.erase(m_birth_receipts.begin());
	m_birth_receipts.push_back(birth_id);
	m_birth_receipt_id = birth_id;
	cancelMating();
	return true;
}

void FmMobSAO::failBirth(const std::string &reason)
{
	cancelMating();
	m_last_decision_failure = reason;
	m_mate_retry_remaining = 2.0f;
	m_current_goal = "breed";
	v3f velocity = getVelocity();
	velocity.X = velocity.Z = 0.0f;
	setVelocity(velocity);
}

bool FmMobSAO::updateMating(const std::vector<ServerActiveObjectPtr> &nearby)
{
	const auto &config = m_definition->reproduction;
	if (!config.enabled) {
		cancelMating();
		return false;
	}
	if (m_mate_retry_remaining > 0.0f) {
		m_current_goal = "breed";
		return true;
	}
	auto valid_partner = [&](FmMobSAO *partner) {
		if (!partner || partner->getId() != m_mate_id ||
				partner->getGUID() != m_mate_guid || !canMateWith(*partner) ||
				!partner->canMateWith(*this))
			return false;
		return static_cast<float>(getBasePosition().getDistanceFrom(
					   partner->getBasePosition())) <= config.radius * BS;
	};
	FmMobSAO *partner = nullptr;
	if (m_mate_id != 0) {
		partner = dynamic_cast<FmMobSAO *>(m_env->getActiveObject(m_mate_id));
		if (!valid_partner(partner)) {
			failBirth("mate_unavailable");
			return true;
		}
	} else if (config.asexual) {
		if (!canMateWith(*this) ||
				(m_instance_callbacks.has_can_breed_callback &&
						!m_env->getScriptIface()->fm_mob_CanBreed(m_id, this)))
			return false;
		m_mate_id = m_id;
		m_mate_guid = getGUID();
		m_gestation_remaining = config.gestation_seconds;
		m_gestation_started = false;
		m_mate_remaining = 5.0f;
		partner = this;
	} else {
		float nearest = config.radius * BS;
		size_t examined = 0;
		for (const auto &object : nearby) {
			if (++examined > 64)
				break;
			auto *candidate = dynamic_cast<FmMobSAO *>(object.get());
			if (!candidate || !canMateWith(*candidate) || !candidate->canMateWith(*this))
				continue;
			const float distance = static_cast<float>(
					getBasePosition().getDistanceFrom(candidate->getBasePosition()));
			if (distance <= nearest) {
				nearest = distance;
				partner = candidate;
			}
		}
		if (!partner)
			return false;
		const u16 partner_id = partner->getId();
		const std::string partner_guid = partner->getGUID();
		if ((m_instance_callbacks.has_can_breed_callback &&
					!m_env->getScriptIface()->fm_mob_CanBreed(m_id, partner)) ||
				(partner != this &&
						partner->m_instance_callbacks.has_can_breed_callback &&
						!m_env->getScriptIface()->fm_mob_CanBreed(partner_id, this)))
			return false;
		if (m_env->getActiveObject(m_id) != this)
			return true;
		if (m_env->getActiveObject(partner_id) != partner || partner->isGone() ||
				partner->getGUID() != partner_guid || !canMateWith(*partner) ||
				!partner->canMateWith(*this) ||
				getBasePosition().getDistanceFrom(partner->getBasePosition()) >
						config.radius * BS)
			return false;
		m_mate_id = partner_id;
		m_mate_guid = partner_guid;
		const float gestation_seconds = std::max(config.gestation_seconds,
				partner->m_definition->reproduction.gestation_seconds);
		m_gestation_remaining = gestation_seconds;
		m_gestation_started = false;
		m_mate_remaining = 5.0f;
		partner->m_mate_id = m_id;
		partner->m_mate_guid = getGUID();
		partner->m_gestation_remaining = gestation_seconds;
		partner->m_gestation_started = false;
		partner->m_mate_remaining = 5.0f;
	}

	m_current_goal = "breed";
	const float distance = static_cast<float>(
			getBasePosition().getDistanceFrom(partner->getBasePosition()));
	if (distance > config.reach * BS) {
		moveToward(partner->getBasePosition(), false);
		return true;
	}
	v3f velocity = getVelocity();
	velocity.X = velocity.Z = 0.0f;
	setVelocity(velocity);
	if (m_birth_pending)
		return true;
	if (!m_gestation_started) {
		m_gestation_started = true;
		m_mate_remaining = m_gestation_remaining + 5.0f;
		if (partner != this) {
			partner->m_gestation_started = true;
			partner->m_mate_remaining = partner->m_gestation_remaining + 5.0f;
		}
	}
	if (m_gestation_remaining > 0.0f)
		return true;

	std::array<v3opos_t, 9> child_positions;
	const size_t position_count = chooseBirthPositions(*partner, &child_positions);
	if (position_count == 0) {
		failBirth("birth_location_unavailable");
		return true;
	}
	FmMobInstanceOverrides overrides;
	overrides.level = config.child_level;
	overrides.faction =
			!m_faction.empty() ? std::optional<std::string>(m_faction) : std::nullopt;
	if (!partner->getFaction().empty() && m_faction.empty())
		overrides.faction = partner->getFaction();
	std::vector<std::string> groups = m_groups;
	if (partner != this)
		groups.insert(
				groups.end(), partner->getGroups().begin(), partner->getGroups().end());
	std::sort(groups.begin(), groups.end());
	groups.erase(std::unique(groups.begin(), groups.end()), groups.end());
	if (groups.size() > 16) {
		failBirth("birth_identity_overflow");
		return true;
	}
	overrides.groups = std::move(groups);
	FmMobBirthRequest request;
	request.species = m_init_name;
	request.parent_count = config.asexual ? 1 : 2;
	request.parent_ids = {{m_id, config.asexual ? m_id : partner->getId()}};
	request.parent_guids = {{getGUID(), config.asexual ? getGUID() : partner->getGUID()}};
	request.birth_id = makeMobBirthIdentity(
			static_cast<std::uint64_t>(m_env->getServerMap().getSeed()), getGUID(),
			nextMobBirthCount(m_birth_count), partner->getGUID(),
			nextMobBirthCount(partner->m_birth_count));
	if (m_definition->genome.enabled()) {
		const bool genome_ok =
				config.asexual ? fm_mob_genome::divide(m_definition->genome, m_genome,
										 static_cast<std::uint64_t>(
												 m_env->getServerMap().getSeed()),
										 request.birth_id, getGUID(), &request.genome)
							   : fm_mob_genome::inherit(m_definition->genome, m_genome,
										 partner->m_genome,
										 static_cast<std::uint64_t>(
												 m_env->getServerMap().getSeed()),
										 request.birth_id, getGUID(), partner->getGUID(),
										 &request.genome);
		if (!genome_ok) {
			failBirth("offspring_genome_invalid");
			return true;
		}
	}
	if (m_definition->brain_inherit) {
		FmMobSAO *donors[2] = {this, partner};
		if (donors[1]->getGUID() < donors[0]->getGUID())
			std::swap(donors[0], donors[1]);
		const FmMobSAO *donor = donors[request.birth_id & 1];
		if (m_definition->brain_schema == "fmb2" && donor->m_brain_model_v2) {
			const auto inherited =
					fm_mob_brain::mutateV2(*donor->m_brain_model_v2, request.birth_id,
							m_definition->brain_mutation_chance, &request.brain_mutation);
			request.inherited_brain_v2 =
					std::make_shared<const fm_mob_brain::ModelV2>(inherited);
		} else if (m_definition->brain_schema == "fmb1" && donor->m_brain_model) {
			const auto inherited =
					fm_mob_brain::mutate(*donor->m_brain_model, request.birth_id,
							m_definition->brain_mutation_chance, &request.brain_mutation);
			request.inherited_brain =
					std::make_shared<const fm_mob_brain::Model>(inherited);
		}
	}
	request.positions = child_positions;
	request.position_count = static_cast<u8>(position_count);
	request.overrides = std::move(overrides);
	request.child_wild = m_is_wild || partner->m_is_wild;
	if (!m_env->getMobEnvironment().queueMobBirth(std::move(request))) {
		failBirth("birth_queue_full");
		return true;
	}
	m_birth_pending = true;
	partner->m_birth_pending = true;
	if (!m_path_deferred && m_path_failed)
		failBirth("birth_path_blocked");
	return true;
}
