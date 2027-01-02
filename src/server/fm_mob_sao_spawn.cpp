#include "server/fm_mob_sao_common.h"

using namespace fm_mob_sao_detail;

bool FmMobSAO::isStaticAllowed() const
{
	if (!m_prop.static_save)
		return false;
	const v3opos_t pos = getBasePosition();
	return std::abs(pos.X) <= fm_mob_limits::max_position_world &&
		   std::abs(pos.Y) <= fm_mob_limits::max_position_world &&
		   std::abs(pos.Z) <= fm_mob_limits::max_position_world;
}

bool FmMobSAO::validateSpawnPosition()
{
	if (!m_prop.physical)
		return true;
	const v3opos_t position = getBasePosition();
	if (m_definition->swims)
		return canSwimAt(position, m_prop.collisionbox);
	const v3opos_t inset(0.01f * BS, 0.01f * BS, 0.01f * BS);
	const v3pos_t body_min = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MinEdge) * BS + inset, BS);
	const v3pos_t body_max = oposToPos(
			position + v3opos_t::from(m_prop.collisionbox.MaxEdge) * BS - inset, BS);
	if (body_max.X < body_min.X || body_max.Y < body_min.Y || body_max.Z < body_min.Z ||
			body_max.X - body_min.X > 15 || body_max.Y - body_min.Y > 15 ||
			body_max.Z - body_min.Z > 15)
		return false;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	for (pos_t x = body_min.X; x <= body_max.X; ++x)
		for (pos_t y = body_min.Y; y <= body_max.Y; ++y)
			for (pos_t z = body_min.Z; z <= body_max.Z; ++z) {
				const MapNode node = m_env->getMap().getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE)
					return false;
				const ContentFeatures &features = ndef->get(node);
				if (features.liquid_type != LIQUID_NONE ||
						features.damage_per_second > 0.0f ||
						itemgroup_get(features.groups, "lava") > 0)
					return false;
			}
	const aabb3f &box = m_prop.collisionbox;
	const opos_t bottom = position.Y + box.MinEdge.Y * BS - 0.02f * BS;
	for (opos_t x : {position.X + box.MinEdge.X * BS + inset.X,
				 position.X + box.MaxEdge.X * BS - inset.X})
		for (opos_t z : {position.Z + box.MinEdge.Z * BS + inset.Z,
					 position.Z + box.MaxEdge.Z * BS - inset.Z}) {
			const MapNode support =
					m_env->getMap().getNodeTry(oposToPos(v3opos_t(x, bottom, z), BS));
			if (support.getContent() == CONTENT_IGNORE)
				return false;
			const ContentFeatures &features = ndef->get(support);
			if (!features.walkable || features.damage_per_second > 0.0f ||
					features.liquid_type != LIQUID_NONE ||
					itemgroup_get(features.groups, "lava") > 0)
				return false;
		}
	aabb3f collisionbox = m_prop.collisionbox;
	collisionbox.MinEdge *= BS;
	collisionbox.MaxEdge *= BS;
	return !collision_check_intersection(m_env, m_env->getGameDef(), collisionbox,
			oposToV3f(getBasePosition()), this, m_prop.collideWithObjects);
}
