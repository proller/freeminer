// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_validation_common.h"

int ModApiFmMob::l_native_mob_spawn_collision(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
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
	double box[6];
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
	if (box[0] > box[3] || box[1] > box[4] || box[2] > box[5]) {
		lua_pushnil(L);
		return 1;
	}
	const double extent_x = std::max(std::abs(box[0]), std::abs(box[3]));
	const double extent_y = std::max(std::abs(box[1]), std::abs(box[4]));
	const double extent_z = std::max(std::abs(box[2]), std::abs(box[5]));
	const double radius_nodes =
			std::sqrt(extent_x * extent_x + extent_y * extent_y + extent_z * extent_z) +
			2.0;
	if (!std::isfinite(radius_nodes) || radius_nodes > 512.0) {
		lua_pushnil(L);
		return 1;
	}
	const v3opos_t center(position[0] * BS, position[1] * BS, position[2] * BS);
	std::vector<ServerActiveObjectPtr> objects;
	env->getMobEnvironment().getObjectsInsideRadiusOpos(objects, center,
			static_cast<float>(radius_nodes * BS),
			[](const ServerActiveObjectPtr &object) { return !object->isGone(); });
	if (objects.size() > 256) {
		lua_pushliteral(L, "crowded");
		return 1;
	}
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
		for (float edge : other_edges) {
			if (!std::isfinite(edge)) {
				valid_box = false;
				break;
			}
		}
		if (!valid_box)
			continue;
		const v3opos_t object_world_position = object->getBasePosition();
		const double object_x = object_world_position.X / BS;
		const double object_y = object_world_position.Y / BS;
		const double object_z = object_world_position.Z / BS;
		if (position[0] + box[0] < object_x + other_edges[3] &&
				position[0] + box[3] > object_x + other_edges[0] &&
				position[1] + box[1] < object_y + other_edges[4] &&
				position[1] + box[4] > object_y + other_edges[1] &&
				position[2] + box[2] < object_z + other_edges[5] &&
				position[2] + box[5] > object_z + other_edges[2]) {
			lua_pushliteral(L, "occupied");
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_volume(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushliteral(L, "unloaded");
		return 1;
	}
	const v3opos_t position = checkOposPos(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	std::array<double, 6> box{};
	for (int i = 0; i < 6; ++i) {
		lua_rawgeti(L, 2, i + 1);
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			lua_pushliteral(L, "invalid_collisionbox");
			return 1;
		}
		box[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(box[i])) {
			lua_pushliteral(L, "invalid_collisionbox");
			return 1;
		}
	}
	const bool swims = readParam<bool>(L, 3);
	const bool swims_in_lava = readParam<bool>(L, 4);
	const lua_Number extra_headroom = luaL_checknumber(L, 5);
	const bool has_ground_position = !lua_isnoneornil(L, 6);
	const v3opos_t ground_position =
			has_ground_position ? checkOposPos(L, 6) : v3opos_t();
	const double limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit * BS ||
			std::abs(position.Y) > limit * BS || std::abs(position.Z) > limit * BS ||
			(has_ground_position && (!std::isfinite(ground_position.X) ||
											!std::isfinite(ground_position.Y) ||
											!std::isfinite(ground_position.Z) ||
											std::abs(ground_position.X) > limit * BS ||
											std::abs(ground_position.Y) > limit * BS ||
											std::abs(ground_position.Z) > limit * BS)) ||
			box[0] > box[3] || box[1] > box[4] || box[2] > box[5] ||
			!std::isfinite(extra_headroom) || extra_headroom < 0.0) {
		lua_pushliteral(L, "invalid_collisionbox");
		return 1;
	}
	const double coordinates[3] = {position.X / BS, position.Y / BS, position.Z / BS};
	std::array<pos_t, 3> low{}, high{};
	std::uint64_t volume = 1;
	for (int axis = 0; axis < 3; ++axis) {
		const double low_coordinate =
				std::floor(coordinates[axis] + box[axis] + 0.500001);
		const double high_coordinate =
				std::floor(coordinates[axis] + box[axis + 3] + 0.499999);
		if (!std::isfinite(low_coordinate) || !std::isfinite(high_coordinate) ||
				low_coordinate < -limit || high_coordinate > limit) {
			lua_pushliteral(L, "invalid_collisionbox");
			return 1;
		}
		low[axis] = static_cast<pos_t>(low_coordinate);
		high[axis] = static_cast<pos_t>(high_coordinate);
		if (low[axis] > high[axis])
			high[axis] = low[axis];
		const std::uint64_t extent =
				static_cast<std::uint64_t>(high[axis] - low[axis] + 1);
		if (extent > 128 / volume) {
			lua_pushliteral(L, "invalid_collisionbox");
			return 1;
		}
		volume *= extent;
	}
	auto push_failure = [&](const char *failure) {
		lua_pushstring(L, failure);
		return 1;
	};
	if (has_ground_position) {
		const v3pos_t ground_node(
				static_cast<pos_t>(std::floor(ground_position.X / BS + 0.5)),
				static_cast<pos_t>(std::floor(ground_position.Y / BS + 0.5)),
				static_cast<pos_t>(std::floor(ground_position.Z / BS + 0.5)));
		if (env->getScriptIface()->fm_mob_IsProtected(ground_node))
			return push_failure("protected");
	}
	// Walk the bounded occupied volume here so spawn validation does not
	// allocate one Lua position table per voxel.
	for (pos_t x = low[0]; x <= high[0]; ++x) {
		for (pos_t y = low[1]; y <= high[1]; ++y) {
			for (pos_t z = low[2]; z <= high[2]; ++z) {
				if (env->getScriptIface()->fm_mob_IsProtected(v3pos_t(x, y, z)))
					return push_failure("protected");
			}
		}
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	// Spawn checks are synchronous on the server thread, so this scratch buffer
	// can be reused across candidates without sharing live map data.
	thread_local std::vector<aabb3f> node_boxes;
	node_boxes.reserve(4);
	auto collision_boxes = [&](const MapNode &node, const v3pos_t &pos,
								   std::vector<aabb3f> &boxes) {
		boxes.clear();
		node.getCollisionBoxes(ndef, &boxes, node.getNeighbors(pos, &map));
	};
	for (pos_t x = low[0]; x <= high[0]; ++x) {
		for (pos_t y = low[1]; y <= high[1]; ++y) {
			for (pos_t z = low[2]; z <= high[2]; ++z) {
				const v3pos_t node_pos(x, y, z);
				const MapNode node = map.getNodeTry(node_pos);
				if (node.getContent() == CONTENT_IGNORE ||
						!env->isActiveBlock(nodeBlockPosition(node_pos)))
					return push_failure("unloaded");
				const ContentFeatures &features = ndef->get(node);
				const bool lava = features.getGroup("lava") > 0;
				if (features.damage_per_second > 0.0f && !(swims_in_lava && lava))
					return push_failure("hazard");
				if (swims) {
					if (features.liquid_type == LIQUID_NONE || (swims_in_lava && !lava) ||
							(!swims_in_lava && (features.getGroup("water") <= 0 || lava)))
						return push_failure(
								swims_in_lava ? "lava_habitat" : "water_habitat");
				} else if (features.liquid_type != LIQUID_NONE) {
					return push_failure("hazard");
				}
				if (!features.walkable)
					continue;
				collision_boxes(node, node_pos, node_boxes);
				for (const aabb3f &part : node_boxes) {
					if (coordinates[0] + box[0] < x + part.MaxEdge.X &&
							coordinates[0] + box[3] > x + part.MinEdge.X &&
							coordinates[1] + box[1] < y + part.MaxEdge.Y - 0.000001 &&
							coordinates[1] + box[4] > y + part.MinEdge.Y + 0.000001 &&
							coordinates[2] + box[2] < z + part.MaxEdge.Z &&
							coordinates[2] + box[5] > z + part.MinEdge.Z)
						return push_failure("clearance");
				}
			}
		}
	}
	if (extra_headroom > 0.0) {
		const double head_bottom = coordinates[1] + box[4];
		const double head_top = head_bottom + extra_headroom;
		const double first_y_value = std::floor(head_bottom + 0.500001);
		const double last_y_value = std::floor(head_top + 0.499999);
		if (!std::isfinite(first_y_value) || !std::isfinite(last_y_value) ||
				first_y_value < -limit || last_y_value > limit)
			return push_failure("headroom_bounds");
		const pos_t first_y = static_cast<pos_t>(first_y_value);
		const pos_t last_y = static_cast<pos_t>(last_y_value);
		for (pos_t x = low[0]; x <= high[0]; ++x) {
			for (pos_t y = first_y; y <= last_y; ++y) {
				for (pos_t z = low[2]; z <= high[2]; ++z) {
					const v3pos_t node_pos(x, y, z);
					const MapNode node = map.getNodeTry(node_pos);
					if (node.getContent() == CONTENT_IGNORE ||
							!env->isActiveBlock(nodeBlockPosition(node_pos)))
						return push_failure("headroom_unloaded");
					const ContentFeatures &features = ndef->get(node);
					if (features.damage_per_second > 0.0f ||
							features.liquid_type != LIQUID_NONE)
						return push_failure("headroom_hazard");
					if (!features.walkable)
						continue;
					collision_boxes(node, node_pos, node_boxes);
					for (const aabb3f &part : node_boxes) {
						if (coordinates[0] + box[0] < x + part.MaxEdge.X &&
								coordinates[0] + box[3] > x + part.MinEdge.X &&
								head_bottom < y + part.MaxEdge.Y - 0.000001 &&
								head_top > y + part.MinEdge.Y + 0.000001 &&
								coordinates[2] + box[2] < z + part.MaxEdge.Z &&
								coordinates[2] + box[5] > z + part.MinEdge.Z)
							return push_failure("headroom");
					}
				}
			}
		}
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_support(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3opos_t position = checkOposPos(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	std::array<double, 6> box{};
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
	const double limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) || std::abs(position.X) > limit * BS ||
			std::abs(position.Y) > limit * BS || std::abs(position.Z) > limit * BS ||
			box[0] > box[3] || box[1] > box[4] || box[2] > box[5]) {
		lua_pushnil(L);
		return 1;
	}
	const double coordinates[3] = {position.X / BS, position.Y / BS, position.Z / BS};
	const double bottom_y = coordinates[1] + box[1];
	const double floor_y_value = std::floor(bottom_y + 0.5 - 0.02);
	const bool compact_result = lua_toboolean(L, 3);
	const double support_x[2] = {
			coordinates[0] + box[0] + 0.02, coordinates[0] + box[3] - 0.02};
	const double support_z[2] = {
			coordinates[2] + box[2] + 0.02, coordinates[2] + box[5] - 0.02};
	if (!std::isfinite(floor_y_value) || floor_y_value < -limit ||
			floor_y_value > limit) {
		lua_pushnil(L);
		return 1;
	}
	const pos_t floor_y = static_cast<pos_t>(floor_y_value);
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	Map &map = env->getMap();
	thread_local std::vector<aabb3f> boxes;
	boxes.reserve(4);
	if (!compact_result)
		lua_createtable(L, 4, 0);
	int index = 1;
	for (double x : support_x) {
		for (double z : support_z) {
			const double node_x_value = std::floor(x + 0.5);
			const double node_z_value = std::floor(z + 0.5);
			if (!std::isfinite(node_x_value) || !std::isfinite(node_z_value) ||
					node_x_value < -limit || node_x_value > limit ||
					node_z_value < -limit || node_z_value > limit) {
				lua_pop(L, 1);
				lua_pushnil(L);
				return 1;
			}
			const v3pos_t node_pos(static_cast<pos_t>(node_x_value), floor_y,
					static_cast<pos_t>(node_z_value));
			const MapNode node = map.getNodeTry(node_pos);
			const bool loaded = node.getContent() != CONTENT_IGNORE &&
								env->isActiveBlock(nodeBlockPosition(node_pos));
			const ContentFeatures &features = ndef->get(node);
			bool supported = false;
			if (loaded && features.walkable) {
				boxes.clear();
				node.getCollisionBoxes(ndef, &boxes, node.getNeighbors(node_pos, &map));
				const double local_x = x - node_pos.X;
				const double local_z = z - node_pos.Z;
				for (const aabb3f &part : boxes) {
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
			}
			if (compact_result) {
				const char *failure = nullptr;
				if (!loaded || !features.walkable)
					failure = "support";
				else if (env->getScriptIface()->fm_mob_IsProtected(node_pos))
					failure = "protected";
				else if (features.damage_per_second > 0.0f ||
						 features.liquid_type != LIQUID_NONE)
					failure = "hazard";
				else if (!supported)
					failure = "support";
				if (failure) {
					lua_pushstring(L, failure);
					return 1;
				}
			}
			if (compact_result)
				continue;
			lua_createtable(L, 0, 5);
			lua_pushstring(L, "position");
			push_v3pos(L, node_pos);
			lua_rawset(L, -3);
			lua_pushboolean(L, loaded);
			lua_setfield(L, -2, "loaded");
			lua_pushboolean(L, features.walkable);
			lua_setfield(L, -2, "walkable");
			lua_pushboolean(L, features.damage_per_second > 0.0f ||
									   features.liquid_type != LIQUID_NONE);
			lua_setfield(L, -2, "hazard");
			lua_pushboolean(L, supported);
			lua_setfield(L, -2, "supported");
			lua_rawseti(L, -2, index++);
		}
	}
	if (compact_result) {
		lua_pushboolean(L, true);
		return 1;
	}
	return 1;
}

// Compose the spawn-only terrain, support, and object checks in one native
// entry. The component bindings remain available to existing integrations.
int ModApiFmMob::l_native_mob_spawn_validate_candidate(lua_State *L)
{
	const bool check_support = lua_toboolean(L, 7) != 0;
	const bool check_collision = lua_toboolean(L, 8) != 0;
	int result_top = lua_gettop(L);
	l_native_mob_spawn_volume(L);
	result_top = lua_gettop(L);
	if (lua_type(L, result_top) == LUA_TSTRING)
		return 1;
	lua_pop(L, 1);
	if (check_support) {
		lua_pushboolean(L, true);
		lua_replace(L, 3);
		l_native_mob_spawn_support(L);
		result_top = lua_gettop(L);
		if (lua_type(L, result_top) == LUA_TSTRING)
			return 1;
		if (!lua_isboolean(L, result_top) || !lua_toboolean(L, result_top)) {
			lua_pushliteral(L, "support");
			return 1;
		}
		lua_pop(L, 1);
	}
	if (check_collision) {
		l_native_mob_spawn_collision(L);
		result_top = lua_gettop(L);
		if (!lua_isboolean(L, result_top) || lua_toboolean(L, result_top)) {
			if (lua_type(L, result_top) != LUA_TSTRING) {
				lua_pushliteral(L, "occupied");
			}
			return 1;
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_standing_candidates(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3opos_t work = checkOposPos(L, 1);
	const lua_Integer requested_down = luaL_optinteger(L, 2, 1);
	const lua_Integer requested_radius = luaL_optinteger(L, 3, 1);
	const pos_t limit = fm_mob_limits::max_position_nodes;
	if (!std::isfinite(work.X) || !std::isfinite(work.Y) || !std::isfinite(work.Z) ||
			std::abs(work.X) > limit * BS || std::abs(work.Y) > limit * BS ||
			std::abs(work.Z) > limit * BS || requested_down < 1 || requested_down > 4 ||
			requested_radius < 1 || requested_radius > 4) {
		lua_pushnil(L);
		return 1;
	}
	const v3d work_nodes(work.X / BS, work.Y / BS, work.Z / BS);
	if (work_nodes.X < -limit + 1 || work_nodes.X > limit - 1 ||
			work_nodes.Y < -limit + 5 || work_nodes.Y > limit - 2 ||
			work_nodes.Z < -limit + 1 || work_nodes.Z > limit - 1) {
		lua_pushnil(L);
		return 1;
	}
	const auto rounded = [](double value) {
		return static_cast<pos_t>(std::floor(value + 0.5));
	};
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	lua_newtable(L);
	lua_Integer result_index = 1;
	static constexpr std::array<std::array<pos_t, 2>, 4> offsets{
			{{{1, 0}}, {{0, 1}}, {{-1, 0}}, {{0, -1}}}};
	const auto consider = [&](const v3d &feet_coordinate) {
		const v3d floor_coordinate(
				feet_coordinate.X, feet_coordinate.Y - 1.0, feet_coordinate.Z);
		const v3d head_coordinate(
				feet_coordinate.X, feet_coordinate.Y + 1.0, feet_coordinate.Z);
		const auto safe = [](const v3d &p) {
			return p.X >= -limit && p.X <= limit - 1 && p.Y >= -limit &&
				   p.Y <= limit - 1 && p.Z >= -limit && p.Z <= limit - 1;
		};
		if (!safe(feet_coordinate) || !safe(floor_coordinate) || !safe(head_coordinate))
			return;
		const v3pos_t feet_pos(rounded(feet_coordinate.X), rounded(feet_coordinate.Y),
				rounded(feet_coordinate.Z));
		const v3pos_t floor_pos(rounded(floor_coordinate.X), rounded(floor_coordinate.Y),
				rounded(floor_coordinate.Z));
		const v3pos_t head_pos(rounded(head_coordinate.X), rounded(head_coordinate.Y),
				rounded(head_coordinate.Z));
		const MapNode feet = map.getNodeTry(feet_pos);
		const MapNode floor = map.getNodeTry(floor_pos);
		const MapNode head = map.getNodeTry(head_pos);
		if (feet.getContent() == CONTENT_IGNORE || floor.getContent() == CONTENT_IGNORE ||
				head.getContent() == CONTENT_IGNORE)
			return;
		const ContentFeatures &feet_features = ndef->get(feet);
		const ContentFeatures &floor_features = ndef->get(floor);
		const ContentFeatures &head_features = ndef->get(head);
		const bool shallow_water = feet_features.liquid_type != LIQUID_NONE &&
								   fm_mob_sao_detail::mobIsShallowGroundWater(
										   map, feet_pos, feet, feet_features);
		if (feet_features.walkable || head_features.walkable ||
				!floor_features.walkable || floor_features.damage_per_second > 0.0f ||
				feet_features.damage_per_second > 0.0f ||
				head_features.damage_per_second > 0.0f ||
				(feet_features.liquid_type != LIQUID_NONE && !shallow_water) ||
				head_features.liquid_type != LIQUID_NONE)
			return;
		// Protection and the mod-provided accept_feet callback remain in Lua.
		lua_createtable(L, 0, 2);
		lua_pushstring(L, "position");
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, feet_coordinate.X);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, feet_coordinate.Y);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, feet_coordinate.Z);
		lua_setfield(L, -2, "z");
		lua_settable(L, -3);
		lua_pushstring(L, "feet");
		pushnode(L, feet);
		lua_settable(L, -3);
		lua_rawseti(L, -2, result_index++);
	};
	for (lua_Integer radius = 1; radius <= requested_radius; ++radius) {
		if (radius == 1) {
			for (lua_Integer y_offset = -requested_down; y_offset <= 1; ++y_offset) {
				for (const auto &offset : offsets) {
					consider(v3d(work_nodes.X + offset[0], work_nodes.Y + y_offset,
							work_nodes.Z + offset[1]));
				}
			}
			continue;
		}
		for (pos_t dx = -static_cast<pos_t>(radius); dx <= static_cast<pos_t>(radius);
				++dx) {
			for (pos_t dz = -static_cast<pos_t>(radius); dz <= static_cast<pos_t>(radius);
					++dz) {
				if (std::max(std::abs(dx), std::abs(dz)) != radius)
					continue;
				for (lua_Integer y_offset = -requested_down; y_offset <= 1; ++y_offset) {
					consider(v3d(work_nodes.X + dx, work_nodes.Y + y_offset,
							work_nodes.Z + dz));
				}
			}
		}
	}
	return 1;
}

int ModApiFmMob::l_find_native_nodes_in_area(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_newtable(L);
		return 1;
	}
	v3pos_t minp = read_v3pos(L, 1);
	v3pos_t maxp = read_v3pos(L, 2);
	for (int axis = 0; axis < 3; ++axis) {
		if (minp[axis] > maxp[axis])
			std::swap(minp[axis], maxp[axis]);
		if (maxp[axis] - minp[axis] > 32 ||
				std::abs(static_cast<std::int64_t>(minp[axis])) >
						fm_mob_limits::max_position_nodes ||
				std::abs(static_cast<std::int64_t>(maxp[axis])) >
						fm_mob_limits::max_position_nodes)
			throw LuaError(
					"find_native_nodes_in_area: bounds exceed the 32-node query limit");
	}
	const std::uint64_t volume = static_cast<std::uint64_t>(maxp.X - minp.X + 1) *
								 static_cast<std::uint64_t>(maxp.Y - minp.Y + 1) *
								 static_cast<std::uint64_t>(maxp.Z - minp.Z + 1);
	if (volume > 8192)
		throw LuaError("find_native_nodes_in_area: area exceeds the 8192-node limit");
	luaL_checktype(L, 3, LUA_TTABLE);
	const std::size_t name_count = lua_objlen(L, 3);
	if (name_count > 64)
		throw LuaError("find_native_nodes_in_area: at most 64 selectors are allowed");
	std::vector<content_t> filter;
	const NodeDefManager *ndef = getGameDef(L)->ndef();
	for (std::size_t index = 1; index <= name_count; ++index) {
		lua_rawgeti(L, 3, index);
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError("find_native_nodes_in_area: selectors must be strings");
		ndef->getIds(lua_tostring(L, -1), filter);
		lua_pop(L, 1);
	}
	std::sort(filter.begin(), filter.end());
	filter.erase(std::unique(filter.begin(), filter.end()), filter.end());
	lua_createtable(L, static_cast<int>(std::min<std::uint64_t>(volume, 256)), 0);
	if (filter.empty())
		return 1;
	std::unordered_set<content_t> selected(filter.begin(), filter.end());
	std::size_t result_index = 0;
	Map &map = env->getMap();
	for (pos_t y = minp.Y; y <= maxp.Y; ++y) {
		for (pos_t z = minp.Z; z <= maxp.Z; ++z) {
			for (pos_t x = minp.X; x <= maxp.X; ++x) {
				const v3pos_t pos(x, y, z);
				const MapNode node = map.getNodeTry(pos);
				if (node.getContent() == CONTENT_IGNORE ||
						!selected.contains(node.getContent()))
					continue;
				push_v3pos(L, pos);
				lua_rawseti(L, -2, ++result_index);
			}
		}
	}
	return 1;
}

int ModApiFmMob::l_native_mob_node_snapshots(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_newtable(L);
		return 1;
	}
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 1);
	if (count > 128)
		throw LuaError("native_mob_node_snapshots: at most 128 positions are allowed");
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	Map &map = env->getMap();
	lua_createtable(L, static_cast<int>(count), 0);
	const int results = lua_gettop(L);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1))
			throw LuaError("native_mob_node_snapshots: positions must be tables");
		const v3pos_t pos = read_v3pos(L, -1);
		lua_pop(L, 1);
		const MapNode node = map.getNodeTry(pos);
		if (node.getContent() == CONTENT_IGNORE) {
			// Preserve dense numeric indices so Lua's length check remains valid.
			lua_pushboolean(L, false);
		} else {
			const ContentFeatures &features = ndef->get(node);
			lua_createtable(L, 0, 2);
			lua_pushlstring(L, features.name.data(), features.name.size());
			lua_setfield(L, -2, "name");
			lua_pushinteger(L, node.getParam2());
			lua_setfield(L, -2, "param2");
		}
		lua_rawseti(L, results, static_cast<int>(i));
	}
	return 1;
}
