// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_auto_site_clear(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const auto read_axis = [L](const char *name, pos_t &value) {
		lua_getfield(L, 1, name);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
						   std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1) &&
						   lua_tonumber(L, -1) >= -32767 && lua_tonumber(L, -1) <= 32766;
		if (valid)
			value = static_cast<pos_t>(lua_tonumber(L, -1));
		lua_pop(L, 1);
		return valid;
	};
	pos_t center_x = 0;
	pos_t center_y = 0;
	pos_t center_z = 0;
	if (!read_axis("x", center_x) || !read_axis("y", center_y) ||
			!read_axis("z", center_z)) {
		lua_pushboolean(L, false);
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const std::string actor = lua_tostring(L, 2);
	const int base = lua_gettop(L);
	auto protected_at = [&](const v3pos_t &pos, const char *name) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "is_protected");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, base);
			return true;
		}
		push_v3pos(L, pos);
		lua_pushstring(L, name);
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_settop(L, base);
			return true;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_settop(L, base);
		return result;
	};
	for (pos_t dx = -4; dx <= 4; ++dx) {
		for (pos_t dz = -6; dz <= 4; ++dz) {
			const int x = static_cast<int>(center_x) + dx;
			const int z = static_cast<int>(center_z) + dz;
			const int below_y = static_cast<int>(center_y) - 2;
			if (x < -32767 || x > 32766 || z < -32767 || z > 32766 || below_y < -32767 ||
					below_y > 32766) {
				lua_pushboolean(L, false);
				return 1;
			}
			const v3pos_t below(static_cast<pos_t>(x), static_cast<pos_t>(below_y),
					static_cast<pos_t>(z));
			const MapNode base_node = map.getNodeTry(below);
			if (base_node.getContent() == CONTENT_IGNORE) {
				lua_pushboolean(L, false);
				return 1;
			}
			const ContentFeatures &base_def = ndef->get(base_node);
			if (!base_def.walkable || base_def.damage_per_second > 0 ||
					protected_at(below, "")) {
				lua_pushboolean(L, false);
				return 1;
			}
			for (pos_t dy = -1; dy <= 4; ++dy) {
				const int y = static_cast<int>(center_y) + dy;
				if (y < -32767 || y > 32766) {
					lua_pushboolean(L, false);
					return 1;
				}
				const v3pos_t pos(static_cast<pos_t>(x), static_cast<pos_t>(y),
						static_cast<pos_t>(z));
				if (protected_at(pos, "") || protected_at(pos, actor.c_str())) {
					lua_pushboolean(L, false);
					return 1;
				}
				const MapNode node = map.getNodeTry(pos);
				if (node.getContent() == CONTENT_IGNORE) {
					lua_pushboolean(L, false);
					return 1;
				}
				const ContentFeatures &definition = ndef->get(node);
				const std::string_view name = definition.name;
				if (dy == -1) {
					if (name != "default:dirt_with_grass") {
						lua_pushboolean(L, false);
						return 1;
					}
					continue;
				}
				if (dy >= 0) {
					const bool air = name == "air";
					const bool removable_flora =
							definition.buildable_to && !definition.walkable &&
							definition.damage_per_second <= 0 &&
							definition.liquid_type == LIQUID_NONE &&
							itemgroup_get(definition.groups, "flora") > 0;
					if (!air && !removable_flora) {
						lua_pushboolean(L, false);
						return 1;
					}
				}
			}
		}
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_objects_inside_radius");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	push_v3pos(L, v3pos_t(center_x, center_y, center_z));
	lua_pushnumber(L, 9);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool clear = lua_istable(L, -1) && lua_objlen(L, -1) == 0;
	lua_pushboolean(L, clear);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_find_auto_quarry(lua_State *L)
{
	luaL_checkstack(L, 20, "native auto-quarry search stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	if (!lua_isnoneornil(L, 3) && !lua_istable(L, 3))
		return luaL_error(L, "quarry excluded areas must be a table or nil");
	if (!lua_isnumber(L, 4) || !std::isfinite(lua_tonumber(L, 4)) ||
			lua_tonumber(L, 4) < 0 || lua_tonumber(L, 4) > 40000 ||
			std::floor(lua_tonumber(L, 4)) != lua_tonumber(L, 4))
		return luaL_error(L, "invalid quarry scan cursor");
	if (!lua_isnoneornil(L, 5) && !lua_istable(L, 5))
		return luaL_error(L, "quarry route origin must be a table or nil");
	if (!lua_isfunction(L, 6) || (!lua_isnoneornil(L, 7) && !lua_isfunction(L, 7)) ||
			!lua_isfunction(L, 8))
		return luaL_error(L, "quarry route callbacks are unavailable");
	const auto read_axis = [L](const char *name, pos_t &value) {
		lua_getfield(L, 1, name);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
						   std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1) &&
						   lua_tonumber(L, -1) >= -32767 && lua_tonumber(L, -1) <= 32766;
		if (valid)
			value = static_cast<pos_t>(lua_tonumber(L, -1));
		lua_pop(L, 1);
		return valid;
	};
	pos_t center_x = 0;
	pos_t center_y = 0;
	pos_t center_z = 0;
	if (!read_axis("x", center_x) || !read_axis("y", center_y) ||
			!read_axis("z", center_z)) {
		lua_createtable(L, 0, 1);
		lua_pushliteral(L, "complete");
		lua_setfield(L, -2, "action");
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_createtable(L, 0, 1);
		lua_pushliteral(L, "complete");
		lua_setfield(L, -2, "action");
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const std::string actor = lua_tostring(L, 2);
	const size_t excluded_count = lua_istable(L, 3) ? lua_objlen(L, 3) : 0;
	const size_t start_probe = static_cast<size_t>(lua_tonumber(L, 4));
	constexpr std::array<pos_t, 15> offsets{
			{0, -1, -2, -3, -4, -5, -6, -8, -10, -12, -16, 1, 2, 4, 8}};
	auto is_excluded = [&](const v3pos_t &pos) {
		for (size_t i = 1; i <= excluded_count; ++i) {
			lua_rawgeti(L, 3, static_cast<int>(i));
			const int area = lua_gettop(L);
			bool excluded = false;
			if (lua_istable(L, area)) {
				lua_getfield(L, area, "kind");
				const bool stone = lua_type(L, -1) == LUA_TSTRING &&
								   std::string_view(lua_tostring(L, -1)) == "stone";
				lua_pop(L, 1);
				lua_getfield(L, area, "min");
				const int minimum = lua_gettop(L);
				lua_getfield(L, area, "max");
				const int maximum = lua_gettop(L);
				if (stone && lua_istable(L, minimum) && lua_istable(L, maximum)) {
					auto axis = [L](int table, const char *name, double missing) {
						lua_getfield(L, table, name);
						const double value =
								lua_isnumber(L, -1) ? lua_tonumber(L, -1) : missing;
						lua_pop(L, 1);
						return value;
					};
					const double min_x = axis(minimum, "x", 1e30);
					const double min_y = axis(minimum, "y", 1e30);
					const double min_z = axis(minimum, "z", 1e30);
					const double max_x = axis(maximum, "x", -1e30);
					const double max_y = axis(maximum, "y", -1e30);
					const double max_z = axis(maximum, "z", -1e30);
					excluded = pos.X + 2 >= min_x && pos.X - 2 <= max_x &&
							   pos.Y + 9 >= min_y && pos.Y - 3 <= max_y &&
							   pos.Z + 2 >= min_z && pos.Z - 2 <= max_z;
				}
				lua_pop(L, 2);
			}
			lua_pop(L, 1);
			if (excluded)
				return true;
		}
		return false;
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
	auto push_partial = [&](size_t cursor) {
		lua_createtable(L, 0, 2);
		lua_pushliteral(L, "partial");
		lua_setfield(L, -2, "action");
		lua_pushnumber(L, static_cast<lua_Number>(cursor));
		lua_setfield(L, -2, "cursor");
		return 1;
	};
	size_t probes = 0;
	size_t path_checks = 0;
	for (pos_t radius = 2; radius <= 24; ++radius) {
		for (pos_t dx = -radius; dx <= radius; ++dx) {
			for (pos_t dz = -radius; dz <= radius; ++dz) {
				if (std::max(std::abs(dx), std::abs(dz)) != radius)
					continue;
				for (pos_t dy : offsets) {
					++probes;
					if (probes > start_probe + 8192)
						return push_partial(probes - 1);
					if (probes <= start_probe)
						continue;
					const int x = static_cast<int>(center_x) + dx;
					const int y = static_cast<int>(center_y) + dy;
					const int z = static_cast<int>(center_z) + dz;
					if (x < -32767 || x > 32766 || y < -32767 || y > 32766 ||
							z < -32767 || z > 32766 || y >= 32766)
						continue;
					const v3pos_t pos(static_cast<pos_t>(x), static_cast<pos_t>(y),
							static_cast<pos_t>(z));
					if (is_excluded(pos))
						continue;
					const MapNode node = map.getNodeTry(pos);
					if (node.getContent() == CONTENT_IGNORE ||
							ndef->get(node).name != "default:stone")
						continue;
					const v3pos_t above_pos = pos + v3pos_t(0, 1, 0);
					const MapNode above = map.getNodeTry(above_pos);
					if (above.getContent() == CONTENT_IGNORE)
						continue;
					const ContentFeatures &above_def = ndef->get(above);
					const bool safe_cap =
							above_def.name == "air" ||
							(above_def.walkable && above_def.damage_per_second <= 0 &&
									above_def.liquid_type == LIQUID_NONE &&
									itemgroup_get(above_def.groups, "falling_node") <=
											0 &&
									itemgroup_get(above_def.groups, "water") <= 0 &&
									itemgroup_get(above_def.groups, "lava") <= 0);
					if (!safe_cap || protected_at(pos, actor.c_str()) ||
							protected_at(pos, ""))
						continue;
					int standing = 0;
					lua_pushvalue(L, 6);
					push_v3pos(L, pos);
					lua_pushvalue(L, 2);
					if (lua_pcall(L, 2, 1, 0) != 0)
						return lua_error(L);
					if (lua_istable(L, -1))
						standing = lua_gettop(L);
					else
						lua_pop(L, 1);
					v3pos_t route_target = pos;
					v3pos_t cap_pos = pos;
					MapNode cap = above;
					pos_t depth = 0;
					while (depth < 8) {
						const std::string_view cap_name = ndef->get(cap).name;
						if (cap_name != "default:dirt" &&
								cap_name != "default:dirt_with_grass" &&
								cap_name != "default:dirt_with_dry_grass" &&
								cap_name != "default:dirt_with_snow")
							break;
						cap_pos = pos + v3pos_t(0, depth + 1, 0);
						++depth;
						if (y + depth + 1 > 32766) {
							cap = MapNode(CONTENT_IGNORE);
							break;
						}
						cap = map.getNodeTry(pos + v3pos_t(0, depth + 1, 0));
						if (cap.getContent() == CONTENT_IGNORE)
							break;
					}
					if (standing == 0 && depth > 0 && ndef->get(cap).name == "air") {
						lua_pushvalue(L, 6);
						push_v3pos(L, cap_pos);
						lua_pushvalue(L, 2);
						if (lua_pcall(L, 2, 1, 0) != 0)
							return lua_error(L);
						if (lua_istable(L, -1)) {
							standing = lua_gettop(L);
							route_target = cap_pos;
						} else {
							lua_pop(L, 1);
						}
					}
					if (standing == 0)
						continue;
					if (!lua_isnil(L, 5)) {
						if (++path_checks > 32) {
							lua_pop(L, 1);
							return push_partial(probes - 1);
						}
						int approach = standing;
						if (lua_isfunction(L, 7)) {
							lua_pushvalue(L, 7);
							lua_pushvalue(L, 5);
							push_v3pos(L, route_target);
							lua_pushvalue(L, 2);
							lua_pushinteger(L, 1);
							lua_pushnil(L);
							lua_pushnil(L);
							lua_pushinteger(L, 1);
							lua_pushinteger(L, 2);
							if (lua_pcall(L, 8, 1, 0) != 0)
								return lua_error(L);
							if (!lua_istable(L, -1)) {
								lua_pop(L, 2);
								continue;
							}
							approach = lua_gettop(L);
						}
						auto can_reach = [&](int from, int target) {
							lua_pushvalue(L, 8);
							lua_pushvalue(L, from);
							lua_createtable(L, 1, 0);
							lua_pushvalue(L, target);
							lua_rawseti(L, -2, 1);
							lua_pushinteger(L, 1);
							lua_pushinteger(L, 2);
							if (lua_pcall(L, 4, 1, 0) != 0)
								return -1;
							const int result =
									!lua_isnil(L, -1) && lua_toboolean(L, -1) ? 1 : 0;
							lua_pop(L, 1);
							return result;
						};
						const int forward = can_reach(5, approach);
						if (forward < 0)
							return lua_error(L);
						const int reverse = forward ? can_reach(approach, 5) : 0;
						if (reverse < 0)
							return lua_error(L);
						if (!forward || !reverse) {
							if (approach != standing)
								lua_pop(L, 1);
							lua_pop(L, 1);
							continue;
						}
						if (approach != standing) {
							lua_remove(L, standing);
							standing = lua_gettop(L);
						}
					}
					lua_getfield(L, standing, "y");
					const int standing_y = lua_isnumber(L, -1)
												   ? static_cast<int>(lua_tonumber(L, -1))
												   : y;
					lua_pop(L, 1);
					const int max_y =
							std::max({y, static_cast<int>(cap_pos.Y), standing_y});
					if (x - 2 < -32767 || x + 2 > 32766 || z - 2 < -32767 ||
							z + 2 > 32766 || y - 3 < -32767 || max_y > 32766) {
						lua_pop(L, 1);
						continue;
					}
					lua_createtable(L, 0, 2);
					lua_pushliteral(L, "found");
					lua_setfield(L, -2, "action");
					lua_createtable(L, 0, 6);
					if (excluded_count > 0) {
						const std::string id = "quarry_" + std::to_string(x) + "_" +
											   std::to_string(y) + "_" +
											   std::to_string(z);
						lua_pushlstring(L, id.data(), id.size());
					} else {
						lua_pushliteral(L, "quarry");
					}
					lua_setfield(L, -2, "id");
					lua_pushliteral(L, "stone");
					lua_setfield(L, -2, "kind");
					lua_pushvalue(L, 2);
					lua_setfield(L, -2, "actor");
					lua_pushvalue(L, standing);
					lua_setfield(L, -2, "entrance");
					push_v3pos(L, v3pos_t(x - 2, y - 3, z - 2));
					lua_setfield(L, -2, "min");
					push_v3pos(L, v3pos_t(x + 2, max_y, z + 2));
					lua_setfield(L, -2, "max");
					lua_setfield(L, -2, "area");
					lua_remove(L, standing);
					return 1;
				}
			}
		}
	}
	lua_createtable(L, 0, 1);
	lua_pushliteral(L, "complete");
	lua_setfield(L, -2, "action");
	return 1;
}

void ModApiFmVillagePlanning::Initialize(lua_State *L, int top)
{
	registerFunction(L, "native_village_plan_perimeter_side",
			l_native_village_plan_perimeter_side, top);
	registerFunction(L, "native_village_register_goal_command",
			l_native_village_register_goal_command, top);
	registerFunction(L, "native_village_register_sector_goals_api",
			l_native_village_register_sector_goals_api, top);
	registerFunction(L, "native_village_register_sector_goal_data_api",
			l_native_village_register_sector_goal_data_api, top);
	registerFunction(L, "native_village_register_goal_tree_api",
			l_native_village_register_goal_tree_api, top);
	registerFunction(L, "native_village_auto_search_context",
			l_native_village_auto_search_context, top);
	registerFunction(L, "native_village_destinations_context",
			l_native_village_destinations_context, top);
	registerFunction(L, "native_village_register_field_clearance_api",
			l_native_village_register_field_clearance_api, top);
	registerFunction(L, "native_village_register_crop_planner_api",
			l_native_village_register_crop_planner_api, top);
	registerFunction(L, "native_village_idle_gather_reserve_area",
			l_native_village_idle_gather_reserve_area, top);
	registerFunction(
			L, "native_mob_rank_route_anchors", l_native_mob_rank_route_anchors, top);
	registerFunction(L, "native_village_rank_gather_sites",
			l_native_village_rank_gather_sites, top);
	registerFunction(L, "native_village_validate_goal_dependencies",
			l_native_village_validate_goal_dependencies, top);
	registerFunction(
			L, "native_village_select_materials", l_native_village_select_materials, top);
	registerFunction(L, "native_village_plan_pads", l_native_village_plan_pads, top);
	registerFunction(
			L, "native_village_site_candidates", l_native_village_site_candidates, top);
	registerFunction(L, "native_village_auto_near", l_native_village_auto_near, top);
	registerFunction(
			L, "native_village_auto_cell_id", l_native_village_auto_cell_id, top);
	registerFunction(
			L, "native_village_auto_eligible", l_native_village_auto_eligible, top);
	registerFunction(
			L, "native_village_auto_spawn_cell", l_native_village_auto_spawn_cell, top);
	registerFunction(
			L, "native_village_removable_flora", l_native_village_removable_flora, top);
	registerFunction(
			L, "native_village_auto_woodlot", l_native_village_auto_woodlot, top);
	registerFunction(L, "native_village_auto_quarry", l_native_village_auto_quarry, top);
	registerFunction(L, "native_village_auto_place", l_native_village_auto_place, top);
	registerFunction(
			L, "native_village_auto_clear_flora", l_native_village_auto_clear_flora, top);
	registerFunction(L, "native_village_auto_bootstrap_anchor_safe",
			l_native_village_auto_bootstrap_anchor_safe, top);
	registerFunction(L, "native_village_auto_resident_spawn_position",
			l_native_village_auto_resident_spawn_position, top);
	registerFunction(L, "native_village_auto_stock_targets",
			l_native_village_auto_stock_targets, top);
	registerFunction(L, "native_village_auto_ensure_inventory_count",
			l_native_village_auto_ensure_inventory_count, top);
	registerFunction(L, "native_village_auto_provision_bootstrap_inventory",
			l_native_village_auto_provision_bootstrap_inventory, top);
	registerFunction(L, "native_village_auto_resident_retry_feet",
			l_native_village_auto_resident_retry_feet, top);
	registerFunction(L, "native_village_auto_retry_resident",
			l_native_village_auto_retry_resident, top);
	registerFunction(
			L, "native_village_auto_retry_site", l_native_village_auto_retry_site, top);
	registerFunction(L, "native_village_auto_resource_areas",
			l_native_village_auto_resource_areas, top);
	registerFunction(L, "native_village_auto_ensure_project",
			l_native_village_auto_ensure_project, top);
	registerFunction(L, "native_village_auto_find_spawn_site",
			l_native_village_auto_find_spawn_site, top);
	registerFunction(L, "native_village_auto_shelter_plan",
			l_native_village_auto_shelter_plan, top);
	registerFunction(L, "native_village_auto_forced_columns",
			l_native_village_auto_forced_columns, top);
	registerFunction(L, "native_village_auto_queue_tool_if_missing",
			l_native_village_auto_queue_tool_if_missing, top);
	registerFunction(L, "native_village_auto_food_processing_steps",
			l_native_village_auto_food_processing_steps, top);
	registerFunction(L, "native_village_plan_default_food",
			l_native_village_plan_default_food, top);
	registerFunction(
			L, "native_village_recruit_resident", l_native_village_recruit_resident, top);
	registerFunction(L, "native_village_growth_resident_maintenance",
			l_native_village_growth_resident_maintenance, top);
	registerFunction(L, "native_village_growth_recruit_candidate",
			l_native_village_growth_recruit_candidate, top);
	registerFunction(L, "native_village_tick_growth", l_native_village_tick_growth, top);
	registerFunction(
			L, "native_village_admit_goal_jobs", l_native_village_admit_goal_jobs, top);
	registerFunction(L, "native_village_record_goal_result",
			l_native_village_record_goal_result, top);
	registerFunction(L, "native_village_apply_goal_job_result",
			l_native_village_apply_goal_job_result, top);
	registerFunction(L, "native_village_restore_goal_job_result",
			l_native_village_restore_goal_job_result, top);
	registerFunction(L, "native_village_mark_goal_job_queued",
			l_native_village_mark_goal_job_queued, top);
	registerFunction(L, "native_village_ensure_build_project_goal",
			l_native_village_ensure_build_project_goal, top);
	registerFunction(L, "native_village_upsert_goal", l_native_village_upsert_goal, top);
	registerFunction(L, "native_village_reconcile_goal_plan",
			l_native_village_reconcile_goal_plan, top);
	registerFunction(
			L, "native_village_reconcile_goals", l_native_village_reconcile_goals, top);
	registerFunction(
			L, "native_village_explain_goal", l_native_village_explain_goal, top);
	registerFunction(
			L, "native_village_plan_sector_goal", l_native_village_plan_sector_goal, top);
	registerFunction(L, "native_village_ensure_sector_goals",
			l_native_village_ensure_sector_goals, top);
	registerFunction(
			L, "native_village_sector_offsets", l_native_village_sector_offsets, top);
	registerFunction(L, "native_village_sector_for_origin",
			l_native_village_sector_for_origin, top);
	registerFunction(
			L, "native_village_sector_plots", l_native_village_sector_plots, top);
	registerFunction(L, "native_village_plan_default_housing",
			l_native_village_plan_default_housing, top);
	registerFunction(L, "native_village_plan_initial_housing",
			l_native_village_plan_initial_housing, top);
	registerFunction(
			L, "native_village_resident_count", l_native_village_resident_count, top);
	registerFunction(L, "native_village_sector_houses_receipt",
			l_native_village_sector_houses_receipt, top);
	registerFunction(L, "native_village_request_sector_house",
			l_native_village_request_sector_house, top);
	registerFunction(L, "native_village_recruit_sector_candidate",
			l_native_village_recruit_sector_candidate, top);
	registerFunction(L, "native_village_attach_build_job_goal",
			l_native_village_attach_build_job_goal, top);
	registerFunction(L, "native_village_configure", l_native_village_configure, top);
	registerFunction(L, "native_village_register_growth_api",
			l_native_village_register_growth_api, top);
	registerFunction(L, "native_village_create_settlement",
			l_native_village_create_settlement, top);
	registerFunction(L, "native_village_reconcile_household_meal",
			l_native_village_reconcile_household_meal, top);
	registerFunction(L, "native_village_consume_household_food",
			l_native_village_consume_household_food, top);
	registerFunction(L, "native_village_assign_homeless_beds",
			l_native_village_assign_homeless_beds, top);
	registerFunction(L, "native_village_release_orphan_beds",
			l_native_village_release_orphan_beds, top);
	registerFunction(L, "native_village_find_site", l_native_village_find_site, top);
	registerFunction(L, "native_village_find_starter_plant_site",
			l_native_village_find_starter_plant_site, top);
	registerFunction(
			L, "native_village_scan_woodlot", l_native_village_scan_woodlot, top);
	registerFunction(
			L, "native_village_forage_stands", l_native_village_forage_stands, top);
	registerFunction(L, "native_village_scan_forage_nodes",
			l_native_village_scan_forage_nodes, top);
	registerFunction(
			L, "native_village_forage_catalog", l_native_village_forage_catalog, top);
	registerFunction(
			L, "native_village_forage_routes", l_native_village_forage_routes, top);
	registerFunction(L, "native_village_forage_plan", l_native_village_forage_plan, top);
	registerFunction(L, "native_village_forage_gate", l_native_village_forage_gate, top);
	registerFunction(L, "native_village_forage_candidates",
			l_native_village_forage_candidates, top);
	registerFunction(
			L, "native_village_forage_resolve", l_native_village_forage_resolve, top);
	registerFunction(
			L, "native_village_forage_reachable", l_native_village_forage_reachable, top);
	registerFunction(L, "native_village_register_auto_forage_api",
			l_native_village_register_auto_forage_api, top);
	registerFunction(
			L, "native_village_auto_site_clear", l_native_village_auto_site_clear, top);
	registerFunction(
			L, "native_village_find_auto_quarry", l_native_village_find_auto_quarry, top);
	registerFunction(L, "native_village_survival_decision",
			l_native_village_survival_decision, top);
	registerFunction(L, "native_village_apply_survival_decision",
			l_native_village_apply_survival_decision, top);
	registerFunction(L, "native_village_survival_forage_progress",
			l_native_village_survival_forage_progress, top);
	registerFunction(L, "native_village_survival_stock_meal",
			l_native_village_survival_stock_meal, top);
	registerFunction(L, "native_village_find_survival_meal",
			l_native_village_find_survival_meal, top);
	registerFunction(L, "native_village_finish_survival_meal",
			l_native_village_finish_survival_meal, top);
	registerFunction(L, "native_village_recover_survival_meal",
			l_native_village_recover_survival_meal, top);
	registerFunction(L, "native_village_consume_survival_meal",
			l_native_village_consume_survival_meal, top);
	registerFunction(
			L, "native_village_set_entrance", l_native_village_set_entrance, top);
	registerFunction(L, "native_village_resident_dialog_text",
			l_native_village_resident_dialog_text, top);
	registerFunction(L, "native_village_set_request", l_native_village_set_request, top);
	registerFunction(
			L, "native_village_clear_request", l_native_village_clear_request, top);
	registerFunction(
			L, "native_village_find_guest_bed", l_native_village_find_guest_bed, top);
	registerFunction(L, "native_village_start_guard_escort",
			l_native_village_start_guard_escort, top);
	registerFunction(L, "native_village_find_reportable_threat",
			l_native_village_find_reportable_threat, top);
	registerFunction(L, "native_village_guard_road_warning",
			l_native_village_guard_road_warning, top);
	registerFunction(L, "native_village_survival_worker_decision",
			l_native_village_survival_worker_decision, top);
	registerFunction(L, "native_village_survival_worker_step",
			l_native_village_survival_worker_step, top);
	registerFunction(L, "native_village_select_role", l_native_village_select_role, top);
	registerFunction(L, "native_village_scan_resource_area",
			l_native_village_scan_resource_area, top);
	registerFunction(L, "native_village_gather_site_snapshot",
			l_native_village_gather_site_snapshot, top);
	registerFunction(
			L, "native_village_compile_layout", l_native_village_compile_layout, top);
	registerFunction(L, "native_village_compile_layout_variants",
			l_native_village_compile_layout_variants, top);
	registerFunction(
			L, "native_village_plan_mine_shift", l_native_village_plan_mine_shift, top);
	registerFunction(L, "native_village_concrete_template_identity",
			l_native_village_concrete_template_identity, top);
	registerFunction(
			L, "native_village_retry_context", l_native_village_retry_context, top);
	registerFunction(L, "native_village_retry_get", l_native_village_retry_get, top);
	registerFunction(L, "native_village_retry_set", l_native_village_retry_set, top);
	registerFunction(L, "native_village_retry_clear_prefix",
			l_native_village_retry_clear_prefix, top);
	registerFunction(
			L, "native_village_retry_states", l_native_village_retry_states, top);
	registerFunction(L, "native_village_retry_key", l_native_village_retry_key, top);
}
