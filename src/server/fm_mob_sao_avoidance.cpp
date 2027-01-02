#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

bool FmMobSAO::hasHuntCoverAt(const v3opos_t &position) const
{
	if (m_definition->hunt_cover_distance <= 0.0f)
		return true;
	if (!m_env)
		return false;

	const v3opos_t feet =
			position + v3opos_t(0, (m_prop.collisionbox.MinEdge.Y + 0.5f) * BS, 0);
	const v3pos_t base = oposToPos(feet, BS);
	const pos_t clearance = static_cast<pos_t>(
			std::clamp(static_cast<int>(std::ceil(m_prop.collisionbox.MaxEdge.Y -
												  m_prop.collisionbox.MinEdge.Y)),
					1, 16));
	const pos_t cover_distance = static_cast<pos_t>(std::clamp(
			static_cast<int>(std::ceil(m_definition->hunt_cover_distance)), 1, 16));
	for (pos_t y = clearance; y <= clearance + cover_distance; ++y) {
		const MapNode node = m_env->getMap().getNodeTry(base + v3pos_t(0, y, 0));
		if (node.getContent() == CONTENT_IGNORE)
			return false;
		if (m_env->getGameDef()->ndef()->get(node).walkable)
			return true;
	}
	return false;
}

bool FmMobSAO::isAvoidedAt(const v3opos_t &position)
{
	if (m_definition->hazard_memory_seconds > 0.0f &&
			m_definition->hazard_memory_radius > 0.0f &&
			m_hazard_memory.remaining > 0.0f && m_hazard_memory.severity > 0.0f) {
		const v3opos_t remembered = intToFloat(m_hazard_memory.position, BS);
		const float candidate_distance =
				static_cast<float>(position.getDistanceFrom(remembered));
		const float current_distance =
				static_cast<float>(getBasePosition().getDistanceFrom(remembered));
		if (candidate_distance <= m_definition->hazard_memory_radius * BS &&
				candidate_distance + 0.02f * BS < current_distance)
			return true;
	}
	if (m_avoid_node_ids.empty())
		return false;
	const v3opos_t inset(0.01f * BS, 0.01f * BS, 0.01f * BS);
	const v3pos_t min = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MinEdge) * BS + inset, BS);
	const v3pos_t max = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MaxEdge) * BS - inset, BS);
	if (max.X < min.X || max.Y < min.Y || max.Z < min.Z || max.X - min.X > 15 ||
			max.Y - min.Y > 15 || max.Z - min.Z > 15)
		return true;
	for (pos_t x = min.X; x <= max.X; ++x)
		for (pos_t y = min.Y; y <= max.Y; ++y)
			for (pos_t z = min.Z; z <= max.Z; ++z) {
				const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() != CONTENT_IGNORE &&
						std::binary_search(m_avoid_node_ids.begin(),
								m_avoid_node_ids.end(), node.getContent()))
					return true;
			}
	if (m_prop.physical && !usesWaterMovement() && !m_is_flying) {
		const aabb3f &box = m_prop.collisionbox;
		const opos_t bottom = position.Y + box.MinEdge.Y * BS - 0.02f * BS;
		for (opos_t x : {position.X + box.MinEdge.X * BS + inset.X,
					 position.X + box.MaxEdge.X * BS - inset.X})
			for (opos_t z : {position.Z + box.MinEdge.Z * BS + inset.Z,
						 position.Z + box.MaxEdge.Z * BS - inset.Z}) {
				const MapNode node =
						m_env->getMap().getNodeTry(oposToPos(v3opos_t(x, bottom, z), BS));
				if (node.getContent() != CONTENT_IGNORE &&
						std::binary_search(m_avoid_node_ids.begin(),
								m_avoid_node_ids.end(), node.getContent()))
					return true;
			}
	}
	return false;
}

float FmMobSAO::softAvoidanceCostAt(const v3opos_t &position)
{
	if (m_avoid_soft_node_ids.empty() || m_definition->avoid_soft_cost <= 0.0f)
		return 0.0f;
	const v3opos_t inset(0.01f * BS, 0.01f * BS, 0.01f * BS);
	const v3pos_t min = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MinEdge) * BS + inset, BS);
	const v3pos_t max = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MaxEdge) * BS - inset, BS);
	if (max.X < min.X || max.Y < min.Y || max.Z < min.Z || max.X - min.X > 15 ||
			max.Y - min.Y > 15 || max.Z - min.Z > 15)
		return 8.0f;
	unsigned matches = 0;
	for (pos_t x = min.X; x <= max.X; ++x)
		for (pos_t y = min.Y; y <= max.Y; ++y)
			for (pos_t z = min.Z; z <= max.Z; ++z) {
				const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() != CONTENT_IGNORE &&
						std::binary_search(m_avoid_soft_node_ids.begin(),
								m_avoid_soft_node_ids.end(), node.getContent()))
					++matches;
			}
	if (m_prop.physical && !usesWaterMovement() && !m_is_flying) {
		const aabb3f &box = m_prop.collisionbox;
		const opos_t bottom = position.Y + box.MinEdge.Y * BS - 0.02f * BS;
		for (opos_t x : {position.X + box.MinEdge.X * BS + inset.X,
					 position.X + box.MaxEdge.X * BS - inset.X})
			for (opos_t z : {position.Z + box.MinEdge.Z * BS + inset.Z,
						 position.Z + box.MaxEdge.Z * BS - inset.Z}) {
				const MapNode node =
						m_env->getMap().getNodeTry(oposToPos(v3opos_t(x, bottom, z), BS));
				if (node.getContent() != CONTENT_IGNORE &&
						std::binary_search(m_avoid_soft_node_ids.begin(),
								m_avoid_soft_node_ids.end(), node.getContent()))
					++matches;
			}
	}
	return std::min(8.0f, matches * m_definition->avoid_soft_cost);
}

void FmMobSAO::refreshHazardSnapshot(const v3opos_t &position)
{
	m_nearby_hazards.clear();
	m_hazard_snapshot_origin = oposToPos(position, BS);
	m_hazard_snapshot_valid = true;
	if (m_definition->hazard_avoid_radius <= 0.0f ||
			m_definition->hazard_avoid_cost <= 0.0f)
		return;

	const pos_t radius = static_cast<pos_t>(std::ceil(m_definition->hazard_avoid_radius));
	const s64 radius_squared = static_cast<s64>(radius) * radius;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	std::vector<std::pair<double, FmMobPathObjectAvoidance>> candidates;
	for (pos_t y = -radius; y <= radius; ++y)
		for (pos_t x = -radius; x <= radius; ++x)
			for (pos_t z = -radius; z <= radius; ++z) {
				const s64 distance_squared = static_cast<s64>(x) * x +
											 static_cast<s64>(y) * y +
											 static_cast<s64>(z) * z;
				if (distance_squared > radius_squared)
					continue;
				const s64 node_x = static_cast<s64>(m_hazard_snapshot_origin.X) + x;
				const s64 node_y = static_cast<s64>(m_hazard_snapshot_origin.Y) + y;
				const s64 node_z = static_cast<s64>(m_hazard_snapshot_origin.Z) + z;
				if (node_x < std::numeric_limits<pos_t>::min() ||
						node_x > std::numeric_limits<pos_t>::max() ||
						node_y < std::numeric_limits<pos_t>::min() ||
						node_y > std::numeric_limits<pos_t>::max() ||
						node_z < std::numeric_limits<pos_t>::min() ||
						node_z > std::numeric_limits<pos_t>::max())
					continue;
				const v3pos_t node_position(static_cast<pos_t>(node_x),
						static_cast<pos_t>(node_y), static_cast<pos_t>(node_z));
				const MapNode node = m_env->getMap().getNodeTry(node_position);
				if (node.getContent() == CONTENT_IGNORE)
					continue;
				const ContentFeatures &features = ndef->get(node);
				const bool lava = itemgroup_get(features.groups, "lava") > 0;
				if (features.damage_per_second <= 0.0f && !lava)
					continue;
				const float node_damage = static_cast<float>(features.damage_per_second);
				const float damage = std::isfinite(node_damage)
											 ? std::clamp(node_damage, 0.0f, 3.0f)
											 : 0.0f;
				const float hazard_scale =
						std::clamp(1.0f + damage + (lava ? 1.0f : 0.0f), 1.0f, 5.0f);
				const FmMobPathObjectAvoidance hazard = {node_position,
						m_definition->hazard_avoid_radius,
						std::min(8.0f, m_definition->hazard_avoid_cost * hazard_scale),
						false};
				candidates.emplace_back(static_cast<double>(distance_squared), hazard);
			}
	std::sort(candidates.begin(), candidates.end(),
			[](const auto &a, const auto &b) { return a.first < b.first; });
	const std::size_t count = std::min<std::size_t>(32, candidates.size());
	m_nearby_hazards.reserve(count);
	for (std::size_t i = 0; i < count; ++i)
		m_nearby_hazards.push_back(candidates[i].second);
}

float FmMobSAO::softHazardAvoidanceCostAt(const v3opos_t &position) const
{
	float cost = 0.0f;
	for (const auto &hazard : m_nearby_hazards) {
		const float radius = hazard.radius * BS;
		if (radius <= 0.0f)
			continue;
		const float distance = static_cast<float>(
				position.getDistanceFrom(intToFloat(hazard.position, BS)));
		if (distance >= radius)
			continue;
		const float proximity = 1.0f - distance / radius;
		cost += hazard.cost * proximity * proximity;
	}
	return std::min(8.0f, cost);
}

void FmMobSAO::appendHazardAvoidanceCosts(
		std::vector<FmMobPathObjectAvoidance> *avoidance) const
{
	if (!avoidance)
		return;
	avoidance->insert(avoidance->end(), m_nearby_hazards.begin(), m_nearby_hazards.end());
	if (m_definition->hazard_memory_seconds > 0.0f &&
			m_definition->hazard_memory_radius > 0.0f &&
			m_hazard_memory.remaining > 0.0f && m_hazard_memory.severity > 0.0f) {
		avoidance->push_back({m_hazard_memory.position,
				m_definition->hazard_memory_radius, 0.0f, true});
	}
}

bool FmMobSAO::hasObjectAvoidanceSelectors() const
{
	return m_definition->avoid_players || !m_definition->avoid_species.empty() ||
		   !m_definition->avoid_factions.empty() || !m_definition->avoid_groups.empty() ||
		   !m_definition->avoid_lua_entities.empty() ||
		   !m_definition->avoid_lua_groups.empty();
}

bool FmMobSAO::matchesAvoidanceTarget(ServerActiveObject *object)
{
	if (!object || object == this || object->isGone() || object->getHP() == 0 ||
			m_env->getActiveObject(object->getId()) != object)
		return false;
	if (object->getType() == ACTIVEOBJECT_TYPE_PLAYER)
		return m_definition->avoid_players;
	if (auto *mob = dynamic_cast<FmMobSAO *>(object)) {
		return std::find(m_definition->avoid_species.begin(),
					   m_definition->avoid_species.end(),
					   mob->getName()) != m_definition->avoid_species.end() ||
			   mobHasAnyGroup(mob->getFaction(), m_definition->avoid_factions) ||
			   mobHasAnyGroup(mob->getGroups(), m_definition->avoid_groups);
	}
	if (auto *entity = dynamic_cast<LuaEntitySAO *>(object);
			entity && entity->getType() == ACTIVEOBJECT_TYPE_LUAENTITY &&
			entity->getName() != "__builtin:item") {
		return std::find(m_definition->avoid_lua_entities.begin(),
					   m_definition->avoid_lua_entities.end(),
					   entity->getName()) != m_definition->avoid_lua_entities.end() ||
			   (!m_definition->avoid_lua_groups.empty() &&
					   luaEntityHasAnyGroup(entity, m_definition->avoid_lua_groups));
	}
	return false;
}

bool FmMobSAO::isObjectAvoidedAt(const v3opos_t &position)
{
	if (!m_definition->avoid_hard || m_definition->avoid_radius <= 0.0f ||
			!hasObjectAvoidanceSelectors())
		return false;
	const opos_t radius = m_definition->avoid_radius * BS;
	for (const auto &object : m_nearby_objects)
		if (object && matchesAvoidanceTarget(object.get()) &&
				object->getBasePosition().getDistanceFrom(position) <= radius)
			return true;
	return false;
}

float FmMobSAO::softObjectAvoidanceCostAt(const v3opos_t &position)
{
	if (m_definition->avoid_radius <= 0.0f || m_definition->avoid_cost <= 0.0f ||
			!hasObjectAvoidanceSelectors())
		return 0.0f;
	const opos_t radius = m_definition->avoid_radius * BS;
	float cost = 0.0f;
	for (const auto &object : m_nearby_objects) {
		if (!object || !matchesAvoidanceTarget(object.get()))
			continue;
		const float distance =
				static_cast<float>(object->getBasePosition().getDistanceFrom(position));
		if (distance < radius)
			cost += m_definition->avoid_cost * (1.0f - distance / radius);
	}
	return std::min(8.0f, cost);
}

bool FmMobSAO::hasSoftMovementAvoidance() const
{
	return (!m_avoid_soft_node_ids.empty() && m_definition->avoid_soft_cost > 0.0f) ||
		   (hasObjectAvoidanceSelectors() && m_definition->avoid_radius > 0.0f &&
				   m_definition->avoid_cost > 0.0f);
}

bool FmMobSAO::isDangerousAt(const v3opos_t &position)
{
	const v3opos_t inset(0.01f * BS, 0.01f * BS, 0.01f * BS);
	const v3pos_t min = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MinEdge) * BS + inset, BS);
	const v3pos_t max = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MaxEdge) * BS - inset, BS);
	if (max.X < min.X || max.Y < min.Y || max.Z < min.Z || max.X - min.X > 15 ||
			max.Y - min.Y > 15 || max.Z - min.Z > 15)
		return true;
	const auto *ndef = m_env->getGameDef()->ndef();
	for (pos_t x = min.X; x <= max.X; ++x)
		for (pos_t y = min.Y; y <= max.Y; ++y)
			for (pos_t z = min.Z; z <= max.Z; ++z) {
				const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE)
					return true;
				const ContentFeatures &features = ndef->get(node);
				const bool lava = itemgroup_get(features.groups, "lava") > 0;
				const bool safe_lava = m_definition->swims_in_lava &&
									   m_definition->contact_damage_immune && lava &&
									   features.liquid_type != LIQUID_NONE;
				if ((features.damage_per_second > 0 && !safe_lava) ||
						(lava && !safe_lava))
					return true;
			}
	return false;
}

bool FmMobSAO::isHardUnsafeAt(const v3opos_t &position)
{
	if (m_definition->hazard_memory_seconds > 0.0f &&
			m_definition->hazard_memory_radius > 0.0f &&
			m_hazard_memory.remaining > 0.0f && m_hazard_memory.severity > 0.0f) {
		const v3opos_t remembered = intToFloat(m_hazard_memory.position, BS);
		const float candidate_distance =
				static_cast<float>(position.getDistanceFrom(remembered));
		const float current_distance =
				static_cast<float>(getBasePosition().getDistanceFrom(remembered));
		if (candidate_distance <= m_definition->hazard_memory_radius * BS &&
				candidate_distance + 0.02f * BS < current_distance)
			return true;
	}
	const v3opos_t inset(0.01f * BS, 0.01f * BS, 0.01f * BS);
	const v3pos_t min = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MinEdge) * BS + inset, BS);
	const v3pos_t max = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MaxEdge) * BS - inset, BS);
	if (max.X < min.X || max.Y < min.Y || max.Z < min.Z || max.X - min.X > 15 ||
			max.Y - min.Y > 15 || max.Z - min.Z > 15)
		return true;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	const bool check_avoid_nodes = !m_avoid_node_ids.empty();
	for (pos_t x = min.X; x <= max.X; ++x)
		for (pos_t y = min.Y; y <= max.Y; ++y)
			for (pos_t z = min.Z; z <= max.Z; ++z) {
				const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE)
					return true;
				if (check_avoid_nodes &&
						std::binary_search(m_avoid_node_ids.begin(),
								m_avoid_node_ids.end(), node.getContent()))
					return true;
				const ContentFeatures &features = ndef->get(node);
				const bool lava = itemgroup_get(features.groups, "lava") > 0;
				const bool safe_lava = m_definition->swims_in_lava &&
									   m_definition->contact_damage_immune && lava &&
									   features.liquid_type != LIQUID_NONE;
				if ((features.damage_per_second > 0 && !safe_lava) ||
						(lava && !safe_lava) ||
						(features.liquid_type != LIQUID_NONE &&
								!mobIsShallowGroundWater(m_env->getMap(),
										v3pos_t(x, y, z), node, features)))
					return true;
			}
	if (m_prop.physical && !usesWaterMovement() && !m_is_flying &&
			!m_avoid_node_ids.empty()) {
		const aabb3f &box = m_prop.collisionbox;
		const opos_t bottom = position.Y + box.MinEdge.Y * BS - 0.02f * BS;
		for (opos_t x : {position.X + box.MinEdge.X * BS + inset.X,
					 position.X + box.MaxEdge.X * BS - inset.X})
			for (opos_t z : {position.Z + box.MinEdge.Z * BS + inset.Z,
						 position.Z + box.MaxEdge.Z * BS - inset.Z}) {
				const MapNode node =
						m_env->getMap().getNodeTry(oposToPos(v3opos_t(x, bottom, z), BS));
				if (node.getContent() != CONTENT_IGNORE &&
						std::binary_search(m_avoid_node_ids.begin(),
								m_avoid_node_ids.end(), node.getContent()))
					return true;
			}
	}
	return false;
}
