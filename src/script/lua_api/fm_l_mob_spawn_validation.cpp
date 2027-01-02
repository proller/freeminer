// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_validation_common.h"

const char *fmValidateNativeMobSpawnCandidate(ServerEnvironment *env, double x, double y,
		double z, double ground_y, const std::array<double, 6> &box, bool swims,
		bool swims_in_lava, double extra_headroom, bool check_support,
		bool check_collision, const std::string &actor)
{
	if (!env)
		return "unloaded";
	const double limit = fm_mob_limits::max_position_nodes;
	const double position[] = {x, y, z};
	if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
			!std::isfinite(ground_y) || std::abs(x) > limit || std::abs(y) > limit ||
			std::abs(z) > limit || std::abs(ground_y) > limit ||
			!std::isfinite(extra_headroom) || extra_headroom < 0.0 || box[0] > box[3] ||
			box[1] > box[4] || box[2] > box[5])
		return "invalid_collisionbox";
	for (double edge : box) {
		if (!std::isfinite(edge))
			return "invalid_collisionbox";
	}
	std::array<pos_t, 3> low{}, high{};
	std::uint64_t volume = 1;
	for (int axis = 0; axis < 3; ++axis) {
		const double low_coordinate = std::floor(position[axis] + box[axis] + 0.500001);
		const double high_coordinate =
				std::floor(position[axis] + box[axis + 3] + 0.499999);
		if (!std::isfinite(low_coordinate) || !std::isfinite(high_coordinate) ||
				low_coordinate < -limit || high_coordinate > limit)
			return "invalid_collisionbox";
		low[axis] = static_cast<pos_t>(low_coordinate);
		high[axis] = static_cast<pos_t>(high_coordinate);
		if (low[axis] > high[axis])
			high[axis] = low[axis];
		const std::uint64_t extent =
				static_cast<std::uint64_t>(high[axis] - low[axis] + 1);
		if (extent > 128 / volume)
			return "invalid_collisionbox";
		volume *= extent;
	}
	const v3pos_t ground_node(static_cast<pos_t>(std::floor(x + 0.5)),
			static_cast<pos_t>(std::floor(ground_y + 0.5)),
			static_cast<pos_t>(std::floor(z + 0.5)));
	if (env->getScriptIface()->fm_mob_IsProtected(ground_node, actor))
		return "protected";
	for (pos_t vx = low[0]; vx <= high[0]; ++vx) {
		for (pos_t vy = low[1]; vy <= high[1]; ++vy) {
			for (pos_t vz = low[2]; vz <= high[2]; ++vz) {
				if (env->getScriptIface()->fm_mob_IsProtected(v3pos_t(vx, vy, vz), actor))
					return "protected";
			}
		}
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	thread_local std::vector<aabb3f> node_boxes;
	node_boxes.reserve(4);
	auto collision_boxes = [&](const MapNode &node, const v3pos_t &node_pos) {
		node_boxes.clear();
		node.getCollisionBoxes(ndef, &node_boxes, node.getNeighbors(node_pos, &map));
	};
	for (pos_t vx = low[0]; vx <= high[0]; ++vx) {
		for (pos_t vy = low[1]; vy <= high[1]; ++vy) {
			for (pos_t vz = low[2]; vz <= high[2]; ++vz) {
				const v3pos_t node_pos(vx, vy, vz);
				const MapNode node = map.getNodeTry(node_pos);
				if (node.getContent() == CONTENT_IGNORE ||
						!env->isActiveBlock(nodeBlockPosition(node_pos)))
					return "unloaded";
				const ContentFeatures &features = ndef->get(node);
				const bool lava = features.getGroup("lava") > 0;
				if (features.damage_per_second > 0.0f && !(swims_in_lava && lava))
					return "hazard";
				if (swims) {
					if (features.liquid_type == LIQUID_NONE || (swims_in_lava && !lava) ||
							(!swims_in_lava && (features.getGroup("water") <= 0 || lava)))
						return swims_in_lava ? "lava_habitat" : "water_habitat";
				} else if (features.liquid_type != LIQUID_NONE) {
					return "hazard";
				}
				if (!features.walkable)
					continue;
				collision_boxes(node, node_pos);
				for (const aabb3f &part : node_boxes) {
					if (x + box[0] < vx + part.MaxEdge.X &&
							x + box[3] > vx + part.MinEdge.X &&
							y + box[1] < vy + part.MaxEdge.Y - 0.000001 &&
							y + box[4] > vy + part.MinEdge.Y + 0.000001 &&
							z + box[2] < vz + part.MaxEdge.Z &&
							z + box[5] > vz + part.MinEdge.Z)
						return "clearance";
				}
			}
		}
	}
	if (extra_headroom > 0.0) {
		const double head_bottom = y + box[4];
		const double head_top = head_bottom + extra_headroom;
		const double first_y_value = std::floor(head_bottom + 0.500001);
		const double last_y_value = std::floor(head_top + 0.499999);
		if (!std::isfinite(first_y_value) || !std::isfinite(last_y_value) ||
				first_y_value < -limit || last_y_value > limit)
			return "headroom_bounds";
		const pos_t first_y = static_cast<pos_t>(first_y_value);
		const pos_t last_y = static_cast<pos_t>(last_y_value);
		for (pos_t vx = low[0]; vx <= high[0]; ++vx) {
			for (pos_t vy = first_y; vy <= last_y; ++vy) {
				for (pos_t vz = low[2]; vz <= high[2]; ++vz) {
					const v3pos_t node_pos(vx, vy, vz);
					const MapNode node = map.getNodeTry(node_pos);
					if (node.getContent() == CONTENT_IGNORE ||
							!env->isActiveBlock(nodeBlockPosition(node_pos)))
						return "headroom_unloaded";
					const ContentFeatures &features = ndef->get(node);
					if (features.damage_per_second > 0.0f ||
							features.liquid_type != LIQUID_NONE)
						return "headroom_hazard";
					if (!features.walkable)
						continue;
					collision_boxes(node, node_pos);
					for (const aabb3f &part : node_boxes) {
						if (x + box[0] < vx + part.MaxEdge.X &&
								x + box[3] > vx + part.MinEdge.X &&
								head_bottom < vy + part.MaxEdge.Y - 0.000001 &&
								head_top > vy + part.MinEdge.Y + 0.000001 &&
								z + box[2] < vz + part.MaxEdge.Z &&
								z + box[5] > vz + part.MinEdge.Z)
							return "headroom";
					}
				}
			}
		}
	}
	if (check_support) {
		const double bottom_y = y + box[1];
		const double floor_y_value = std::floor(bottom_y + 0.5 - 0.02);
		const double support_x[2] = {x + box[0] + 0.02, x + box[3] - 0.02};
		const double support_z[2] = {z + box[2] + 0.02, z + box[5] - 0.02};
		if (!std::isfinite(floor_y_value) || floor_y_value < -limit ||
				floor_y_value > limit)
			return "support";
		const pos_t floor_y = static_cast<pos_t>(floor_y_value);
		for (double sx : support_x) {
			for (double sz : support_z) {
				const double node_x = std::floor(sx + 0.5);
				const double node_z = std::floor(sz + 0.5);
				if (!std::isfinite(node_x) || !std::isfinite(node_z) || node_x < -limit ||
						node_x > limit || node_z < -limit || node_z > limit)
					return "support";
				const v3pos_t node_pos(
						static_cast<pos_t>(node_x), floor_y, static_cast<pos_t>(node_z));
				const MapNode node = map.getNodeTry(node_pos);
				const bool loaded = node.getContent() != CONTENT_IGNORE &&
									env->isActiveBlock(nodeBlockPosition(node_pos));
				const ContentFeatures &features = ndef->get(node);
				if (!loaded || !features.walkable)
					return "support";
				if (env->getScriptIface()->fm_mob_IsProtected(node_pos, actor))
					return "protected";
				if (features.damage_per_second > 0.0f ||
						features.liquid_type != LIQUID_NONE)
					return "hazard";
				node_boxes.clear();
				node.getCollisionBoxes(
						ndef, &node_boxes, node.getNeighbors(node_pos, &map));
				const double local_x = sx - node_pos.X;
				const double local_z = sz - node_pos.Z;
				bool supported = false;
				for (const aabb3f &part : node_boxes) {
					const double top = node_pos.Y + part.MaxEdge.Y / BS;
					if (local_x >= part.MinEdge.X / BS &&
							local_x <= part.MaxEdge.X / BS &&
							local_z >= part.MinEdge.Z / BS &&
							local_z <= part.MaxEdge.Z / BS && top >= bottom_y - 0.08 &&
							top <= bottom_y + 0.02) {
						supported = true;
						break;
					}
				}
				if (!supported)
					return "support";
			}
		}
	}
	if (check_collision) {
		const double extent_x = std::max(std::abs(box[0]), std::abs(box[3]));
		const double extent_y = std::max(std::abs(box[1]), std::abs(box[4]));
		const double extent_z = std::max(std::abs(box[2]), std::abs(box[5]));
		const double radius_nodes = std::sqrt(extent_x * extent_x + extent_y * extent_y +
											  extent_z * extent_z) +
									2.0;
		if (!std::isfinite(radius_nodes) || radius_nodes > 512.0)
			return "invalid_collisionbox";
		thread_local std::vector<ServerActiveObjectPtr> objects;
		objects.clear();
		objects.reserve(256);
		env->getMobEnvironment().getObjectsInsideRadiusOpos(objects,
				v3opos_t(x * BS, y * BS, z * BS), static_cast<float>(radius_nodes * BS),
				[](const ServerActiveObjectPtr &object) { return !object->isGone(); });
		if (objects.size() > 256)
			return "crowded";
		for (const ServerActiveObjectPtr &object : objects) {
			if (!object)
				continue;
			const ObjectProperties *properties = object->accessObjectProperties();
			if (!properties || !properties->physical)
				continue;
			const aabb3f &other_box = properties->collisionbox;
			const float other_edges[] = {other_box.MinEdge.X, other_box.MinEdge.Y,
					other_box.MinEdge.Z, other_box.MaxEdge.X, other_box.MaxEdge.Y,
					other_box.MaxEdge.Z};
			bool valid_box = true;
			for (float edge : other_edges)
				valid_box = valid_box && std::isfinite(edge);
			if (!valid_box)
				continue;
			const v3opos_t other_pos = object->getBasePosition();
			const double ox = other_pos.X / BS;
			const double oy = other_pos.Y / BS;
			const double oz = other_pos.Z / BS;
			if (x + box[0] < ox + other_edges[3] && x + box[3] > ox + other_edges[0] &&
					y + box[1] < oy + other_edges[4] &&
					y + box[4] > oy + other_edges[1] &&
					z + box[2] < oz + other_edges[5] && z + box[5] > oz + other_edges[2])
				return "occupied";
		}
	}
	return nullptr;
}

int ModApiFmMob::l_native_mob_command_spawn_column(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_newtable(L);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 3;
	}
	const lua_Integer x_value = luaL_checkinteger(L, 1);
	const lua_Integer y_value = luaL_checkinteger(L, 2);
	const lua_Integer z_value = luaL_checkinteger(L, 3);
	const bool swims = lua_toboolean(L, 4);
	luaL_checktype(L, 5, LUA_TTABLE);
	std::array<double, 6> box{};
	for (int i = 0; i < 6; ++i) {
		lua_rawgeti(L, 5, i + 1);
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushboolean(L, false);
			lua_pushboolean(L, false);
			return 3;
		}
		box[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(box[i])) {
			lua_newtable(L);
			lua_pushboolean(L, false);
			lua_pushboolean(L, false);
			return 3;
		}
	}
	const pos_t limit = fm_mob_limits::max_position_nodes;
	if (x_value < -limit || x_value > limit || z_value < -limit || z_value > limit ||
			y_value < -limit || y_value > limit || box[0] > box[3] || box[1] > box[4] ||
			box[2] > box[5]) {
		lua_newtable(L);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 3;
	}
	const pos_t x = static_cast<pos_t>(x_value);
	const pos_t z = static_cast<pos_t>(z_value);
	const pos_t base_y = static_cast<pos_t>(y_value);
	auto *ndef = env->getGameDef()->ndef();
	Map &map = env->getMap();
	static constexpr std::array<pos_t, 8> swim_offsets = {0, -1, 1, -2, 2, -3, 3, -4};
	static constexpr std::array<pos_t, 8> ground_offsets = {-1, 0, -2, 1, -3, 2, -4, 3};
	lua_newtable(L);
	const int results = lua_gettop(L);
	bool in_range = false;
	bool found_ground = false;
	int output = 0;
	thread_local std::vector<aabb3f> boxes;
	boxes.reserve(8);
	const auto loaded = [&](const v3pos_t &p) {
		return env->isActiveBlock(nodeBlockPosition(p));
	};
	const auto safe_node = [&](const MapNode &node) {
		if (node.getContent() == CONTENT_IGNORE || node.getContent() == CONTENT_UNKNOWN)
			return false;
		const ContentFeatures &features = ndef->get(node);
		return features.damage_per_second <= 0.0f && features.liquid_type == LIQUID_NONE;
	};
	const auto push_position = [&](double py) {
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, x);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, py);
		lua_setfield(L, -2, "y");
		lua_pushinteger(L, z);
		lua_setfield(L, -2, "z");
		lua_rawseti(L, results, ++output);
	};
	if (swims) {
		for (pos_t offset : swim_offsets) {
			const std::int64_t py64 = static_cast<std::int64_t>(base_y) + offset;
			if (py64 < -limit || py64 > limit)
				continue;
			in_range = true;
			const pos_t py = static_cast<pos_t>(py64);
			const v3pos_t water_pos(x, py, z);
			const MapNode water = map.getNodeTry(water_pos);
			if (water.getContent() == CONTENT_IGNORE || !loaded(water_pos))
				continue;
			const ContentFeatures &water_features = ndef->get(water);
			if (water_features.damage_per_second > 0.0f ||
					water_features.getGroup("water") <= 0 ||
					water_features.getGroup("lava") > 0)
				continue;
			const double position[3] = {static_cast<double>(x), static_cast<double>(py),
					static_cast<double>(z)};
			std::array<pos_t, 3> low{}, high{};
			bool valid = true;
			std::uint64_t volume = 1;
			for (int axis = 0; axis < 3; ++axis) {
				const double lo = std::floor(position[axis] + box[axis] + 0.500001);
				const double hi = std::floor(position[axis] + box[axis + 3] + 0.499999);
				if (!std::isfinite(lo) || !std::isfinite(hi) || lo < -limit ||
						hi > limit || lo > hi) {
					valid = false;
					break;
				}
				low[axis] = static_cast<pos_t>(lo);
				high[axis] = static_cast<pos_t>(hi);
				const std::uint64_t extent = high[axis] - low[axis] + 1;
				if (extent > 128 / volume) {
					valid = false;
					break;
				}
				volume *= extent;
			}
			if (!valid)
				continue;
			for (pos_t vx = low[0]; valid && vx <= high[0]; ++vx)
				for (pos_t vy = low[1]; valid && vy <= high[1]; ++vy)
					for (pos_t vz = low[2]; valid && vz <= high[2]; ++vz) {
						const v3pos_t p(vx, vy, vz);
						const MapNode node = map.getNodeTry(p);
						if (node.getContent() == CONTENT_IGNORE || !loaded(p)) {
							valid = false;
							break;
						}
						const ContentFeatures &features = ndef->get(node);
						if (features.walkable || features.damage_per_second > 0.0f ||
								features.liquid_type == LIQUID_NONE ||
								features.getGroup("water") <= 0 ||
								features.getGroup("lava") > 0) {
							valid = false;
							break;
						}
					}
			if (valid) {
				found_ground = true;
				push_position(py);
			}
		}
	} else {
		for (pos_t offset : ground_offsets) {
			const std::int64_t gy64 = static_cast<std::int64_t>(base_y) + offset;
			if (gy64 < -limit || gy64 >= limit)
				continue;
			in_range = true;
			const pos_t gy = static_cast<pos_t>(gy64);
			const v3pos_t ground_pos(x, gy, z);
			const MapNode ground = map.getNodeTry(ground_pos);
			const v3pos_t feet_pos(x, gy + 1, z);
			const MapNode feet = map.getNodeTry(feet_pos);
			if (!loaded(ground_pos) || !loaded(feet_pos) || !safe_node(feet) ||
					ground.getContent() == CONTENT_IGNORE ||
					ground.getContent() == CONTENT_UNKNOWN)
				continue;
			const ContentFeatures &ground_features = ndef->get(ground);
			if (!ground_features.walkable || ground_features.damage_per_second > 0.0f ||
					ground_features.liquid_type != LIQUID_NONE)
				continue;
			boxes.clear();
			ground.getCollisionBoxes(ndef, &boxes, ground.getNeighbors(ground_pos, &map));
			std::optional<double> top;
			for (const aabb3f &part : boxes) {
				if (part.MinEdge.X <= 0 && part.MinEdge.Z <= 0 && part.MaxEdge.X >= 0 &&
						part.MaxEdge.Z >= 0)
					top = std::max(top.value_or(-std::numeric_limits<double>::infinity()),
							static_cast<double>(part.MaxEdge.Y));
			}
			if (!top)
				continue;
			found_ground = true;
			const double spawn_y = gy + *top - box[1];
			const double ceiling_value = std::floor(spawn_y + box[4] + 0.499999);
			if (!std::isfinite(ceiling_value) || ceiling_value > limit ||
					ceiling_value - gy > 16)
				continue;
			bool clear = true;
			for (pos_t ny = gy + 1; ny <= static_cast<pos_t>(ceiling_value) && clear;
					++ny) {
				const v3pos_t p(x, ny, z);
				const MapNode node = map.getNodeTry(p);
				if (!loaded(p) || !safe_node(node)) {
					clear = false;
					break;
				}
				const ContentFeatures &features = ndef->get(node);
				if (!features.walkable)
					continue;
				boxes.clear();
				node.getCollisionBoxes(ndef, &boxes, node.getNeighbors(p, &map));
				for (const aabb3f &part : boxes) {
					if (box[0] < part.MaxEdge.X && box[3] > part.MinEdge.X &&
							spawn_y + box[1] < ny + part.MaxEdge.Y &&
							spawn_y + box[4] > ny + part.MinEdge.Y &&
							box[2] < part.MaxEdge.Z && box[5] > part.MinEdge.Z) {
						clear = false;
						break;
					}
				}
			}
			if (clear)
				push_position(spawn_y);
		}
	}
	lua_pushboolean(L, in_range);
	lua_pushboolean(L, found_ground);
	return 3;
}

// Reproduce the bounded lava-sphere and ordered bank-candidate scan used by
// natural spawning, returning nil when any required terrain is unavailable.
int ModApiFmMob::l_native_mob_spawn_lava_edge(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3pos_t center = check_v3pos(L, 1);
	const lua_Integer radius = luaL_checkinteger(L, 2);
	const pos_t limit = fm_mob_limits::max_position_nodes;
	if (radius < 1 || radius > 6 || center.X - radius < -limit ||
			center.X + radius > limit || center.Y - radius < -limit ||
			center.Y + radius > limit || center.Z - radius < -limit ||
			center.Z + radius > limit) {
		lua_pushnil(L);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	constexpr int offsets[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
	std::vector<v3pos_t> path_targets;
	path_targets.reserve(4);
	for (pos_t dx = -radius; dx <= radius; ++dx) {
		for (pos_t dy = -radius; dy <= radius; ++dy) {
			for (pos_t dz = -radius; dz <= radius; ++dz) {
				if (dx * dx + dy * dy + dz * dz > radius * radius)
					continue;
				const v3pos_t lava_position(center.X + dx, center.Y + dy, center.Z + dz);
				if (!env->isActiveBlock(nodeBlockPosition(lava_position))) {
					lua_pushnil(L);
					return 1;
				}
				const MapNode lava_node = map.getNodeTry(lava_position);
				if (lava_node.getContent() == CONTENT_IGNORE) {
					lua_pushnil(L);
					return 1;
				}
				if (ndef->get(lava_node).getGroup("lava") <= 0)
					continue;
				for (const auto &offset : offsets) {
					const v3pos_t ground_position(center.X + dx + offset[0],
							center.Y + dy, center.Z + dz + offset[1]);
					const v3pos_t body_position(
							ground_position.X, ground_position.Y + 1, ground_position.Z);
					if (!env->isActiveBlock(nodeBlockPosition(ground_position)) ||
							!env->isActiveBlock(nodeBlockPosition(body_position))) {
						lua_pushnil(L);
						return 1;
					}
					const MapNode ground_node = map.getNodeTry(ground_position);
					const MapNode body_node = map.getNodeTry(body_position);
					if (ground_node.getContent() == CONTENT_IGNORE ||
							body_node.getContent() == CONTENT_IGNORE)
						continue;
					const ContentFeatures &ground = ndef->get(ground_node);
					const ContentFeatures &body = ndef->get(body_node);
					if (ground_node.getContent() == CONTENT_UNKNOWN ||
							body_node.getContent() == CONTENT_UNKNOWN ||
							ground.name.empty() || body.name.empty() ||
							!ground.walkable || ground.liquid_type != LIQUID_NONE ||
							ground.getGroup("lava") > 0 ||
							ground.damage_per_second > 0.0f || body.walkable ||
							body.liquid_type != LIQUID_NONE ||
							body.getGroup("lava") > 0 || path_targets.size() >= 4)
						continue;
					path_targets.emplace_back(
							ground_position.X, ground_position.Y + 1, ground_position.Z);
				}
			}
		}
	}
	if (path_targets.empty()) {
		lua_pushboolean(L, false);
		return 1;
	}
	const auto routes =
			fm_mob_find_ground_paths(map, ndef, center, path_targets, 1, 1, true);
	if (!routes) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushboolean(L, std::find(routes->begin(), routes->end(), true) != routes->end());
	return 1;
}

// Combine the spawn entrance surface scan and route decision so Lua does not
// cross the API boundary twice for one candidate.
int ModApiFmMob::l_native_mob_spawn_entrance(lua_State *L)
{
	auto pushUnavailable = [L]() {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		return 4;
	};
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || !lua_istable(L, 1))
		return pushUnavailable();
	const v3opos_t position = check_v3o(L, 1);
	const lua_Integer search_height = luaL_checkinteger(L, 2);
	const lua_Number column_base_y = luaL_checknumber(L, 3);
	const lua_Integer remaining_budget = luaL_checkinteger(L, 4);
	const lua_Number max_distance = luaL_checknumber(L, 5);
	std::optional<double> cached_surface_y;
	if (lua_isnumber(L, 6)) {
		const lua_Number cached = lua_tonumber(L, 6);
		if (std::isfinite(cached) && std::floor(cached) == cached)
			cached_surface_y = cached;
	}
	const double limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit ||
			std::abs(position.Y) > limit || std::abs(position.Z) > limit ||
			!std::isfinite(column_base_y) || std::floor(column_base_y) != column_base_y ||
			!std::isfinite(max_distance) || max_distance < 0.0 || search_height < 1 ||
			search_height > 512 || remaining_budget < 0 || remaining_budget > 4)
		return pushUnavailable();
	const v3pos_t node_position = oposToPos(position * BS, BS);
	if (node_position.X < -limit || node_position.X > limit || node_position.Z < -limit ||
			node_position.Z > limit || column_base_y - 8.0 < -limit ||
			column_base_y + search_height + 10.0 > limit)
		return pushUnavailable();
	const double first_y = node_position.Y - 1.0;
	const double last_y = column_base_y + search_height + 9.0;
	if (last_y - first_y > 2048.0)
		return pushUnavailable();
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const auto blockIsLoaded = [&](const v3pos_t &probe) {
		const v3bpos_t block = nodeBlockPosition(probe);
		return map.getBlockNoCreateNoEx(v3pos_t(block.X, block.Y, block.Z)) != nullptr;
	};
	std::optional<double> surface_y = cached_surface_y;
	if (!surface_y) {
		for (double sample_y = first_y; sample_y <= last_y; sample_y += 1.0) {
			const v3pos_t ground_pos =
					doubleToPos(v3d(node_position.X, sample_y, node_position.Z), 1.0);
			const v3pos_t above_pos = doubleToPos(
					v3d(node_position.X, sample_y + 1.0, node_position.Z), 1.0);
			const MapNode ground = map.getNodeTry(ground_pos);
			const MapNode above = map.getNodeTry(above_pos);
			if ((ground.getContent() == CONTENT_IGNORE && !blockIsLoaded(ground_pos)) ||
					(above.getContent() == CONTENT_IGNORE && !blockIsLoaded(above_pos)))
				return pushUnavailable();
			const bool ground_walkable =
					ground.getContent() != CONTENT_IGNORE && ndef->get(ground).walkable;
			const bool above_walkable =
					above.getContent() != CONTENT_IGNORE && ndef->get(above).walkable;
			if (ground_walkable && !above_walkable)
				surface_y = sample_y + 1.0;
		}
	}
	if (!surface_y) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		return 4;
	}
	const bool depth_valid = *surface_y - position.Y >= 0.0 &&
							 *surface_y - position.Y <= search_height &&
							 *surface_y - position.Y <= max_distance;
	if (!depth_valid) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushnumber(L, *surface_y);
		return 4;
	}
	if (remaining_budget == 0) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		lua_pushnumber(L, *surface_y);
		return 4;
	}
	const v3pos_t start = doubleToPos(v3d(position.X, position.Y, position.Z), 1.0);
	const v3pos_t target(start.X, static_cast<pos_t>(*surface_y), start.Z);
	const auto routes = fm_mob_find_ground_paths(
			map, ndef, start, std::vector<v3pos_t>{target}, 1, 1, false);
	if (!routes)
		return pushUnavailable();
	lua_pushboolean(L, !routes->empty() && routes->front());
	lua_pushboolean(L, true);
	lua_pushboolean(L, true);
	lua_pushnumber(L, *surface_y);
	return 4;
}

// Sample liquid occupancy and heat over a spawn candidate's collision box.
// Return nil when terrain or inputs are unavailable so Lua can use its reference path.
int ModApiFmMob::l_native_mob_spawn_liquid_sample(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checktype(L, 1, LUA_TTABLE);
	double position[3];
	const char *axes[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, 1, axes[i]);
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		position[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(position[i]) ||
				std::abs(position[i]) > fm_mob_limits::max_position_nodes) {
			lua_pushnil(L);
			return 1;
		}
	}
	double box[6] = {};
	if (!lua_isnil(L, 2)) {
		if (!lua_istable(L, 2)) {
			lua_pushnil(L);
			return 1;
		}
		for (int i = 0; i < 6; ++i) {
			lua_rawgeti(L, 2, i + 1);
			if (lua_type(L, -1) != LUA_TNUMBER) {
				lua_pop(L, 1);
				lua_pushnil(L);
				return 1;
			}
			box[i] = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(box[i])) {
				lua_pushnil(L);
				return 1;
			}
		}
	}
	if (box[0] > box[3] || box[1] > box[4] || box[2] > box[5]) {
		lua_pushnil(L);
		return 1;
	}
	const bool swims_in_lava = lua_toboolean(L, 3);
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const auto sample = sampleSpawnLiquid(map, ndef, position, box, swims_in_lava);
	if (!sample) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushinteger(L, static_cast<lua_Integer>(sample->first));
	lua_pushnumber(L, sample->second);
	return 2;
}

// Match spawn-rule biome names without returning an intermediate Lua name.
int ModApiFmMob::l_native_mob_spawn_biome_matches(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checktype(L, 1, LUA_TTABLE);
	const char *axes[] = {"x", "y", "z"};
	for (const char *axis : axes) {
		lua_getfield(L, 1, axis);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER &&
						   std::isfinite(lua_tonumber(L, -1)) &&
						   lua_tonumber(L, -1) >= std::numeric_limits<s16>::min() &&
						   lua_tonumber(L, -1) <= std::numeric_limits<s16>::max();
		lua_pop(L, 1);
		if (!valid) {
			lua_pushnil(L);
			return 1;
		}
	}
	const v3pos_t position = check_v3pos(L, 1);
	if (position.X < std::numeric_limits<s16>::min() ||
			position.X > std::numeric_limits<s16>::max() ||
			position.Y < std::numeric_limits<s16>::min() ||
			position.Y > std::numeric_limits<s16>::max() ||
			position.Z < std::numeric_limits<s16>::min() ||
			position.Z > std::numeric_limits<s16>::max()) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checktype(L, 2, LUA_TTABLE);
	Server *server = env->getServer();
	EmergeManager *emerge = server ? server->getEmergeManager() : nullptr;
	const BiomeGen *biomegen = emerge ? emerge->getBiomeGen() : nullptr;
	if (!biomegen) {
		lua_pushnil(L);
		return 1;
	}
	// BiomeGen's legacy API accepts s16 coordinates; the bounds above make this
	// conversion lossless and match get_biome_data's supported position range.
	const v3s16 biome_position(static_cast<s16>(position.X), static_cast<s16>(position.Y),
			static_cast<s16>(position.Z));
	const Biome *biome = biomegen->calcBiomeAtPoint(biome_position);
	if (!biome || biome->index == OBJDEF_INVALID_INDEX || biome->name.empty()) {
		lua_pushnil(L);
		return 1;
	}
	for (int index = 1; index <= 256; ++index) {
		lua_rawgeti(L, 2, static_cast<int>(index));
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		const bool matches =
				lua_type(L, -1) == LUA_TSTRING && biome->name == lua_tostring(L, -1);
		lua_pop(L, 1);
		if (matches) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	// Unusually large runtime-mutated rule tables use the original Lua path.
	lua_pushnil(L);
	return 1;
}

// Test the candidate collision box against nearby physical objects without
// constructing Lua ObjectRefs and property tables for every nearby object.
