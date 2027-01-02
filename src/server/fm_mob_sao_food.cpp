#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

#include "itemdef.h"
#include "contrib/itemsao.h"

using namespace fm_mob_sao_detail;

void FmMobSAO::rememberFailedFood(const std::string &guid, const v3opos_t &position)
{
	const v3pos_t node_position = oposToPos(position, BS);
	auto existing = std::find_if(m_failed_food.begin(), m_failed_food.end(),
			[&](const FailedFoodMemory &memory) {
				return (!guid.empty() && memory.guid == guid) ||
					   memory.position.getDistanceFrom(node_position) <= 1;
			});
	if (existing != m_failed_food.end()) {
		if (!guid.empty())
			existing->guid = guid;
		existing->position = node_position;
		existing->remaining = FM_MOB_FAILED_FOOD_MEMORY_SECONDS;
		return;
	}
	if (m_failed_food.size() >= FM_MOB_MAX_FAILED_FOOD_MEMORIES)
		m_failed_food.erase(m_failed_food.begin());
	m_failed_food.push_back({guid, node_position, FM_MOB_FAILED_FOOD_MEMORY_SECONDS});
}

bool FmMobSAO::canConsumeNodeTop(const v3pos_t &pos, content_t content)
{
	if (usesWaterMovement()) {
		if (pos.Y == std::numeric_limits<pos_t>::max() ||
				!canSwimAt(getBasePosition(), m_prop.collisionbox))
			return false;
		const MapNode above = m_env->getMap().getNodeTry(pos + v3pos_t(0, 1, 0));
		const ContentFeatures &water = m_env->getGameDef()->ndef()->get(above);
		if (above.getContent() == CONTENT_IGNORE || water.liquid_type == LIQUID_NONE ||
				itemgroup_get(water.groups, "water") <= 0 ||
				itemgroup_get(water.groups, "lava") > 0)
			return false;
	}
	if (std::find(m_food_node_top_only_ids.begin(), m_food_node_top_only_ids.end(),
				content) == m_food_node_top_only_ids.end())
		return true;
	if (pos.Y == std::numeric_limits<pos_t>::max())
		return false;
	const MapNode above = m_env->getMap().getNodeTry(pos + v3pos_t(0, 1, 0));
	if (above.getContent() == CONTENT_IGNORE)
		return false;
	return std::find(m_food_node_top_only_ids.begin(), m_food_node_top_only_ids.end(),
				   above.getContent()) == m_food_node_top_only_ids.end();
}

ServerActiveObject *FmMobSAO::findBestFoodItem(
		const v3opos_t &position, bool can_collect_food, float *distance)
{
	if (distance)
		*distance = std::numeric_limits<float>::max();
	if (!distance || m_definition->food_items.empty())
		return nullptr;
	ServerActiveObject *best = nullptr;
	std::size_t examined = 0;
	for (const ServerActiveObjectPtr &object : m_nearby_objects) {
		ServerActiveObject *item = object.get();
		auto *entity = dynamic_cast<LuaEntitySAO *>(item);
		auto *native_item = dynamic_cast<epixel::ItemSAO *>(item);
		if (!item || item == this ||
				(!native_item && (!entity || entity->getName() != "__builtin:item")) ||
				++examined > 64)
			continue;
		const std::string item_guid = item->getGUID();
		const v3pos_t item_node_pos = oposToPos(item->getBasePosition(), BS);
		if (m_env->getMobEnvironment().isMobFoodReserved(
					"item:" + item_guid, getGUID()) ||
				std::any_of(m_failed_food.begin(), m_failed_food.end(),
						[&](const FailedFoodMemory &failure) {
							return failure.guid == item_guid ||
								   failure.position.getDistanceFrom(item_node_pos) <= 1;
						}))
			continue;
		bool item_is_food = native_item && matchesFoodDiet(native_item->getItemStack());
		if (!native_item && entity) {
			const ItemStack *stack = entity->getFmWieldItemStack();
			item_is_food = stack && matchesFoodDiet(*stack);
		}
		if (!item_is_food)
			continue;
		const v3opos_t item_position = item->getBasePosition();
		if (can_collect_food && m_home_is_den &&
				item_position.getDistanceFrom(intToFloat(m_home_position, BS)) <=
						m_definition->den_cache_radius * BS)
			continue;
		if (!canEatItemAt(item_position))
			continue;
		const float candidate_distance =
				static_cast<float>(item_position.getDistanceFrom(position));
		if (candidate_distance <= m_definition->food_radius * BS &&
				candidate_distance < *distance) {
			best = item;
			*distance = candidate_distance;
		}
	}
	return best;
}

bool FmMobSAO::findNodeFood(v3pos_t *food_pos, content_t *food_content)
{
	m_food_route_waiting = false;
	if (m_food_node_ids.empty())
		return false;
	const v3opos_t current_position = getBasePosition();
	const auto foodRecentlyFailedAt = [&](const v3pos_t &position) {
		return std::any_of(m_failed_food.begin(), m_failed_food.end(),
				[&](const FailedFoodMemory &failure) {
					return failure.position.getDistanceFrom(position) <= 1;
				});
	};
	const float herd_strength = getHerdStrength();
	const v3pos_t center = oposToPos(current_position, BS);
	const pos_t radius = static_cast<pos_t>(std::ceil(m_definition->food_radius));
	float herd_center_x = current_position.X;
	float herd_center_z = current_position.Z;
	const float herd_radius = m_definition->herd_radius * BS;
	const float herd_vertical_radius = m_definition->herd_vertical_radius * BS;
	unsigned int herd_neighbors = 0;
	if (herd_strength > 0.0f && m_definition->herd_radius > 0.0f) {
		unsigned int examined = 0;
		for (const ServerActiveObjectPtr &object : m_nearby_objects) {
			auto *other = object ? dynamic_cast<FmMobSAO *>(object.get()) : nullptr;
			if (!other || other == this)
				continue;
			if (++examined > 64)
				break;
			if (other->isGone() || !isHerdCompatibleWith(*other) ||
					m_env->getActiveObject(other->getId()) != other)
				continue;
			const v3opos_t other_pos = other->getBasePosition();
			const float distance = std::hypot(
					other_pos.X - current_position.X, other_pos.Z - current_position.Z);
			const float vertical_distance = std::abs(other_pos.Y - current_position.Y);
			if (!std::isfinite(distance) || !std::isfinite(vertical_distance) ||
					distance >= herd_radius || vertical_distance >= herd_vertical_radius)
				continue;
			herd_center_x += other_pos.X;
			herd_center_z += other_pos.Z;
			++herd_neighbors;
		}
		if (herd_neighbors > 0) {
			herd_center_x /= herd_neighbors + 1;
			herd_center_z /= herd_neighbors + 1;
		}
	}
	const auto herdPenalty = [&](const v3opos_t &position) {
		if (herd_strength <= 0.0f)
			return 0.0f;
		const float distance =
				std::hypot(position.X - herd_center_x, position.Z - herd_center_z);
		return herd_strength * (distance + std::max(0.0f, distance - herd_radius));
	};
	const auto candidateIsCurrent = [&](const NodeFoodCandidate &candidate) {
		const MapNode node = m_env->getMap().getNodeTry(candidate.food_position);
		return !foodRecentlyFailedAt(candidate.food_position) &&
			   node.getContent() == candidate.content &&
			   canConsumeNodeTop(candidate.food_position, candidate.content) &&
			   !m_env->getMobEnvironment().isMobFoodReserved(
					   fm_mob_food_node_key(candidate.food_position), getGUID());
	};
	const auto chooseHeuristic = [&](const std::vector<NodeFoodCandidate> &candidates) {
		float best_score = std::numeric_limits<float>::max();
		bool found = false;
		std::vector<std::size_t> current_indices;
		std::vector<v3pos_t> protected_positions;
		current_indices.reserve(candidates.size());
		protected_positions.reserve(candidates.size());
		for (std::size_t i = 0; i < candidates.size(); ++i) {
			if (!candidateIsCurrent(candidates[i]))
				continue;
			current_indices.push_back(i);
			protected_positions.push_back(candidates[i].food_position);
		}
		std::vector<bool> protection_results;
		m_env->getScriptIface()->fm_mob_AreProtected(
				protected_positions, &protection_results);
		for (std::size_t j = 0; j < current_indices.size(); ++j) {
			if (j >= protection_results.size() || protection_results[j])
				continue;
			const NodeFoodCandidate &candidate = candidates[current_indices[j]];
			const v3opos_t food_position = intToFloat(candidate.food_position, BS);
			if (getBasePosition().getDistanceFrom(food_position) <= 1.5f * BS &&
					!interactionLineClear(food_position, true))
				continue;
			const float distance =
					static_cast<float>(getBasePosition().getDistanceFrom(food_position));
			const float score = distance + candidate.herd_penalty;
			if (score < best_score) {
				best_score = score;
				*food_pos = candidate.food_position;
				*food_content = candidate.content;
				found = true;
			}
		}
		return found;
	};
	if (m_food_route_pending) {
		if (m_food_route_future.valid() &&
				m_food_route_future.wait_for(std::chrono::seconds(0)) !=
						std::future_status::ready) {
			m_food_route_waiting = true;
			return false;
		}
		FmMobPathCostResult result;
		if (m_food_route_future.valid()) {
			try {
				result = m_food_route_future.get();
			} catch (const std::exception &) {
				result.complete = false;
			}
		}
		m_food_route_pending = false;
		const bool terrain_current =
				fm_mob_path_terrain_is_current(m_env->getMap(), m_food_route_revisions);
		m_food_route_revisions.clear();
		m_food_route_cancel.reset();
		v3opos_t current_feet = getBasePosition();
		if (!usesWaterMovement())
			current_feet.Y += (m_prop.collisionbox.MinEdge.Y + 0.5f) * BS;
		const v3pos_t route_start = oposToPos(current_feet, BS);
		const bool start_current =
				std::abs(static_cast<s64>(route_start.X) - m_food_route_start.X) <= 2 &&
				std::abs(static_cast<s64>(route_start.Y) - m_food_route_start.Y) <= 2 &&
				std::abs(static_cast<s64>(route_start.Z) - m_food_route_start.Z) <= 2;
		if (terrain_current && start_current) {
			if (result.complete) {
				float best_score = std::numeric_limits<float>::max();
				bool found = false;
				for (const FmMobPathTargetCost &route : result.costs) {
					for (const NodeFoodCandidate &candidate : m_food_route_candidates) {
						if (candidate.route_target != route.target ||
								!candidateIsCurrent(candidate))
							continue;
						const float route_cost =
								static_cast<float>(route.cost) * BS * 0.5f;
						const float score = route_cost + candidate.herd_penalty;
						if (score < best_score) {
							best_score = score;
							*food_pos = candidate.food_position;
							*food_content = candidate.content;
							found = true;
						}
					}
				}
				if (found) {
					m_food_route_candidates.clear();
					return true;
				}
				std::vector<std::size_t> current_indices;
				std::vector<v3pos_t> protected_positions;
				current_indices.reserve(m_food_route_candidates.size());
				protected_positions.reserve(m_food_route_candidates.size());
				for (std::size_t i = 0; i < m_food_route_candidates.size(); ++i) {
					const NodeFoodCandidate &candidate = m_food_route_candidates[i];
					if (!candidateIsCurrent(candidate))
						continue;
					current_indices.push_back(i);
					protected_positions.push_back(candidate.food_position);
				}
				std::vector<bool> protection_results;
				m_env->getScriptIface()->fm_mob_AreProtected(
						protected_positions, &protection_results);
				for (std::size_t j = 0; j < current_indices.size(); ++j) {
					if (j >= protection_results.size() || protection_results[j])
						continue;
					const NodeFoodCandidate &candidate =
							m_food_route_candidates[current_indices[j]];
					const v3opos_t food_position =
							intToFloat(candidate.food_position, BS);
					if (getBasePosition().getDistanceFrom(food_position) <= 1.5f * BS &&
							!interactionLineClear(food_position, true))
						continue;
					const bool has_route = std::any_of(result.costs.begin(),
							result.costs.end(), [&](const FmMobPathTargetCost &route) {
								return route.target == candidate.route_target;
							});
					if (!has_route)
						rememberFailedFood("", intToFloat(candidate.food_position, BS));
				}
				m_food_route_candidates.clear();
				return false;
			}
			if (chooseHeuristic(m_food_route_candidates)) {
				m_food_route_candidates.clear();
				return true;
			}
		}
		m_food_route_candidates.clear();
	}
	auto &candidates = m_food_route_candidates;
	candidates.clear();
	for (unsigned int attempt = 0; attempt < 12; ++attempt) {
		const pos_t dx = static_cast<pos_t>(nextRandom() % (2 * radius + 1)) - radius;
		const pos_t dz = static_cast<pos_t>(nextRandom() % (2 * radius + 1)) - radius;
		std::vector<NodeFoodCandidate> column_candidates;
		column_candidates.reserve(3);
		for (pos_t dy : {pos_t(1), pos_t(0), pos_t(-1)}) {
			const v3pos_t p = center + v3pos_t(dx, dy, dz);
			const MapNode node = m_env->getMap().getNodeTry(p);
			if (!std::binary_search(m_food_node_ids.begin(), m_food_node_ids.end(),
						node.getContent()))
				continue;
			if (!canConsumeNodeTop(p, node.getContent()) || foodRecentlyFailedAt(p) ||
					m_env->getMobEnvironment().isMobFoodReserved(
							fm_mob_food_node_key(p), getGUID()))
				continue;
			const v3opos_t node_pos = intToFloat(p, BS);
			if (getBasePosition().getDistanceFrom(node_pos) <= 1.5f * BS &&
					!interactionLineClear(node_pos, true))
				continue;
			const ContentFeatures &features = m_env->getGameDef()->ndef()->get(node);
			v3pos_t route_target = p;
			if (usesWaterMovement() || features.walkable) {
				if (route_target.Y == std::numeric_limits<pos_t>::max())
					continue;
				++route_target.Y;
			}
			if (std::none_of(candidates.begin(), candidates.end(),
						[&](const auto &entry) { return entry.food_position == p; }) &&
					std::none_of(column_candidates.begin(), column_candidates.end(),
							[&](const auto &entry) { return entry.food_position == p; }))
				column_candidates.push_back(
						{p, route_target, node.getContent(), herdPenalty(node_pos)});
		}
		std::vector<v3pos_t> protected_positions;
		protected_positions.reserve(column_candidates.size());
		for (const NodeFoodCandidate &candidate : column_candidates)
			protected_positions.push_back(candidate.food_position);
		std::vector<bool> protection_results;
		m_env->getScriptIface()->fm_mob_AreProtected(
				protected_positions, &protection_results);
		for (std::size_t i = 0; i < column_candidates.size(); ++i) {
			if (i < protection_results.size() && protection_results[i])
				continue;
			const NodeFoodCandidate &candidate = column_candidates[i];
			if (herd_strength <= 0.0f) {
				*food_pos = candidate.food_position;
				*food_content = candidate.content;
				return true;
			}
			candidates.push_back(candidate);
		}
	}
	if (candidates.empty())
		return false;
	if (m_env->getMobEnvironment().getMobWorkerPool().hasWorkers() &&
			m_env->getMobEnvironment().takeMobPathBudget()) {
		v3opos_t feet = getBasePosition();
		feet.Y += (m_prop.collisionbox.MinEdge.Y + 0.5f) * BS;
		const v3pos_t start = usesWaterMovement() ? center : oposToPos(feet, BS);
		std::vector<v3pos_t> targets;
		targets.reserve(candidates.size());
		for (const NodeFoodCandidate &candidate : candidates) {
			if (std::find(targets.begin(), targets.end(), candidate.route_target) ==
					targets.end())
				targets.push_back(candidate.route_target);
		}
		FmMobPathSnapshot snapshot;
		const aabb3f &box = m_prop.collisionbox;
		if (usesWaterMovement()) {
			const v3pos_t body_min = oposToPos(
					v3opos_t::from(box.MinEdge) * BS + v3opos_t(0.01f * BS), BS);
			const v3pos_t body_max = oposToPos(
					v3opos_t::from(box.MaxEdge) * BS - v3opos_t(0.01f * BS), BS);
			snapshot = fm_mob_snapshot_water_targets(m_env->getMap(),
					m_env->getGameDef()->ndef(), start, targets, body_min, body_max,
					m_avoid_node_ids, m_avoid_soft_node_ids,
					m_definition->avoid_soft_cost, m_definition->swims_in_lava);
		} else {
			const unsigned int max_jump = mobMaxJumpNodes(m_definition->jump_height);
			const unsigned int max_drop =
					static_cast<unsigned int>(std::floor(getMovementDropHeight()));
			const unsigned int clearance = static_cast<unsigned int>(std::clamp(
					static_cast<int>(std::ceil(box.MaxEdge.Y - box.MinEdge.Y)), 1, 16));
			snapshot = fm_mob_snapshot_ground_targets(m_env->getMap(),
					m_env->getGameDef()->ndef(), start, targets, max_jump, max_drop,
					clearance, m_avoid_node_ids, m_avoid_soft_node_ids,
					m_definition->avoid_soft_cost);
		}
		if (!snapshot.nodes.empty()) {
			auto &object_avoidance = m_food_object_avoidance_scratch;
			object_avoidance.clear();
			if (hasObjectAvoidanceSelectors() && m_definition->avoid_radius > 0.0f &&
					(m_definition->avoid_hard || m_definition->avoid_cost > 0.0f)) {
				object_avoidance.reserve(
						std::min<std::size_t>(m_nearby_objects.size(), 32));
				for (const auto &object : m_nearby_objects) {
					if (object && matchesAvoidanceTarget(object.get())) {
						object_avoidance.push_back({oposToPos(object->getBasePosition(),
															BS),
								m_definition->avoid_radius, m_definition->avoid_cost,
								m_definition->avoid_hard});
						if (object_avoidance.size() == 32)
							break;
					}
				}
			}
			appendHazardAvoidanceCosts(&object_avoidance);
			fm_mob_apply_object_avoidance_costs(snapshot, object_avoidance);
			m_food_route_revisions = snapshot.terrain_revisions;
			m_food_route_start = start;
			m_food_route_cancel = std::make_shared<std::atomic_bool>(false);
			m_food_route_future =
					m_env->getMobEnvironment().getMobWorkerPool().findPathCosts(
							std::move(snapshot), std::move(targets), m_food_route_cancel,
							getWorkerOwner());
			m_food_route_pending = true;
			m_food_route_waiting = true;
			return false;
		}
	}
	const bool found = chooseHeuristic(candidates);
	candidates.clear();
	return found;
}

bool FmMobSAO::isValidRatDen(const v3pos_t &position, bool *terrain_known)
{
	if (terrain_known)
		*terrain_known = false;
	if (!m_env || !terrain_known || position.X < -fm_mob_limits::max_position_nodes ||
			position.X > fm_mob_limits::max_position_nodes ||
			position.Y < -fm_mob_limits::max_position_nodes ||
			position.Y > fm_mob_limits::max_position_nodes ||
			position.Z < -fm_mob_limits::max_position_nodes ||
			position.Z > fm_mob_limits::max_position_nodes)
		return false;
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	if (!ndef)
		return false;

	const auto safe_terrain_node = [&](const v3pos_t &node_position, const MapNode &node,
										   bool require_support) {
		if (node.getContent() == CONTENT_IGNORE)
			return false;
		const ContentFeatures &features = ndef->get(node);
		return (!require_support || features.walkable) &&
			   features.liquid_type == LIQUID_NONE &&
			   itemgroup_get(features.groups, "lava") == 0 &&
			   features.damage_per_second == 0 &&
			   !m_env->getScriptIface()->fm_mob_IsProtected(node_position);
	};

	const v3pos_t floor_position = position + v3pos_t(0, -1, 0);
	const MapNode floor = m_env->getMap().getNodeTry(floor_position);
	if (floor.getContent() == CONTENT_IGNORE)
		return false;
	if (!safe_terrain_node(floor_position, floor, true)) {
		*terrain_known = true;
		return false;
	}
	if (!m_definition->den_required_group.empty() &&
			itemgroup_get(ndef->get(floor).groups, m_definition->den_required_group) <=
					0) {
		*terrain_known = true;
		return false;
	}

	const v3opos_t base = intToFloat(position, BS);
	const v3opos_t inset(0.01f * BS, 0.01f * BS, 0.01f * BS);
	const v3pos_t body_min = oposToPos(
			base + v3opos_t::from(m_prop.collisionbox.MinEdge) * BS + inset, BS);
	const v3pos_t body_max = oposToPos(
			base + v3opos_t::from(m_prop.collisionbox.MaxEdge) * BS - inset, BS);
	if (body_max.X < body_min.X || body_max.Y < body_min.Y || body_max.Z < body_min.Z ||
			body_max.X - body_min.X > 15 || body_max.Y - body_min.Y > 15 ||
			body_max.Z - body_min.Z > 15) {
		*terrain_known = true;
		return false;
	}
	for (pos_t z = body_min.Z; z <= body_max.Z; ++z)
		for (pos_t y = body_min.Y; y <= body_max.Y; ++y)
			for (pos_t x = body_min.X; x <= body_max.X; ++x) {
				const v3pos_t node_position(x, y, z);
				const MapNode node = m_env->getMap().getNodeTry(node_position);
				if (node.getContent() == CONTENT_IGNORE)
					return false;
				if (!safe_terrain_node(node_position, node, false)) {
					*terrain_known = true;
					return false;
				}
			}
	aabb3f body_box = m_prop.collisionbox;
	body_box.MinEdge *= BS;
	body_box.MaxEdge *= BS;
	if (collision_check_intersection(
				m_env, m_env->getGameDef(), body_box, oposToV3f(base), this, false)) {
		*terrain_known = true;
		return false;
	}

	const v3pos_t light_position = body_min;
	const MapNode light_node = m_env->getMap().getNodeTry(light_position);
	if (light_node.getContent() == CONTENT_IGNORE)
		return false;
	const u8 day_light =
			light_node.getLight(LIGHTBANK_DAY, ndef->getLightingFlags(light_node));
	const u8 night_light =
			light_node.getLight(LIGHTBANK_NIGHT, ndef->getLightingFlags(light_node));
	if (m_definition->den_require_dark && std::max(day_light, night_light) > 7) {
		*terrain_known = true;
		return false;
	}

	bool roof_found = false;
	const s64 roof_limit = static_cast<s64>(position.Y) +
						   std::max(1.0f, m_definition->den_roof_distance);
	for (s64 y = static_cast<s64>(body_max.Y) + 1; y <= roof_limit; ++y) {
		if (y < std::numeric_limits<pos_t>::min() ||
				y > std::numeric_limits<pos_t>::max())
			break;
		const v3pos_t node_position(position.X, static_cast<pos_t>(y), position.Z);
		const MapNode node = m_env->getMap().getNodeTry(node_position);
		if (node.getContent() == CONTENT_IGNORE)
			return false;
		const ContentFeatures &features = ndef->get(node);
		if (features.walkable) {
			if (!safe_terrain_node(node_position, node, true)) {
				*terrain_known = true;
				return false;
			}
			if (!m_definition->den_required_group.empty() &&
					itemgroup_get(features.groups, m_definition->den_required_group) <=
							0) {
				*terrain_known = true;
				return false;
			}
			roof_found = true;
			break;
		}
	}
	if (!roof_found) {
		*terrain_known = true;
		return false;
	}
	if (!m_definition->den_required_group.empty()) {
		bool stone_wall_found = false;
		for (const v3pos_t &offset : {v3pos_t(1, 0, 0), v3pos_t(-1, 0, 0),
					 v3pos_t(0, 0, 1), v3pos_t(0, 0, -1)}) {
			const v3pos_t wall_position = position + offset;
			const MapNode wall = m_env->getMap().getNodeTry(wall_position);
			if (wall.getContent() == CONTENT_IGNORE)
				return false;
			const ContentFeatures &features = ndef->get(wall);
			if (features.walkable && itemgroup_get(features.groups,
											 m_definition->den_required_group) > 0) {
				stone_wall_found = true;
				break;
			}
		}
		if (!stone_wall_found) {
			*terrain_known = true;
			return false;
		}
	}
	*terrain_known = true;
	return true;
}

void FmMobSAO::updateRatDen()
{
	if (m_definition->behavior != "rat" || m_definition->den_search_radius <= 0.0f ||
			m_den_search_timer > 0.0f || !m_has_home_anchor || !m_env)
		return;
	m_den_search_timer = m_definition->den_search_interval;

	if (m_home_is_den) {
		bool terrain_known = false;
		if (!isValidRatDen(m_home_position, &terrain_known)) {
			if (!terrain_known)
				return;
			m_home_position = m_home_anchor;
			m_home_is_den = false;
			m_den_route_failures = 0;
			m_den_cache_food_count = 0;
			m_den_cache_refresh_timer = 0.0f;
			m_has_roost_position = false;
			if (isLogSelected(FmMobTraceFamily::Food) && verbosestream)
				verbosestream
						<< "[fm_mob] event=den_abandoned reason=site_invalid species="
						<< m_init_name << " guid=" << getGUID() << " id=" << m_id
						<< std::endl;
		}
		if (m_home_is_den)
			return;
	}

	const pos_t radius = static_cast<pos_t>(std::floor(m_definition->den_search_radius));
	const s64 radius_squared = static_cast<s64>(radius) * radius;
	const v3pos_t origin = m_home_anchor;
	const v3pos_t start = oposToPos(getBasePosition(), BS);
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	if (!ndef)
		return;
	const unsigned int max_jump = mobMaxJumpNodes(m_definition->jump_height);
	const unsigned int max_drop = static_cast<unsigned int>(
			std::clamp(static_cast<int>(std::floor(getMovementDropHeight())), 0,
					static_cast<int>(FM_MOB_MAX_GROUND_DROP)));
	const unsigned int clearance = static_cast<unsigned int>(
			std::clamp(static_cast<int>(std::ceil(m_prop.collisionbox.MaxEdge.Y -
												  m_prop.collisionbox.MinEdge.Y)),
					1, 16));

	// Sample the full configured radius deterministically. Each horizontal ring
	// checks eight compass/intercardinal points; their vertical offsets rotate
	// through nearby floors. Route checks then cover both the nearest shelters
	// and candidates distributed across the remaining radius.
	constexpr std::size_t MAX_DEN_CANDIDATES = 256;
	constexpr std::size_t MAX_DEN_ROUTE_CHECKS = 16;
	constexpr std::array<pos_t, 9> vertical_offsets = {0, 1, -1, 2, -2, 3, -3, 4, -4};
	constexpr std::array<v3pos_t, 8> directions = {v3pos_t(1, 0, 0), v3pos_t(1, 0, 1),
			v3pos_t(0, 0, 1), v3pos_t(-1, 0, 1), v3pos_t(-1, 0, 0), v3pos_t(-1, 0, -1),
			v3pos_t(0, 0, -1), v3pos_t(1, 0, -1)};
	std::vector<v3pos_t> valid_candidates;
	valid_candidates.reserve(MAX_DEN_CANDIDATES);
	const auto consider = [&](pos_t dx, pos_t dy, pos_t dz) {
		if (valid_candidates.size() >= MAX_DEN_CANDIDATES ||
				static_cast<s64>(dx) * dx + static_cast<s64>(dz) * dz > radius_squared)
			return;
		const s64 x = static_cast<s64>(origin.X) + dx;
		const s64 y = static_cast<s64>(origin.Y) + dy;
		const s64 z = static_cast<s64>(origin.Z) + dz;
		if (x < std::numeric_limits<pos_t>::min() ||
				x > std::numeric_limits<pos_t>::max() ||
				y < std::numeric_limits<pos_t>::min() ||
				y > std::numeric_limits<pos_t>::max() ||
				z < std::numeric_limits<pos_t>::min() ||
				z > std::numeric_limits<pos_t>::max())
			return;
		const v3pos_t candidate(
				static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z));
		bool terrain_known = false;
		if (isValidRatDen(candidate, &terrain_known) && terrain_known)
			valid_candidates.push_back(candidate);
	};

	for (pos_t vertical_offset : vertical_offsets)
		consider(0, vertical_offset, 0);
	for (pos_t distance = 1;
			distance <= radius && valid_candidates.size() < MAX_DEN_CANDIDATES;
			++distance) {
		for (std::size_t direction = 0; direction < directions.size(); ++direction) {
			const pos_t dx = directions[direction].X * distance;
			const pos_t dz = directions[direction].Z * distance;
			const pos_t dy =
					vertical_offsets[(static_cast<std::size_t>(distance) + direction) %
									 vertical_offsets.size()];
			consider(dx, dy, dz);
		}
	}

	std::vector<std::size_t> route_indices;
	const std::size_t candidate_count = valid_candidates.size();
	const std::size_t nearest_count = std::min<std::size_t>(8, candidate_count);
	for (std::size_t i = 0; i < nearest_count; ++i)
		route_indices.push_back(i);
	if (candidate_count > nearest_count && route_indices.size() < MAX_DEN_ROUTE_CHECKS) {
		const std::size_t remaining_slots = MAX_DEN_ROUTE_CHECKS - route_indices.size();
		const std::size_t remaining_candidates = candidate_count - nearest_count;
		for (std::size_t i = 0; i < remaining_slots; ++i) {
			const std::size_t index =
					nearest_count + (i * (remaining_candidates - 1)) /
											std::max<std::size_t>(1, remaining_slots - 1);
			if (route_indices.empty() || route_indices.back() != index)
				route_indices.push_back(index);
		}
	}
	for (std::size_t index : route_indices) {
		const v3pos_t &candidate = valid_candidates[index];
		FmMobPathSnapshot snapshot = fm_mob_snapshot_ground_path(m_env->getMap(), ndef,
				start, candidate, max_jump, max_drop, clearance, m_avoid_node_ids,
				m_avoid_soft_node_ids, m_definition->avoid_soft_cost);
		if (snapshot.nodes.empty() ||
				fm_mob_find_ground_path(snapshot, nullptr, 2048).empty())
			continue;
		m_home_position = candidate;
		m_home_is_den = true;
		m_den_route_failures = 0;
		m_den_cache_food_count = 0;
		m_den_cache_refresh_timer = 0.0f;
		m_has_roost_position = false;
		if (isLogSelected(FmMobTraceFamily::Food))
			verbosestream << "[fm_mob] event=den_selected reason=validated_route species="
						  << m_init_name << " guid=" << getGUID() << " id=" << m_id
						  << " x=" << candidate.X << " y=" << candidate.Y
						  << " z=" << candidate.Z << std::endl;
		return;
	}
}

int FmMobSAO::countRatDenFood() const
{
	if (!m_env || !m_home_is_den || m_definition->den_cache_radius <= 0.0f)
		return 0;
	std::vector<ServerActiveObjectPtr> objects;
	const v3opos_t den = intToFloat(m_home_position, BS);
	m_env->getMobEnvironment().getMobPerceptionObjects(
			den, m_definition->den_cache_radius * BS, 64, &objects);
	if (objects.size() >= 64)
		return m_definition->den_cache_capacity;
	struct FoodStackCandidate
	{
		v3pos_t position;
		int count = 0;
	};
	std::vector<FoodStackCandidate> candidates;
	candidates.reserve(objects.size());
	for (const auto &object : objects) {
		if (!object || object->isGone() ||
				object->getBasePosition().getDistanceFrom(den) >
						m_definition->den_cache_radius * BS)
			continue;
		int stack_count = 0;
		if (auto *item = dynamic_cast<epixel::ItemSAO *>(object.get())) {
			const ItemStack &stack = item->getItemStack();
			if (matchesFoodDiet(stack))
				stack_count = stack.count;
		} else if (auto *entity = dynamic_cast<LuaEntitySAO *>(object.get());
				entity && entity->getName() == "__builtin:item") {
			const ItemStack *stack = entity->getFmWieldItemStack();
			if (stack && matchesFoodDiet(*stack))
				stack_count = stack->count;
		}
		if (stack_count <= 0)
			continue;
		candidates.push_back({oposToPos(object->getBasePosition(), BS), stack_count});
	}
	std::vector<v3pos_t> positions;
	positions.reserve(candidates.size());
	for (const auto &candidate : candidates)
		positions.push_back(candidate.position);
	std::vector<bool> protected_positions;
	m_env->getScriptIface()->fm_mob_AreProtected(positions, &protected_positions);
	int count = 0;
	for (std::size_t i = 0; i < candidates.size(); ++i) {
		if (i < protected_positions.size() && protected_positions[i])
			continue;
		count += candidates[i].count;
		if (count >= m_definition->den_cache_capacity)
			return m_definition->den_cache_capacity;
	}
	return count;
}

void FmMobSAO::updateRatDenFoodCount()
{
	if (m_definition->behavior != "rat" || !m_home_is_den ||
			m_den_cache_refresh_timer > 0.0f)
		return;
	m_den_cache_food_count = countRatDenFood();
	m_den_cache_refresh_timer = 3.0f;
}

void FmMobSAO::cancelFoodAction(const std::string &reason)
{
	const bool active = !m_food_action_key.empty();
	if (active && m_env)
		m_env->getMobEnvironment().releaseMobFood(m_food_action_key, getGUID());
	m_food_action_key.clear();
	m_food_action_guid.clear();
	m_food_action_id = 0;
	m_food_action_remaining = 0.0f;
	m_food_action_is_node = false;
	m_food_action_collect = false;
	m_food_action_node = MapNode(CONTENT_IGNORE);
	if (active && !reason.empty())
		m_last_decision_failure = reason;
}

bool FmMobSAO::dropCarriedFood(const v3opos_t &position, bool force)
{
	if (!m_env || m_carried_food.empty() || m_carried_food.count != 1 ||
			m_carried_food.getItemString().size() > FM_MOB_MAX_CARRIED_FOOD)
		return false;
	const v3pos_t node_position = oposToPos(position, BS);
	if (!hasGroundSupport(position) || isDangerousAt(position) ||
			m_env->getScriptIface()->fm_mob_IsProtected(node_position))
		return false;
	if (!force && m_home_is_den &&
			position.getDistanceFrom(intToFloat(m_home_position, BS)) <=
					m_definition->den_cache_radius * BS) {
		bool terrain_known = false;
		if (!isValidRatDen(m_home_position, &terrain_known) || !terrain_known)
			return false;
		m_den_cache_food_count = countRatDenFood();
		m_den_cache_refresh_timer = 3.0f;
		if (m_den_cache_food_count >= m_definition->den_cache_capacity)
			return false;
	}
	auto dropped_item =
			m_env->spawnItemActiveObject(m_carried_food.name, position, m_carried_food);
	if (!dropped_item)
		return false;
	const std::uint64_t transfer_id =
			m_env->getMobEnvironment().prepareMobFoodTransferPair(
					this, dropped_item.get(), true);
	if (!transfer_id) {
		dropped_item->markForRemoval();
		return false;
	}
	m_carried_food.clear();
	m_den_cache_refresh_timer = 0.0f;
	if (!m_env->getMobEnvironment().finishMobFoodTransferPair(
				transfer_id, this, dropped_item.get()))
		warningstream
				<< "[fm_mob] food drop checkpoint failed; transfer may not be durable species="
				<< m_init_name << " guid=" << getGUID() << std::endl;
	return true;
}

bool FmMobSAO::saveFoodEffects()
{
	if (!m_static_exists)
		return true;
	m_env->getMobEnvironment().syncActiveObjectStaticState(this);
	const v3pos_t block_position(m_static_block.X, m_static_block.Y, m_static_block.Z);
	MapBlock *block = m_env->getMap().emergeBlock(block_position, false);
	return block && m_env->getMobEnvironment().saveMobMapBlock(block);
}

bool FmMobSAO::continueCarriedFood()
{
	if (m_carried_food.empty())
		return false;
	const bool needs_food =
			(m_definition->hunger_max > 0.0f &&
					m_hunger < m_definition->hunger_max *
									   m_definition->food_seek_fraction) ||
			(m_definition->food_hp > 0.0f && getHP() < m_prop.hp_max) || needsStatFood();
	if (needs_food) {
		const std::string food_name = m_carried_food.name;
		m_carried_food.clear();
		startEating(food_name, {}, false);
		m_current_goal = "eat_carried";
		if (saveFoodEffects()) {
			if (!isGone() && m_instance_callbacks.has_on_eat_callback)
				m_env->getScriptIface()->fm_mob_Ate(m_id, food_name);
		} else {
			warningstream << "[fm_mob] carried food effect checkpoint failed species="
						  << m_init_name << " guid=" << getGUID() << std::endl;
		}
		return true;
	}
	if (!m_home_is_den) {
		if (dropCarriedFood(getBasePosition())) {
			m_current_goal = "drop_carried_food";
			return true;
		}
		return false;
	}
	const v3opos_t den = intToFloat(m_home_position, BS);
	if (getBasePosition().getDistanceFrom(den) > 1.5f * BS) {
		m_current_goal = "return_den";
		moveToward(den, false);
		if (m_path_failed && !m_path_deferred) {
			if (++m_den_route_failures >= 3) {
				m_home_position = m_home_anchor;
				m_home_is_den = false;
				m_den_route_failures = 0;
				m_den_search_timer = 0.0f;
				m_den_cache_food_count = 0;
				m_den_cache_refresh_timer = 0.0f;
				m_path.clear();
				m_path_terrain_revisions.clear();
				m_path_retry_timer = 0.0f;
				m_path_failed = false;
				m_last_decision_failure = "den_route_failed";
				return continueCarriedFood();
			}
		}
		return true;
	}
	m_den_route_failures = 0;
	updateRatDenFoodCount();
	if (dropCarriedFood(den)) {
		m_current_goal = "cache_food";
		return true;
	}
	// Another rat may have filled the cache while this one was returning.
	m_current_goal = "cache_wait";
	v3f velocity = getVelocity();
	velocity.X = velocity.Z = 0.0f;
	setVelocity(velocity);
	return true;
}

bool FmMobSAO::continueFoodAction(float elapsed)
{
	if (m_food_action_key.empty())
		return false;
	m_current_goal = m_food_action_collect	 ? "collect_food"
					 : m_food_action_is_node ? "graze"
											 : "eat";
	v3f velocity = getVelocity();
	velocity.X = velocity.Z = 0.0f;
	if (usesWaterMovement())
		velocity.Y = 0.0f;
	setVelocity(velocity);
	m_food_action_remaining =
			std::max(0.0f, m_food_action_remaining - std::clamp(elapsed, 0.0f, 1.0f));

	const v3opos_t pos = getBasePosition();
	const v3opos_t food_pos = m_food_action_pos;
	const float reach = m_food_action_is_node ? 1.5f : 1.3f;
	if (pos.getDistanceFrom(food_pos) > reach * BS) {
		cancelFoodAction("food_out_of_reach");
		return false;
	}
	const v3pos_t protection_pos = oposToPos(food_pos, BS);
	const bool protected_food =
			m_env->getScriptIface()->fm_mob_IsProtected(protection_pos);
	if (isGone()) {
		cancelFoodAction("removed");
		return false;
	}
	if (protected_food || !interactionLineClear(food_pos, m_food_action_is_node) ||
			m_env->getMobEnvironment().isMobFoodReserved(m_food_action_key, getGUID())) {
		const std::string failed_guid = m_food_action_guid;
		const bool was_node = m_food_action_is_node;
		cancelFoodAction(protected_food ? "food_protected" : "food_obstructed");
		if (!was_node)
			rememberFailedFood(failed_guid, food_pos);
		return true;
	}

	ItemStack consumed;
	bool empty = false;
	ServerActiveObject *food_source = nullptr;
	MapBlock *node_food_block = nullptr;
	std::uint64_t transfer_id = 0;
	std::uint64_t node_food_transaction_id = 0;
	MapNode node_replacement(CONTENT_AIR);
	if (m_food_action_is_node) {
		for (const auto &[source, target] : m_food_node_regrowth) {
			if (source == m_food_action_node.getContent()) {
				node_replacement = MapNode(target);
				break;
			}
		}
		if (m_definition->food_node_level_step > 0 &&
				m_food_action_node.param2 > m_definition->food_node_level_step) {
			node_replacement = m_food_action_node;
			node_replacement.param2 -= m_definition->food_node_level_step;
		}
	}
	if (m_food_action_is_node) {
		const v3pos_t node_pos = oposToPos(food_pos, BS);
		const MapNode current = m_env->getMap().getNodeTry(node_pos);
		if (current != m_food_action_node ||
				!canConsumeNodeTop(node_pos, current.getContent())) {
			cancelFoodAction("food_changed_or_unavailable");
			return true;
		}
	} else {
		food_source = m_env->getActiveObject(m_food_action_id);
		const bool is_native_item =
				dynamic_cast<epixel::ItemSAO *>(food_source) != nullptr;
		auto *entity = dynamic_cast<LuaEntitySAO *>(food_source);
		if (!food_source || food_source->isGone() ||
				(!is_native_item && (!entity || entity->getName() != "__builtin:item")) ||
				food_source->getGUID() != m_food_action_guid ||
				food_source->getBasePosition() != food_pos) {
			cancelFoodAction("food_changed_or_unavailable");
			return true;
		}
	}

	if (m_food_action_remaining > 0.0f) {
		m_env->getMobEnvironment().reserveMobFood(
				m_food_action_key, getGUID(), m_food_action_remaining + 0.5f);
		return true;
	}
	const bool beneficial =
			(m_definition->hunger_max > 0.0f && m_definition->food_hunger > 0.0f &&
					m_hunger < m_definition->hunger_max) ||
			(m_definition->food_hp > 0.0f && getHP() < m_prop.hp_max) || canBenefitStat();
	if (!m_food_action_collect && !beneficial) {
		cancelFoodAction("food_not_needed");
		return false;
	}
	if (!m_food_action_is_node) {
		transfer_id =
				m_env->getMobEnvironment().prepareMobFoodTransferPair(this, food_source);
		if (!transfer_id) {
			cancelFoodAction("food_transfer_prepare_failed");
			return true;
		}
	} else if (m_static_exists) {
		const v3pos_t node_pos = oposToPos(food_pos, BS);
		const v3bpos_t node_block = getNodeBlockPos(node_pos);
		const v3bpos_t mob_block(m_static_block.X, m_static_block.Y, m_static_block.Z);
		if (node_block != mob_block) {
			node_food_transaction_id =
					m_env->getMobEnvironment().prepareMobNodeFoodMutation(
							this, node_pos, m_food_action_node, node_replacement);
			if (!node_food_transaction_id) {
				cancelFoodAction("node_food_prepare_failed");
				return true;
			}
		}
	}

	if (m_food_action_is_node) {
		const v3pos_t node_pos = oposToPos(food_pos, BS);
		if (!m_env->setNode(node_pos, node_replacement)) {
			cancelFoodAction("food_changed_or_unavailable");
			return true;
		}
		node_food_block = m_env->getMap().emergeBlock(getNodeBlockPos(node_pos), false);
		if (!node_food_block) {
			warningstream
					<< "[fm_mob] node food block unavailable after mutation species="
					<< m_init_name << " guid=" << getGUID() << std::endl;
			return true;
		}
		consumed.name = m_env->getGameDef()->ndef()->get(m_food_action_node).name;
	} else {
		bool native_item_handled = false;
		bool took_food = takeNativeFoodItem(
				m_food_action_id, &consumed, &empty, &native_item_handled, true);
		if (!native_item_handled)
			took_food = m_env->getScriptIface()->fm_mob_TakeFood(
					m_id, m_food_action_id, &consumed, &empty, true);
		if (!took_food) {
			if (!m_env->getMobEnvironment().abortMobFoodTransferPair(
						transfer_id, this, m_food_action_guid))
				warningstream << "[fm_mob] rejected food pickup remains pending transfer="
							  << transfer_id << " species=" << m_init_name
							  << " guid=" << getGUID() << std::endl;
			warningstream << "[fm_mob] prepared food pickup did not commit species="
						  << m_init_name << " guid=" << getGUID() << std::endl;
			cancelFoodAction("food_changed_or_unavailable");
			return true;
		}
	}

	if (!m_food_action_is_node && empty) {
		ServerActiveObject *current = m_env->getActiveObject(m_food_action_id);
		if (current && current->getGUID() == m_food_action_guid)
			current->markForRemoval();
	}
	const bool was_node = m_food_action_is_node;
	const bool was_collect = m_food_action_collect;
	const u16 food_id = m_food_action_id;
	const std::string food_guid = m_food_action_guid;
	cancelFoodAction();
	if (was_collect && !isGone()) {
		m_carried_food = consumed;
		m_current_goal = "return_den";
		if (was_node && node_food_transaction_id &&
				!m_env->getMobEnvironment().finishMobNodeFoodMutation(
						node_food_transaction_id, this)) {
			warningstream
					<< "[fm_mob] node food pickup commit failed; prepared transaction will roll back species="
					<< m_init_name << " guid=" << getGUID() << std::endl;
			return true;
		}
		food_source = was_node ? nullptr : m_env->getActiveObject(food_id);
		if (food_source && food_source->getGUID() != food_guid)
			food_source = nullptr;
		if (!was_node &&
				(!food_source || !m_env->getMobEnvironment().finishMobFoodTransferPair(
										 transfer_id, this, food_source))) {
			warningstream
					<< "[fm_mob] food pickup commit failed; prepared transfer will roll back species="
					<< m_init_name << " guid=" << getGUID() << std::endl;
			return true;
		}
		continueCarriedFood();
	} else if (!isGone()) {
		startEating(consumed.name, {}, false);
		m_current_goal = was_node ? "graze" : "eat";
		if (was_node) {
			bool effects_saved = false;
			const v3pos_t node_block_pos = node_food_block->getPos();
			const bool same_block = m_static_exists &&
									m_static_block.X == node_block_pos.X &&
									m_static_block.Y == node_block_pos.Y &&
									m_static_block.Z == node_block_pos.Z;
			if (node_food_transaction_id) {
				effects_saved = m_env->getMobEnvironment().finishMobNodeFoodMutation(
						node_food_transaction_id, this);
			} else if (same_block) {
				m_env->getMobEnvironment().syncActiveObjectStaticState(this);
				effects_saved =
						m_env->getMobEnvironment().saveMobMapBlock(node_food_block);
			} else {
				effects_saved =
						m_env->getMobEnvironment().saveMobMapBlock(node_food_block) &&
						saveFoodEffects();
			}
			if (effects_saved) {
				if (!isGone() && m_instance_callbacks.has_on_eat_callback)
					m_env->getScriptIface()->fm_mob_Ate(m_id, consumed.name);
			} else {
				warningstream << "[fm_mob] node food commit failed species="
							  << m_init_name << " guid=" << getGUID() << std::endl;
			}
		} else {
			if (m_env->getMobEnvironment().finishMobFoodTransferPair(
						transfer_id, this, food_source)) {
				if (!isGone() && m_instance_callbacks.has_on_eat_callback)
					m_env->getScriptIface()->fm_mob_Ate(m_id, consumed.name);
			} else {
				if (m_instance_callbacks.has_on_eat_callback)
					m_env->getMobEnvironment().deferMobFoodTransferAteCallback(
							transfer_id, this, consumed.name);
				warningstream
						<< "[fm_mob] food consumption commit failed; prepared transfer will roll back species="
						<< m_init_name << " guid=" << getGUID() << std::endl;
				return true;
			}
		}
	}
	return true;
}

void FmMobSAO::startEating(
		const std::string &food_name, const std::string &receipt_id, bool notify_lua)
{
	if (!receipt_id.empty() && !hasFoodReceipt(receipt_id)) {
		if (m_food_receipts.size() >= FM_MOB_MAX_FOOD_RECEIPTS)
			m_food_receipts.erase(m_food_receipts.begin());
		m_food_receipts.push_back(receipt_id);
	}
	if (isLogSelected(FmMobTraceFamily::Food) && verbosestream)
		verbosestream << "[fm_mob] event=food_consumed reason=committed species="
					  << m_init_name << " guid=" << getGUID() << " id=" << m_id
					  << " item=" << food_name << std::endl;
	m_food_cooldown = m_definition->food_interval;
	if (m_definition->hunger_max > 0.0f)
		m_hunger =
				std::min(m_definition->hunger_max, m_hunger + m_definition->food_hunger);
	if (m_definition->food_hp > 0.0f && getHP() < m_prop.hp_max)
		setHP(static_cast<s32>(getHP() + std::ceil(m_definition->food_hp)),
				PlayerHPChangeReason(PlayerHPChangeReason::SET_HP));
	for (const auto &[id, amount] : m_definition->food_stat_effects) {
		const size_t index = findStat(id);
		if (index < m_stat_values.size()) {
			const auto &stat = m_definition->stat_defaults[index];
			m_stat_values[index] =
					std::clamp(m_stat_values[index] + amount, stat.minimum, stat.maximum);
		}
	}
	if (notify_lua && !isGone() && m_instance_callbacks.has_on_eat_callback)
		m_env->getScriptIface()->fm_mob_Ate(m_id, food_name);
}

bool FmMobSAO::feedFoodItem(const ItemStack &food)
{
	if (!canFeedFoodItem(food))
		return false;
	cancelFoodAction();
	promoteToNearTier();
	m_current_goal = "eat";
	startEating(food.name);
	return true;
}

bool FmMobSAO::feedFoodItemOnce(const ItemStack &food, const std::string &receipt_id)
{
	if (receipt_id.empty() || receipt_id.size() > 128)
		return false;
	if (hasFoodReceipt(receipt_id))
		return persistStaticState();
	if (!m_static_exists || !isStaticAllowed())
		return false;
	if (!canFeedFoodItem(food))
		return false;
	cancelFoodAction();
	promoteToNearTier();
	m_current_goal = "eat";
	const float old_hunger = m_hunger;
	const float old_food_cooldown = m_food_cooldown;
	const s32 old_hp = getHP();
	const auto old_stats = m_stat_values;
	const auto old_receipts = m_food_receipts;
	startEating(food.name, receipt_id, false);
	if (!persistStaticState()) {
		m_hunger = old_hunger;
		m_food_cooldown = old_food_cooldown;
		m_stat_values = old_stats;
		m_food_receipts = old_receipts;
		if (getHP() != old_hp)
			setHP(old_hp, PlayerHPChangeReason(PlayerHPChangeReason::SET_HP));
		syncStaticState();
		return false;
	}
	if (!isGone() && m_instance_callbacks.has_on_eat_callback)
		m_env->getScriptIface()->fm_mob_Ate(m_id, food.name);
	return true;
}

bool FmMobSAO::canFeedFoodItem(const ItemStack &food) const
{
	if (isGone() || !m_native_instance_added || !matchesFoodDiet(food))
		return false;
	return (((m_definition->hunger_max > 0.0f && m_definition->food_hunger > 0.0f &&
					 m_hunger < m_definition->hunger_max) ||
					(m_definition->food_hp > 0.0f && getHP() < m_prop.hp_max)) ||
			canBenefitStat());
}

bool FmMobSAO::matchesFoodDiet(const ItemStack &food) const
{
	if (food.empty() || !m_env->getGameDef()->idef()->isKnown(food.name))
		return false;
	const ItemDefinition &item = m_env->getGameDef()->idef()->get(food.name);
	for (const std::string &selector : m_definition->food_items) {
		if (selector == food.name ||
				(selector.rfind("group:", 0) == 0 &&
						itemgroup_get(item.groups, selector.substr(6)) > 0)) {
			return true;
		}
	}
	return false;
}

bool FmMobSAO::takeNativeFoodItem(u16 item_id, ItemStack *consumed, bool *item_empty,
		bool *handled, bool defer_static_sync)
{
	if (handled)
		*handled = false;
	if (!consumed || !item_empty || !handled || isGone())
		return false;
	auto *item = dynamic_cast<epixel::ItemSAO *>(m_env->getActiveObject(item_id));
	if (!item)
		return false;
	*handled = true;
	if (item->isGone() || !matchesFoodDiet(item->getItemStack()) ||
			!item->takeOneItem(consumed, !defer_static_sync))
		return false;
	*item_empty = item->getItemStack().empty();
	return true;
}

std::size_t FmMobSAO::findStat(const std::string &id) const
{
	const auto it = std::find_if(m_definition->stat_defaults.begin(),
			m_definition->stat_defaults.end(),
			[&](const auto &stat) { return stat.id == id; });
	return it == m_definition->stat_defaults.end()
				   ? m_definition->stat_defaults.size()
				   : std::distance(m_definition->stat_defaults.begin(), it);
}

std::vector<std::pair<std::string, float>> FmMobSAO::getStats() const
{
	std::vector<std::pair<std::string, float>> result;
	result.reserve(std::min(m_stat_values.size(), m_definition->stat_defaults.size()));
	for (size_t i = 0;
			i < std::min(m_stat_values.size(), m_definition->stat_defaults.size()); ++i)
		result.emplace_back(m_definition->stat_defaults[i].id, m_stat_values[i]);
	return result;
}

bool FmMobSAO::setStat(const std::string &id, float value)
{
	const size_t index = findStat(id);
	if (index >= m_stat_values.size() || !std::isfinite(value))
		return false;
	const auto &stat = m_definition->stat_defaults[index];
	m_stat_values[index] = std::clamp(value, stat.minimum, stat.maximum);
	return true;
}

bool FmMobSAO::needsStatFood() const
{
	for (size_t i = 0;
			i < std::min(m_stat_values.size(), m_definition->stat_defaults.size()); ++i) {
		const auto &stat = m_definition->stat_defaults[i];
		if (!stat.seek_food || m_stat_values[i] >= stat.seek_below)
			continue;
		for (const auto &[id, amount] : m_definition->food_stat_effects)
			if (id == stat.id && amount > 0.0f)
				return true;
	}
	return false;
}

bool FmMobSAO::canBenefitStat() const
{
	for (const auto &[id, amount] : m_definition->food_stat_effects) {
		if (amount <= 0.0f)
			continue;
		const size_t index = findStat(id);
		if (index < m_stat_values.size() &&
				m_stat_values[index] < m_definition->stat_defaults[index].maximum)
			return true;
	}
	return false;
}
