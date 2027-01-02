// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_select_materials(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 1);
	if (count == 0 || count > 64) {
		lua_pushnil(L);
		lua_pushliteral(L, "1 to 64 material steps are required");
		return 2;
	}
	std::vector<MaterialStep> steps;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<lua_Integer>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "invalid material step");
			return 2;
		}
		MaterialStep step;
		lua_getfield(L, -1, "role");
		if (lua_type(L, -1) == LUA_TSTRING)
			step.role = lua_tostring(L, -1);
		lua_pop(L, 1);
		if (!read_string(L, -1, "preferred_item", &step.preferred_item) ||
				step.role.size() > 64 || step.preferred_item.size() > 128) {
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "invalid material role or preferred item");
			return 2;
		}
		steps.push_back(std::move(step));
		lua_pop(L, 1);
	}

	std::map<std::string, std::vector<std::string>> options;
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1) ||
				lua_objlen(L, -1) > 64) {
			lua_pop(L, 2);
			lua_pushnil(L);
			lua_pushliteral(L, "invalid material option list");
			return 2;
		}
		const std::string role = lua_tostring(L, -2);
		std::vector<std::string> items;
		for (std::size_t i = 1, size = lua_objlen(L, -1); i <= size; ++i) {
			lua_rawgeti(L, -1, static_cast<lua_Integer>(i));
			if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) > 128) {
				lua_pop(L, 3);
				lua_pushnil(L);
				lua_pushliteral(L, "invalid material option");
				return 2;
			}
			items.emplace_back(lua_tostring(L, -1));
			lua_pop(L, 1);
		}
		options.emplace(role, std::move(items));
		lua_pop(L, 1);
	}
	std::map<std::string, std::uint32_t> stock;
	lua_pushnil(L);
	while (lua_next(L, 3) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_objlen(L, -2) <= 128 &&
				lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) >= 0 &&
				lua_tonumber(L, -1) <= 1000000 &&
				std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1))
			stock.emplace(lua_tostring(L, -2),
					static_cast<std::uint32_t>(lua_tointeger(L, -1)));
		lua_pop(L, 1);
	}
	push_material_plan(L, fm_village_planning::select_materials(steps, options, stock));
	lua_pushnil(L);
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_validate_goal_dependencies(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const auto valid_key = [](const std::string &key, std::size_t limit) {
		if (key.empty() || key.size() > limit)
			return false;
		for (unsigned char ch : key) {
			if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
						(ch >= '0' && ch <= '9') || ch == '_' || ch == ':' || ch == '/' ||
						ch == '-' || ch == '.'))
				return false;
		}
		return true;
	};
	const std::size_t count = lua_objlen(L, 1);
	if (count > 256)
		return invalid_goal_plan(L, "goal plan exceeds 256 steps");
	std::size_t entries = 0;
	lua_pushnil(L);
	while (lua_next(L, 1) != 0) {
		const double index = lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : -1.0;
		if (!std::isfinite(index) || index < 1 || index > 256 ||
				std::floor(index) != index) {
			lua_pop(L, 2);
			return invalid_goal_plan(L, "goal steps must be a dense array");
		}
		++entries;
		lua_pop(L, 1);
	}
	if (entries != count)
		return invalid_goal_plan(L, "goal steps must be a dense array");
	std::vector<fm_village_core::GoalStepDependency> steps;
	steps.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<lua_Integer>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return invalid_goal_plan(L, "goal step must be a table");
		}
		const int step_table = lua_gettop(L);
		fm_village_core::GoalStepDependency step;
		lua_getfield(L, step_table, "key");
		if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) > 96) {
			lua_pop(L, 2);
			return invalid_goal_plan(L, "invalid goal step key");
		}
		step.key.assign(lua_tostring(L, -1), lua_objlen(L, -1));
		lua_pop(L, 1);
		if (!valid_key(step.key, 96)) {
			lua_pop(L, 1);
			return invalid_goal_plan(L, "invalid goal step key");
		}
		lua_getfield(L, step_table, "action");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			return invalid_goal_plan(L, "invalid goal step action");
		}
		const int action = absolute_index(L, -1);
		std::string action_kind;
		if (!read_string(L, action, "kind", &action_kind) ||
				!valid_key(action_kind, 64)) {
			lua_pop(L, 2);
			return invalid_goal_plan(L, "invalid goal step action");
		}
		lua_getfield(L, action, "target");
		bool valid_target = lua_istable(L, -1);
		if (valid_target) {
			for (const char *axis : {"x", "y", "z"}) {
				lua_getfield(L, -1, axis);
				const bool valid_axis =
						lua_type(L, -1) == LUA_TNUMBER &&
						std::isfinite(lua_tonumber(L, -1)) &&
						std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1) &&
						std::abs(lua_tonumber(L, -1)) <= 300000.0;
				lua_pop(L, 1);
				if (!valid_axis) {
					valid_target = false;
					break;
				}
			}
		}
		lua_pop(L, 1);
		if (!valid_target) {
			lua_pop(L, 2);
			return invalid_goal_plan(L, "invalid goal step action target");
		}
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "serialize");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 3);
			return invalid_goal_plan(L, "goal action serializer is unavailable");
		}
		lua_pushvalue(L, action);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 2);
			return invalid_goal_plan(L, "invalid goal step action");
		}
		const bool serializable =
				lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) <= 32768;
		lua_pop(L, 1);
		if (!serializable) {
			lua_pop(L, 2);
			return invalid_goal_plan(L, "invalid goal step action");
		}
		lua_getfield(L, step_table, "revision");
		const bool valid_revision =
				lua_isnil(L, -1) ||
				(lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1)) &&
						std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1) &&
						lua_tonumber(L, -1) >= 1.0);
		lua_pop(L, 1);
		lua_getfield(L, step_table, "complete");
		const bool valid_complete = lua_isnil(L, -1) || lua_type(L, -1) == LUA_TBOOLEAN;
		const bool complete = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, step_table, "invalid");
		const bool valid_invalid = lua_isnil(L, -1) || lua_type(L, -1) == LUA_TBOOLEAN;
		lua_pop(L, 1);
		lua_getfield(L, step_table, "blocker");
		const bool valid_blocker = lua_isnil(L, -1) || (lua_type(L, -1) == LUA_TSTRING &&
															   lua_objlen(L, -1) <= 512);
		lua_pop(L, 1);
		if (!valid_revision || !valid_complete || !valid_invalid || !valid_blocker) {
			lua_pop(L, 2);
			return invalid_goal_plan(L, "invalid goal step metadata");
		}
		if (complete) {
			lua_getfield(L, step_table, "receipt");
			if (!lua_istable(L, -1)) {
				lua_pop(L, 3);
				return invalid_goal_plan(
						L, "completed goal step requires a verified receipt");
			}
			lua_getfield(L, -1, "verified");
			const bool verified =
					lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
			lua_pop(L, 2);
			if (!verified) {
				lua_pop(L, 2);
				return invalid_goal_plan(
						L, "completed goal step requires a verified receipt");
			}
		}
		lua_getfield(L, action, "depends_on");
		if (!lua_isnil(L, -1)) {
			if (!lua_istable(L, -1) || lua_objlen(L, -1) > 16) {
				lua_pop(L, 3);
				return invalid_goal_plan(L, "invalid goal step");
			}
			const int job_dependencies = absolute_index(L, -1);
			const std::size_t job_dependency_count = lua_objlen(L, job_dependencies);
			std::set<lua_Integer> unique_job_dependencies;
			std::size_t job_dependency_entries = 0;
			lua_pushnil(L);
			while (lua_next(L, job_dependencies) != 0) {
				const double index =
						lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : -1.0;
				if (!std::isfinite(index) || index < 1 || index > 16 ||
						std::floor(index) != index || lua_type(L, -1) != LUA_TNUMBER ||
						!std::isfinite(lua_tonumber(L, -1)) ||
						std::floor(lua_tonumber(L, -1)) != lua_tonumber(L, -1) ||
						lua_tonumber(L, -1) < 1.0 || lua_tonumber(L, -1) > 2147483647.0 ||
						!unique_job_dependencies.insert(lua_tointeger(L, -1)).second) {
					lua_pop(L, 2);
					lua_pop(L, 3);
					return invalid_goal_plan(L, "invalid goal job dependency");
				}
				++job_dependency_entries;
				lua_pop(L, 1);
			}
			if (job_dependency_entries != job_dependency_count) {
				lua_pop(L, 3);
				return invalid_goal_plan(L, "goal job dependencies must be dense");
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		lua_getfield(L, step_table, "depends_on");
		if (!lua_isnil(L, -1)) {
			if (!lua_istable(L, -1) || lua_objlen(L, -1) > 16) {
				lua_pop(L, 2);
				return invalid_goal_plan(L,
						"goal step prerequisites must be a dense array of at most 16 keys");
			}
			const int dependencies = lua_gettop(L);
			const std::size_t dependency_count = lua_objlen(L, dependencies);
			std::size_t dependency_entries = 0;
			lua_pushnil(L);
			while (lua_next(L, dependencies) != 0) {
				const double index =
						lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : -1.0;
				if (!std::isfinite(index) || index < 1 || index > 16 ||
						std::floor(index) != index) {
					lua_pop(L, 2);
					lua_pop(L, 2);
					return invalid_goal_plan(
							L, "goal step prerequisites must be a dense array");
				}
				++dependency_entries;
				lua_pop(L, 1);
			}
			if (dependency_entries != dependency_count) {
				lua_pop(L, 2);
				return invalid_goal_plan(
						L, "goal step prerequisites must be a dense array");
			}
			for (std::size_t j = 1; j <= dependency_count; ++j) {
				lua_rawgeti(L, dependencies, static_cast<lua_Integer>(j));
				const bool valid_dependency =
						lua_type(L, -1) == LUA_TSTRING &&
						valid_key(
								std::string(lua_tostring(L, -1), lua_objlen(L, -1)), 96);
				if (!valid_dependency) {
					lua_pop(L, 3);
					return invalid_goal_plan(L, "invalid goal prerequisite key");
				}
				step.prerequisites.emplace_back(lua_tostring(L, -1), lua_objlen(L, -1));
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 2);
		steps.push_back(std::move(step));
	}
	const auto error = fm_village_core::validate_goal_step_dependencies(steps);
	if (error)
		return invalid_goal_plan(L, error->c_str());
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_plan_pads(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env)
		return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const std::size_t origins_count = lua_objlen(L, 1);
	const std::size_t columns_count = lua_objlen(L, 2);
	if (origins_count == 0 || origins_count > 32 || columns_count == 0 ||
			columns_count > 64) {
		lua_pushnil(L);
		lua_pushliteral(L, "pad survey requires 1 to 32 origins and 1 to 64 columns");
		return 2;
	}
	const lua_Integer shift = luaL_optinteger(L, 3, 4);
	const lua_Integer fill = luaL_optinteger(L, 4, 3);
	const lua_Integer edits = luaL_optinteger(L, 5, 16);
	if (shift < 0 || shift > 8 || fill < 0 || fill > 4 || edits < 1 || edits > 32)
		return luaL_error(L, "invalid bounded grading limits");
	std::vector<v3pos_t> offsets;
	for (std::size_t i = 1; i <= columns_count; ++i) {
		lua_rawgeti(L, 2, static_cast<lua_Integer>(i));
		const v3pos_t offset = check_v3pos(L, -1);
		lua_pop(L, 1);
		if (offset.Y != 0)
			return luaL_error(L, "floor offsets must have y=0");
		offsets.push_back(offset);
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	lua_createtable(L, static_cast<int>(origins_count), 0);
	lua_Integer result_index = 1;
	for (std::size_t i = 1; i <= origins_count; ++i) {
		lua_rawgeti(L, 1, static_cast<lua_Integer>(i));
		const v3pos_t origin = check_v3pos(L, -1);
		lua_pop(L, 1);
		std::vector<PadColumn> columns;
		bool valid = true;
		for (const auto &offset : offsets) {
			PadColumn column{offset, 0, false, false, false, "", 0};
			bool location_unknown = false;
			for (pos_t y = origin.Y + 2; y >= origin.Y - 4; --y) {
				const v3pos_t pos(origin.X + offset.X, y, origin.Z + offset.Z);
				const MapNode node = map.getNodeTry(pos);
				if (node.getContent() == CONTENT_IGNORE) {
					location_unknown = true;
					break;
				}
				const ContentFeatures &definition = ndef->get(node);
				if (!natural_ground(definition))
					continue;
				const MapNode above = map.getNodeTry(pos + v3pos_t(0, 1, 0));
				if (above.getContent() == CONTENT_AIR && !liquid_near(map, ndef, pos)) {
					column.top = y;
					column.valid = true;
					column.safe_top = true;
					column.can_cut = true;
					column.node_name = ndef->get(node).name;
					column.param2 = node.getParam2();
					break;
				}
			}
			for (pos_t y = origin.Y - 4; y <= origin.Y + 2 && !location_unknown; ++y) {
				const v3pos_t pos(origin.X + offset.X, y, origin.Z + offset.Z);
				if (map.getNodeTry(pos).getContent() == CONTENT_IGNORE)
					location_unknown = true;
			}
			if (location_unknown || !column.valid) {
				valid = false;
				break;
			}
			columns.push_back(std::move(column));
		}
		if (!valid)
			continue;
		auto plan = fm_village_planning::select_pad(origin, columns,
				{static_cast<pos_t>(shift), static_cast<pos_t>(fill),
						static_cast<std::uint32_t>(edits)});
		if (!plan)
			continue;
		for (const auto &cut : plan->cuts)
			if (liquid_near(map, ndef, cut.pos))
				valid = false;
		for (const auto &pos : plan->fills)
			if (liquid_near(map, ndef, pos))
				valid = false;
		if (!valid)
			continue;
		push_pad_plan(L, *plan);
		lua_rawseti(L, -2, result_index++);
	}
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_near(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const double spacing = luaL_checknumber(L, 3);
	if (!std::isfinite(spacing) || spacing < 0.0) {
		lua_pushboolean(L, false);
		return 1;
	}
	auto read_axis = [L](int table, const char *field, double *value) {
		lua_getfield(L, table, field);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	double x = 0.0, z = 0.0;
	if (!read_axis(1, "x", &x) || !read_axis(1, "z", &z)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_istable(L, -1)) {
			double center_x = 0.0, center_z = 0.0;
			const int center = lua_gettop(L);
			if (read_axis(center, "x", &center_x) && read_axis(center, "z", &center_z)) {
				const double dx = center_x - x;
				const double dz = center_z - z;
				if (dx * dx + dz * dz < spacing * spacing) {
					lua_pop(L, 2);
					lua_pushboolean(L, true);
					return 1;
				}
			}
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_cell_id(lua_State *L)
{
	const lua_Integer x = luaL_checkinteger(L, 1);
	const lua_Integer z = luaL_checkinteger(L, 2);
	const auto part = [](double value) {
		return std::string(value < 0.0 ? "n" : "p") +
			   std::to_string(static_cast<std::int64_t>(std::abs(value)));
	};
	const std::string id = "auto_" + part(x) + "_" + part(z);
	lua_pushlstring(L, id.data(), id.size());
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_eligible(lua_State *L)
{
	const lua_Integer x = luaL_checkinteger(L, 1);
	const lua_Integer z = luaL_checkinteger(L, 2);
	const double chance = luaL_checknumber(L, 3);
	if (!std::isfinite(chance) || chance < 1.0 || std::floor(chance) != chance) {
		lua_pushboolean(L, false);
		return 1;
	}
	const double hash =
			static_cast<double>(x) * 73856093.0 + static_cast<double>(z) * 19349663.0;
	lua_pushboolean(L, std::fmod(hash, chance) == 0.0);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_spawn_cell(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const double cell_size = luaL_checknumber(L, 2);
	const double min_distance = luaL_checknumber(L, 3);
	const double max_distance = luaL_checknumber(L, 4);
	const double chance = luaL_checknumber(L, 5);
	if (!std::isfinite(cell_size) || cell_size <= 0.0 || !std::isfinite(min_distance) ||
			min_distance < 0.0 || !std::isfinite(max_distance) ||
			max_distance < min_distance || !std::isfinite(chance) || chance < 1.0 ||
			std::floor(chance) != chance) {
		lua_pushnil(L);
		return 1;
	}
	auto read_axis = [L](const char *name, double *value) {
		lua_getfield(L, 1, name);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	double player_x = 0.0, player_z = 0.0;
	if (!read_axis("x", &player_x) || !read_axis("z", &player_z) ||
			std::abs(player_x / cell_size) >= std::numeric_limits<lua_Integer>::max() ||
			std::abs(player_z / cell_size) >= std::numeric_limits<lua_Integer>::max()) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer cell_x = static_cast<lua_Integer>(std::floor(player_x / cell_size));
	const lua_Integer cell_z = static_cast<lua_Integer>(std::floor(player_z / cell_size));
	const double site_x = static_cast<double>(cell_x) * cell_size + cell_size / 2.0;
	const double site_z = static_cast<double>(cell_z) * cell_size + cell_size / 2.0;
	const double dx = player_x - site_x;
	const double dz = player_z - site_z;
	const double distance_squared = dx * dx + dz * dz;
	const double hash = static_cast<double>(cell_x) * 73856093.0 +
						static_cast<double>(cell_z) * 19349663.0;
	if (distance_squared < min_distance * min_distance ||
			distance_squared > max_distance * max_distance ||
			std::fmod(hash, chance) != 0.0) {
		lua_pushnil(L);
		return 1;
	}
	const auto part = [](lua_Integer value) {
		return std::string(value < 0 ? "n" : "p") +
			   std::to_string(static_cast<std::int64_t>(std::abs(value)));
	};
	const std::string id = "auto_" + part(cell_x) + "_" + part(cell_z);
	lua_createtable(L, 0, 5);
	lua_pushlstring(L, id.data(), id.size());
	lua_setfield(L, -2, "id");
	lua_pushinteger(L, cell_x);
	lua_setfield(L, -2, "x_cell");
	lua_pushinteger(L, cell_z);
	lua_setfield(L, -2, "z_cell");
	lua_pushnumber(L, site_x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, site_z);
	lua_setfield(L, -2, "z");
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_removable_flora(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::string node_name;
	if (!read_string(L, 1, "name", &node_name)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_nodes");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, node_name.c_str());
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int definition = lua_gettop(L);
	lua_getfield(L, definition, "buildable_to");
	const bool buildable = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, definition, "walkable");
	const bool walkable = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, definition, "damage_per_second");
	const double damage = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, definition, "liquidtype");
	const bool non_liquid = lua_isnoneornil(L, -1) ||
							(lua_type(L, -1) == LUA_TSTRING &&
									std::string_view(lua_tostring(L, -1)) == "none");
	lua_pop(L, 1);
	lua_getfield(L, definition, "groups");
	bool flora = false;
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "flora");
		flora = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0.0;
		lua_pop(L, 1);
	}
	lua_pop(L, 2);
	lua_pushboolean(L, buildable && !walkable && std::isfinite(damage) && damage <= 0.0 &&
							   non_liquid && flora);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_woodlot(lua_State *L)
{
	luaL_checkstack(L, 24, "native automatic woodlot stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	if (!lua_isboolean(L, 4) || (!lua_isnoneornil(L, 5) && !lua_isfunction(L, 5)) ||
			!lua_isfunction(L, 6) || !lua_isfunction(L, 7))
		return luaL_error(L, "invalid automatic woodlot search arguments");
	const bool incremental = lua_toboolean(L, 4) != 0;
	const int cursors = push_registry_table(L, "freeminer_village_auto_woodlot_cursors");
	const std::string key = village_scan_key(L, 1, 2, 3);
	double start_probe = 0.0;
	if (incremental) {
		lua_getfield(L, cursors, key.c_str());
		if (lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
				lua_tonumber(L, -1) >= 0.0)
			start_probe = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	lua_pushvalue(L, 6);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushinteger(L, 2);
	if (lua_pcall(L, 3, 1, 0) != 0)
		return lua_error(L);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int origin = absolute_index(L, -1);
	lua_pushcfunction(L, l_native_village_scan_woodlot);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushnumber(L, start_probe);
	lua_pushvalue(L, origin);
	lua_pushvalue(L, 6);
	lua_pushvalue(L, 7);
	if (lua_pcall(L, 7, 1, 0) != 0)
		return lua_error(L);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int scan = absolute_index(L, -1);
	lua_getfield(L, scan, "action");
	const char *action_text = lua_tostring(L, -1);
	const std::string action = action_text ? action_text : "";
	lua_pop(L, 1);
	if (action == "found") {
		lua_pushnil(L);
		lua_setfield(L, cursors, key.c_str());
		lua_getfield(L, scan, "woodlot");
		const int woodlot = absolute_index(L, -1);
		lua_getfield(L, woodlot, "base");
		const int base = absolute_index(L, -1);
		lua_getfield(L, woodlot, "length");
		const int length =
				lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : 1;
		lua_pop(L, 1);
		lua_getfield(L, woodlot, "tree");
		const int tree = absolute_index(L, -1);
		lua_getfield(L, woodlot, "sapling");
		const int sapling = absolute_index(L, -1);
		push_auto_woodlot_area(L, 2, base, length, tree, sapling, false);
		return 1;
	}
	if (action == "partial" && incremental) {
		lua_getfield(L, scan, "cursor");
		lua_setfield(L, cursors, key.c_str());
	} else {
		lua_pushnil(L);
		lua_setfield(L, cursors, key.c_str());
	}
	if (action == "complete" || start_probe >= 32768.0) {
		const char *preferred_text = lua_tostring(L, 3);
		std::string preferred_sapling;
		const std::array<std::pair<std::string_view, std::string_view>, 5> saplings = {{
				{"default:tree", "default:sapling"},
				{"default:jungletree", "default:junglesapling"},
				{"default:pine_tree", "default:pine_sapling"},
				{"default:acacia_tree", "default:acacia_sapling"},
				{"default:aspen_tree", "default:aspen_sapling"},
		}};
		for (const auto &[tree, sapling] : saplings) {
			if (preferred_text && std::string_view(preferred_text) == tree)
				preferred_sapling = sapling;
		}
		if (!preferred_sapling.empty()) {
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "registered_items");
			lua_remove(L, -2);
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, preferred_sapling.c_str());
				const bool registered = !lua_isnil(L, -1);
				lua_pop(L, 1);
				if (registered) {
					lua_pushlstring(
							L, preferred_sapling.data(), preferred_sapling.size());
					const int sapling = absolute_index(L, -1);
					lua_pushcfunction(L, l_native_village_find_starter_plant_site);
					lua_pushvalue(L, 1);
					lua_pushvalue(L, 2);
					lua_pushvalue(L, 3);
					lua_pushvalue(L, origin);
					lua_pushvalue(L, 5);
					lua_pushvalue(L, 6);
					lua_pushvalue(L, 7);
					if (lua_pcall(L, 7, 1, 0) != 0)
						return lua_error(L);
					if (lua_istable(L, -1)) {
						const int plant = absolute_index(L, -1);
						push_auto_woodlot_area(L, 2, plant, 4, 3, sapling, true);
						return 1;
					}
					lua_pop(L, 1);
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_quarry(lua_State *L)
{
	luaL_checkstack(L, 24, "native automatic quarry stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	if (!lua_isnoneornil(L, 3) && !lua_istable(L, 3))
		return luaL_error(L, "automatic quarry exclusions must be a table or nil");
	if (!lua_isnumber(L, 4) || !std::isfinite(lua_tonumber(L, 4)) ||
			!lua_isfunction(L, 5) || !lua_isfunction(L, 6) || !lua_isfunction(L, 7))
		return luaL_error(L, "invalid automatic quarry search arguments");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_nodes");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, -1, "default:stone");
	const bool stone_registered = !lua_isnil(L, -1);
	lua_pop(L, 2);
	if (!stone_registered) {
		lua_pushnil(L);
		return 1;
	}
	const int state = push_registry_table(L, "freeminer_village_auto_quarry_state");
	lua_getfield(L, state, "cursors");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, state, "cursors");
	}
	const int cursors = absolute_index(L, -1);
	lua_getfield(L, state, "retry_after");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, state, "retry_after");
	}
	const int retries = absolute_index(L, -1);
	const std::string key = village_scan_key(L, 1, 2, 0);
	lua_getfield(L, retries, key.c_str());
	const double retry_after = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	const double now = lua_tonumber(L, 4);
	if (retry_after > now) {
		lua_pushnil(L);
		return 1;
	}
	double cursor = 0.0;
	lua_getfield(L, cursors, key.c_str());
	if (lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
			lua_tonumber(L, -1) >= 0.0)
		cursor = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushinteger(L, 2);
	if (lua_pcall(L, 3, 1, 0) != 0)
		return lua_error(L);
	const int origin = absolute_index(L, -1);
	lua_pushcfunction(L, l_native_village_find_auto_quarry);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushnumber(L, cursor);
	lua_pushvalue(L, origin);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 6);
	lua_pushvalue(L, 7);
	if (lua_pcall(L, 8, 1, 0) != 0)
		return lua_error(L);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int scan = absolute_index(L, -1);
	lua_getfield(L, scan, "action");
	const char *action_text = lua_tostring(L, -1);
	const std::string action = action_text ? action_text : "";
	lua_pop(L, 1);
	if (action == "found") {
		lua_pushnil(L);
		lua_setfield(L, cursors, key.c_str());
		lua_pushnil(L);
		lua_setfield(L, retries, key.c_str());
		lua_getfield(L, scan, "area");
		return 1;
	}
	if (action == "partial") {
		lua_getfield(L, scan, "cursor");
		lua_setfield(L, cursors, key.c_str());
		lua_pushnil(L);
		return 1;
	}
	lua_pushnil(L);
	lua_setfield(L, cursors, key.c_str());
	lua_pushnumber(L, now + 30.0);
	lua_setfield(L, retries, key.c_str());
	lua_pushnil(L);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_place(lua_State *L)
{
	luaL_checkstack(L, 16, "native automatic village placement stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	for (int index = 3; index <= 5; ++index) {
		if (!lua_isnumber(L, index) || !std::isfinite(lua_tonumber(L, index)) ||
				std::floor(lua_tonumber(L, index)) != lua_tonumber(L, index) ||
				std::abs(lua_tonumber(L, index)) > 64.0)
			return luaL_error(L, "invalid automatic village placement offset");
	}
	luaL_checktype(L, 6, LUA_TSTRING);
	const double param2_value = luaL_optnumber(L, 7, 0.0);
	if (!std::isfinite(param2_value) || std::floor(param2_value) != param2_value ||
			param2_value < 0.0 || param2_value > 255.0)
		return luaL_error(L, "invalid automatic village node param2");
	const auto axis = [L](const char *name, pos_t *value) {
		lua_getfield(L, 1, name);
		const double number = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1e30;
		const bool valid = std::isfinite(number) && std::floor(number) == number &&
						   std::abs(number) < MAX_MAP_GENERATION_LIMIT - 64;
		if (valid)
			*value = static_cast<pos_t>(number);
		lua_pop(L, 1);
		return valid;
	};
	pos_t base_x = 0, base_y = 0, base_z = 0;
	if (!axis("x", &base_x) || !axis("y", &base_y) || !axis("z", &base_z)) {
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid placement origin");
		return 3;
	}
	const v3pos_t pos(base_x + static_cast<pos_t>(lua_tonumber(L, 3)),
			base_y + static_cast<pos_t>(lua_tonumber(L, 4)),
			base_z + static_cast<pos_t>(lua_tonumber(L, 5)));
	const std::string node_name = lua_tostring(L, 6);
	const pos_t param2 = static_cast<pos_t>(param2_value);
	auto fail = [&](const char *reason) {
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushfstring(L, "%s at (%d,%d,%d)", reason, pos.X, pos.Y, pos.Z);
		return 3;
	};
	auto call_position_predicate = [&](const char *function, const char *name,
										   bool missing_result) {
		const int base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, function);
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, base);
			return missing_result;
		}
		push_v3pos(L, pos);
		int arguments = 1;
		if (name) {
			lua_pushstring(L, name);
			++arguments;
		}
		if (lua_pcall(L, arguments, 1, 0) != 0) {
			lua_settop(L, base);
			return missing_result;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_settop(L, base);
		return result;
	};
	if (!call_position_predicate("native_mob_safe_node_position", nullptr, false) ||
			call_position_predicate("is_protected", lua_tostring(L, 2), true) ||
			call_position_predicate("is_protected", "", true))
		return fail("protected or out-of-range node");
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_node_or_nil");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("unloaded node");
	push_v3pos(L, pos);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return fail("unloaded node");
	if (!lua_istable(L, -1))
		return fail("unloaded node");
	const int node = absolute_index(L, -1);
	lua_getfield(L, node, "name");
	const char *existing_name_text = lua_tostring(L, -1);
	const std::string existing_name = existing_name_text ? existing_name_text : "";
	lua_pop(L, 1);
	if (existing_name == "ignore")
		return fail("unloaded node");
	int existing_param2 = 0;
	lua_getfield(L, node, "param2");
	if (lua_isnumber(L, -1))
		existing_param2 = static_cast<int>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	if (existing_name == node_name) {
		if (existing_param2 != param2)
			return fail("changed node");
		push_v3pos(L, pos);
		lua_pushboolean(L, false);
		return 2;
	}
	const char *original = lua_tonumber(L, 4) < 0.0 ? "default:dirt_with_grass" : "air";
	if (existing_name != original)
		return fail("changed node");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_objects_inside_radius");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("occupied node");
	push_v3pos(L, pos);
	lua_pushnumber(L, 1.0);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return fail("occupied node");
	const bool occupied = lua_istable(L, -1) && lua_objlen(L, -1) > 0;
	lua_pop(L, 1);
	if (occupied)
		return fail("occupied node");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "set_node");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("could not place node");
	push_v3pos(L, pos);
	lua_createtable(L, 0, 2);
	lua_pushlstring(L, node_name.data(), node_name.size());
	lua_setfield(L, -2, "name");
	lua_pushinteger(L, param2);
	lua_setfield(L, -2, "param2");
	if (lua_pcall(L, 2, 0, 0) != 0) {
		lua_settop(L, base);
		return fail("could not place node");
	}
	push_v3pos(L, pos);
	lua_pushboolean(L, true);
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_auto_clear_flora(lua_State *L)
{
	luaL_checkstack(L, 14, "native automatic village flora-clear stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const auto axis = [L](const char *name, pos_t *value) {
		lua_getfield(L, 1, name);
		const double number = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1e30;
		const bool valid = std::isfinite(number) && std::floor(number) == number &&
						   std::abs(number) < MAX_MAP_GENERATION_LIMIT - 16;
		if (valid)
			*value = static_cast<pos_t>(number);
		lua_pop(L, 1);
		return valid;
	};
	pos_t center_x = 0, center_y = 0, center_z = 0;
	if (!axis("x", &center_x) || !axis("y", &center_y) || !axis("z", &center_z)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village origin");
		return 2;
	}
	const std::string actor = lua_tostring(L, 2);
	auto fail = [&](const char *reason, const v3pos_t &pos) {
		lua_pushnil(L);
		lua_pushfstring(L, "%s at (%d,%d,%d)", reason, pos.X, pos.Y, pos.Z);
		return 2;
	};
	auto protected_at = [&](const v3pos_t &pos, const char *name) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "is_protected");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return true;
		}
		push_v3pos(L, pos);
		lua_pushstring(L, name);
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			return true;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	auto safe_at = [&](const v3pos_t &pos) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_mob_safe_node_position");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		push_v3pos(L, pos);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	for (pos_t dx = -4; dx <= 4; ++dx) {
		for (pos_t dz = -6; dz <= 4; ++dz) {
			for (pos_t dy = 0; dy <= 4; ++dy) {
				const v3pos_t pos(center_x + dx, center_y + dy, center_z + dz);
				lua_getglobal(L, "core");
				lua_getfield(L, -1, "get_node_or_nil");
				lua_remove(L, -2);
				if (!lua_isfunction(L, -1)) {
					lua_pop(L, 1);
					continue;
				}
				push_v3pos(L, pos);
				if (lua_pcall(L, 1, 1, 0) != 0) {
					lua_pop(L, 1);
					continue;
				}
				if (!lua_istable(L, -1)) {
					lua_pop(L, 1);
					continue;
				}
				const int node = absolute_index(L, -1);
				lua_pushcfunction(L, l_native_village_removable_flora);
				lua_pushvalue(L, node);
				if (lua_pcall(L, 1, 1, 0) != 0) {
					lua_pop(L, 2);
					continue;
				}
				const bool flora = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!flora) {
					lua_pop(L, 1);
					continue;
				}
				lua_pop(L, 1);
				if (!safe_at(pos) || protected_at(pos, actor.c_str()) ||
						protected_at(pos, ""))
					return fail("protected or out-of-range flora", pos);
				lua_getglobal(L, "core");
				lua_getfield(L, -1, "get_objects_inside_radius");
				lua_remove(L, -2);
				if (!lua_isfunction(L, -1))
					return fail("protected or occupied flora", pos);
				push_v3pos(L, pos);
				lua_pushnumber(L, 1.0);
				if (lua_pcall(L, 2, 1, 0) != 0)
					return fail("protected or occupied flora", pos);
				const bool occupied = lua_istable(L, -1) && lua_objlen(L, -1) > 0;
				lua_pop(L, 1);
				if (occupied)
					return fail("protected or occupied flora", pos);
				lua_getglobal(L, "core");
				lua_getfield(L, -1, "remove_node");
				lua_remove(L, -2);
				if (!lua_isfunction(L, -1))
					return fail("could not remove flora", pos);
				push_v3pos(L, pos);
				if (lua_pcall(L, 1, 0, 0) != 0)
					return fail("could not remove flora", pos);
			}
		}
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_bootstrap_anchor_safe(lua_State *L)
{
	luaL_checkstack(L, 12, "native automatic village anchor stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	if (!lua_isnoneornil(L, 3) && !lua_isfunction(L, 3))
		return luaL_error(L, "invalid stable-support predicate");
	const auto axis = [L](const char *name, pos_t *value) {
		lua_getfield(L, 1, name);
		const double number = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1e30;
		const bool valid = std::isfinite(number) && std::floor(number) == number &&
						   std::abs(number) < MAX_MAP_GENERATION_LIMIT - 2;
		if (valid)
			*value = static_cast<pos_t>(number);
		lua_pop(L, 1);
		return valid;
	};
	pos_t x = 0, y = 0, z = 0;
	if (!axis("x", &x) || !axis("y", &y) || !axis("z", &z)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t pos(x, y, z);
	const v3pos_t floor_pos(x, y - 1, z);
	auto call_predicate = [&](const char *name, const v3pos_t &at, bool missing) {
		const int base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, name);
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, base);
			return missing;
		}
		push_v3pos(L, at);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_settop(L, base);
			return missing;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_settop(L, base);
		return result;
	};
	if (!call_predicate("native_mob_safe_node_position", pos, false) ||
			!call_predicate("native_mob_safe_node_position", floor_pos, false)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const char *actors[] = {"", lua_tostring(L, 2)};
	for (const char *actor : actors) {
		for (const v3pos_t &at : {pos, floor_pos}) {
			const int base = lua_gettop(L);
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "is_protected");
			lua_remove(L, -2);
			if (!lua_isfunction(L, -1)) {
				lua_settop(L, base);
				lua_pushboolean(L, false);
				return 1;
			}
			push_v3pos(L, at);
			lua_pushstring(L, actor);
			if (lua_pcall(L, 2, 1, 0) != 0) {
				lua_settop(L, base);
				lua_pushboolean(L, false);
				return 1;
			}
			const bool protected_node = lua_toboolean(L, -1) != 0;
			lua_settop(L, base);
			if (protected_node) {
				lua_pushboolean(L, false);
				return 1;
			}
		}
	}
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_node_or_nil");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	push_v3pos(L, floor_pos);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const int node = absolute_index(L, -1);
	std::string node_name;
	if (!read_string(L, node, "name", &node_name) || node_name == "ignore") {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const int stable_predicate = lua_isfunction(L, 3) ? absolute_index(L, 3) : 0;
	if (stable_predicate) {
		lua_pushvalue(L, stable_predicate);
		lua_pushvalue(L, node);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_nodes");
		lua_remove(L, -2);
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_getfield(L, -1, node_name.c_str());
		lua_remove(L, -2);
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		push_v3pos(L, floor_pos);
		if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_settop(L, base);
	} else {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_nodes");
		lua_remove(L, -2);
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_getfield(L, -1, node_name.c_str());
		lua_remove(L, -2);
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_getfield(L, -1, "walkable");
		const bool walkable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, -1, "damage_per_second");
		const double damage = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_getfield(L, -1, "liquidtype");
		const bool liquid = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) != "none";
		lua_pop(L, 1);
		lua_settop(L, base);
		if (!walkable || !std::isfinite(damage) || damage > 0.0 || liquid) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	if (!call_predicate("native_mob_safe_node_position", pos, false)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_node_or_nil");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	push_v3pos(L, pos);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "name");
	const char *above_name = lua_tostring(L, -1);
	const bool loaded = above_name && std::string_view(above_name) != "ignore";
	lua_pop(L, 2);
	lua_pushboolean(L, loaded);
	return 1;
}
