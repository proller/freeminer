// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_auto_resource_areas(lua_State *L)
{
	luaL_checkstack(L, 20, "native automatic village resource areas stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	for (int index = 3; index <= 4; ++index) {
		if (!lua_isnoneornil(L, index) && !lua_istable(L, index))
			return luaL_error(L, "invalid automatic village resource area");
	}
	if (!lua_isnoneornil(L, 6) && !lua_isboolean(L, 6))
		return luaL_error(L, "invalid automatic village resource-area flags");
	auto read_axis = [L](const char *name, pos_t *value) {
		lua_getfield(L, 1, name);
		const double number = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1e30;
		const bool valid = std::isfinite(number) && std::floor(number) == number &&
						   std::abs(number) < MAX_MAP_GENERATION_LIMIT - 8;
		if (valid)
			*value = static_cast<pos_t>(number);
		lua_pop(L, 1);
		return valid;
	};
	pos_t x = 0, y = 0, z = 0;
	if (!read_axis("x", &x) || !read_axis("y", &y) || !read_axis("z", &z)) {
		lua_newtable(L);
		return 1;
	}
	lua_newtable(L);
	const int areas = absolute_index(L, -1);
	lua_Integer area_index = 1;
	for (int source : {3, 4}) {
		if (lua_istable(L, source)) {
			lua_pushvalue(L, source);
			lua_rawseti(L, areas, area_index++);
		}
	}
	auto push_area = [&](const char *id, const char *kind, const v3pos_t &minimum,
							 const v3pos_t &maximum) {
		lua_createtable(L, 0, 5);
		lua_pushstring(L, id);
		lua_setfield(L, -2, "id");
		lua_pushstring(L, kind);
		lua_setfield(L, -2, "kind");
		lua_pushvalue(L, 2);
		lua_setfield(L, -2, "actor");
		auto push_pos = [L](const char *field, const v3pos_t &pos) {
			lua_createtable(L, 0, 3);
			lua_pushinteger(L, pos.X);
			lua_setfield(L, -2, "x");
			lua_pushinteger(L, pos.Y);
			lua_setfield(L, -2, "y");
			lua_pushinteger(L, pos.Z);
			lua_setfield(L, -2, "z");
			lua_setfield(L, -2, field);
		};
		push_pos("min", minimum);
		push_pos("max", maximum);
		lua_rawseti(L, areas, area_index++);
	};
	if (lua_toboolean(L, 5))
		push_area("field", "field", v3pos_t(x + 4, y - 1, z - 1),
				v3pos_t(x + 4, y - 1, z + 4));
	if (lua_toboolean(L, 6))
		push_area("starter_road", "road", v3pos_t(x, y + 1, z - 4),
				v3pos_t(x + 3, y + 2, z - 3));
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_ensure_project(lua_State *L)
{
	luaL_checkstack(L, 24, "native automatic project reconciliation stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TSTRING);
	if (!lua_isuserdata(L, 6) && !lua_istable(L, 6))
		return luaL_error(L, "invalid automatic project inventory");
	const int base = lua_gettop(L);
	auto fail = [&](const std::string &message) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	auto read_origin_axis = [L](const char *field, double *value) {
		lua_getfield(L, 4, field);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	double origin_x = 0.0, origin_y = 0.0, origin_z = 0.0;
	if (!read_origin_axis("x", &origin_x) || !read_origin_axis("y", &origin_y) ||
			!read_origin_axis("z", &origin_z))
		return fail("invalid automatic project origin");
	lua_getfield(L, 1, "get_template_materials");
	if (!lua_isfunction(L, -1))
		return fail("construction template is unavailable");
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
		return fail("construction template is unavailable");
	const int materials = absolute_index(L, -1);
	lua_getfield(L, 1, "_load");
	if (!lua_isfunction(L, -1))
		return fail("village state loader is unavailable");
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return fail("could not load automatic village state");
	const int village = absolute_index(L, -1);
	lua_newtable(L);
	const int project_holder = absolute_index(L, -1);
	int project = 0;
	if (lua_istable(L, village)) {
		lua_getfield(L, village, "projects");
		if (lua_istable(L, -1)) {
			const int projects = absolute_index(L, -1);
			lua_pushnil(L);
			while (lua_next(L, projects) != 0) {
				if (lua_istable(L, -1)) {
					const int entry = absolute_index(L, -1);
					lua_getfield(L, entry, "template");
					const char *entry_template = lua_tostring(L, -1);
					const bool matches_template =
							entry_template &&
							std::string_view(entry_template) == lua_tostring(L, 3);
					lua_pop(L, 1);
					if (matches_template) {
						lua_getfield(L, entry, "origin");
						if (lua_istable(L, -1)) {
							auto same_axis = [L](const char *field, double expected) {
								lua_getfield(L, -1, field);
								const bool equal = lua_isnumber(L, -1) &&
												   std::isfinite(lua_tonumber(L, -1)) &&
												   lua_tonumber(L, -1) == expected;
								lua_pop(L, 1);
								return equal;
							};
							if (same_axis("x", origin_x) && same_axis("y", origin_y) &&
									same_axis("z", origin_z)) {
								lua_pop(L, 1);
								lua_pushvalue(L, entry);
								lua_rawseti(L, project_holder, 1);
								lua_pop(L, 2);
								break;
							}
						}
						lua_pop(L, 1);
						if (!free) {
							lua_pop(L, 1);
							break;
						}
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_rawgeti(L, project_holder, 1);
	if (lua_istable(L, -1))
		project = absolute_index(L, -1);
	else
		lua_pop(L, 1);
	if (project) {
		lua_getfield(L, project, "complete");
		const bool complete = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (complete) {
			lua_settop(L, base);
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushnil(L);
	while (lua_next(L, materials) != 0) {
		const char *name = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : nullptr;
		const double count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : -1.0;
		if (!name || !std::isfinite(count) || count < 0.0 || std::floor(count) != count ||
				count > static_cast<double>(std::numeric_limits<lua_Integer>::max()))
			return fail("invalid construction material count");
		lua_pushcfunction(L, l_native_village_auto_ensure_inventory_count);
		lua_pushvalue(L, 6);
		lua_pushstring(L, name);
		lua_pushinteger(L, static_cast<lua_Integer>(count));
		if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1))
			return fail("could not provision automatic project materials");
		lua_pop(L, 2);
	}
	if (!project) {
		lua_getfield(L, 1, "add_build_project");
		if (!lua_isfunction(L, -1))
			return fail("project creator is unavailable");
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 5);
		lua_pushinteger(L, 0);
		if (lua_pcall(L, 5, 2, 0) != 0)
			return fail("could not create automatic project");
		const bool created = lua_toboolean(L, -2) != 0;
		const int error = absolute_index(L, -1);
		lua_pushboolean(L, created);
		lua_pushvalue(L, error);
		return 2;
	}
	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = absolute_index(L, -1);
		lua_getfield(L, project, "id");
		const int project_id = absolute_index(L, -1);
		for (lua_Integer i = 1; i <= static_cast<lua_Integer>(lua_objlen(L, jobs)); ++i) {
			lua_rawgeti(L, jobs, i);
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "project");
				const bool queued = lua_rawequal(L, -1, project_id) != 0;
				lua_pop(L, 2);
				if (queued) {
					lua_settop(L, base);
					lua_pushboolean(L, true);
					return 1;
				}
			} else {
				lua_pop(L, 1);
			}
		}
	}
	lua_getfield(L, project, "id");
	const int project_id = absolute_index(L, -1);
	lua_getfield(L, 1, "queue_build");
	if (!lua_isfunction(L, -1))
		return fail("project queue is unavailable");
	lua_pushvalue(L, 2);
	lua_pushvalue(L, project_id);
	lua_pushvalue(L, 5);
	if (lua_pcall(L, 3, 2, 0) != 0)
		return fail("could not queue automatic project");
	const bool queued = lua_toboolean(L, -2) != 0;
	const int error = absolute_index(L, -1);
	lua_pushboolean(L, queued);
	lua_pushvalue(L, error);
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_auto_find_spawn_site(lua_State *L)
{
	luaL_checkstack(L, 20, "native automatic village spawn-site search stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (!lua_isuserdata(L, 3) && !lua_istable(L, 3))
		return luaL_error(L, "invalid automatic village storage");
	luaL_checktype(L, 4, LUA_TSTRING);
	const double chance = luaL_checknumber(L, 5);
	const double near_y = luaL_checknumber(L, 6);
	const double spacing = luaL_checknumber(L, 7);
	if (!lua_isnoneornil(L, 8) && !lua_isfunction(L, 8))
		return luaL_error(L, "invalid automatic village support predicate");
	if (!std::isfinite(chance) || !std::isfinite(near_y) || !std::isfinite(spacing) ||
			spacing < 0.0) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushcfunction(L, l_native_village_auto_spawn_cell);
	lua_pushvalue(L, 1);
	lua_pushinteger(L, 512);
	lua_pushinteger(L, 32);
	lua_pushinteger(L, 96);
	lua_pushnumber(L, chance);
	if (lua_pcall(L, 5, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int cell = absolute_index(L, -1);
	lua_getfield(L, cell, "id");
	const char *id_text = lua_tostring(L, -1);
	if (!id_text) {
		lua_pushnil(L);
		return 1;
	}
	const std::string id = id_text;
	lua_pop(L, 1);
	lua_getfield(L, 3, "get_string");
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 3);
	const std::string key = "auto_site:" + id;
	lua_pushlstring(L, key.data(), key.size());
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pushnil(L);
		return 1;
	}
	const char *intent = lua_tostring(L, -1);
	const bool already_started = intent && *intent;
	lua_pop(L, 1);
	if (already_started) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, cell, "x");
	const double x = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, cell, "z");
	const double z = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_village_site_candidates);
	lua_pushnumber(L, x);
	lua_pushnumber(L, z);
	lua_pushnumber(L, near_y);
	if (lua_isnoneornil(L, 8))
		lua_pushnil(L);
	else
		lua_pushvalue(L, 8);
	if (lua_pcall(L, 4, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int candidates = absolute_index(L, -1);
	const lua_Integer count = static_cast<lua_Integer>(lua_objlen(L, candidates));
	for (lua_Integer i = 1; i <= count; ++i) {
		lua_rawgeti(L, candidates, i);
		const int candidate = absolute_index(L, -1);
		lua_pushcfunction(L, l_native_village_auto_near);
		lua_pushvalue(L, candidate);
		lua_pushvalue(L, 2);
		lua_pushnumber(L, spacing);
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_pop(L, 1);
			continue;
		}
		const bool near = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (near) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushcfunction(L, l_native_village_auto_bootstrap_anchor_safe);
		lua_pushvalue(L, candidate);
		lua_pushvalue(L, 4);
		if (lua_isnoneornil(L, 8))
			lua_pushnil(L);
		else
			lua_pushvalue(L, 8);
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_pop(L, 2);
			continue;
		}
		const bool safe = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (safe) {
			lua_pushlstring(L, id.data(), id.size());
			lua_pushvalue(L, candidate);
			return 2;
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_shelter_plan(lua_State *L)
{
	luaL_checkstack(L, 16, "native automatic village shelter plan stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	if (!lua_isnoneornil(L, 3) && !lua_isboolean(L, 3))
		return luaL_error(L, "invalid automatic village furnace flag");
	auto read_axis = [L](const char *name, pos_t *value) {
		lua_getfield(L, 1, name);
		const double number = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1e30;
		const bool valid = std::isfinite(number) && std::floor(number) == number &&
						   std::abs(number) < MAX_MAP_GENERATION_LIMIT - 8;
		if (valid)
			*value = static_cast<pos_t>(number);
		lua_pop(L, 1);
		return valid;
	};
	pos_t base_x = 0, base_y = 0, base_z = 0;
	if (!read_axis("x", &base_x) || !read_axis("y", &base_y) ||
			!read_axis("z", &base_z)) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, 2);
	const int plan = absolute_index(L, -1);
	lua_createtable(L, 112, 0);
	const int placements = absolute_index(L, -1);
	lua_Integer placement_index = 1;
	auto add_placement = [&](pos_t x, pos_t y, pos_t z, const char *name,
								 const char *purpose = nullptr) {
		lua_createtable(L, 0, purpose ? 5 : 4);
		lua_pushinteger(L, x);
		lua_setfield(L, -2, "x");
		lua_pushinteger(L, y);
		lua_setfield(L, -2, "y");
		lua_pushinteger(L, z);
		lua_setfield(L, -2, "z");
		lua_pushstring(L, name);
		lua_setfield(L, -2, "name");
		if (purpose) {
			lua_pushstring(L, purpose);
			lua_setfield(L, -2, "purpose");
		}
		lua_rawseti(L, placements, placement_index++);
	};
	for (pos_t x = -3; x <= 3; ++x) {
		for (pos_t z = -3; z <= 3; ++z) {
			for (pos_t y = 0; y <= 3; ++y) {
				if ((std::abs(x) == 3 || std::abs(z) == 3) &&
						!(x == 0 && z == -3 && y < 3))
					add_placement(x, y, z, "default:wood");
			}
			add_placement(x, 4, z, "default:wood");
		}
	}
	add_placement(4, 0, -4, "freeminer_villagers:stockpile", "stockpile");
	if (lua_toboolean(L, 3))
		add_placement(4, 0, -3, "default:furnace", "furnace");
	lua_createtable(L, 3, 0);
	const int residents = absolute_index(L, -1);
	const std::array<std::tuple<const char *, const char *, pos_t, pos_t, pos_t>, 3>
			beds = {{
					{"resident_1", "farmer", -1, 0, 0},
					{"resident_2", "lumberjack", 1, 0, 0},
					{"resident_3", "guard", 0, 0, 1},
			}};
	lua_Integer resident_index = 1;
	for (const auto &[id, role, x, y, z] : beds) {
		lua_createtable(L, 0, 3);
		lua_pushstring(L, id);
		lua_setfield(L, -2, "id");
		lua_pushstring(L, role);
		lua_setfield(L, -2, "role");
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, base_x + x);
		lua_setfield(L, -2, "x");
		lua_pushinteger(L, base_y + y);
		lua_setfield(L, -2, "y");
		lua_pushinteger(L, base_z + z);
		lua_setfield(L, -2, "z");
		lua_setfield(L, -2, "bed");
		lua_rawseti(L, residents, resident_index++);
		add_placement(x, y, z, "beds:bed_bottom");
		add_placement(x, y, static_cast<pos_t>(z + 1), "beds:bed_top");
	}
	if (lua_toboolean(L, 2)) {
		add_placement(3, -1, 2, "default:water_source");
		for (pos_t z = -1; z <= 1; ++z)
			add_placement(4, -1, z, "farming:soil_wet");
	}
	lua_pushvalue(L, residents);
	lua_setfield(L, plan, "residents");
	lua_pushvalue(L, placements);
	lua_setfield(L, plan, "placements");
	lua_settop(L, plan);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_forced_columns(lua_State *L)
{
	luaL_checkstack(L, 8, "native automatic village forced-column stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	auto read_axis = [L](const char *name, double *value) {
		lua_getfield(L, 1, name);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
						   std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1) &&
						   std::abs(lua_tonumber(L, -1)) < MAX_MAP_GENERATION_LIMIT - 48;
		if (valid)
			*value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	double target_x = 0.0, target_z = 0.0;
	if (!read_axis("x", &target_x) || !read_axis("z", &target_z)) {
		lua_newtable(L);
		return 1;
	}
	constexpr std::array<int, 10> radii{{0, 5, 8, 12, 16, 20, 24, 28, 32, 36}};
	constexpr std::array<int, 2> final_radii{{40, 44}};
	const auto append_radius = [&](int radius, lua_Integer *index) {
		const int steps = std::max(
				8, static_cast<int>(std::ceil(2.0 * std::acos(-1.0) * radius / 6.0)));
		for (int step = 0; step < steps; ++step) {
			const double angle = static_cast<double>(step) * 2.0 * std::acos(-1.0) /
								 static_cast<double>(steps);
			const double x = std::floor(target_x + std::cos(angle) * radius + 0.5);
			const double z = std::floor(target_z + std::sin(angle) * radius + 0.5);
			lua_createtable(L, 0, 2);
			lua_pushnumber(L, x);
			lua_setfield(L, -2, "x");
			lua_pushnumber(L, z);
			lua_setfield(L, -2, "z");
			lua_rawseti(L, 1, (*index)++);
		}
	};
	lua_createtable(L, 384, 0);
	lua_replace(L, 1);
	lua_Integer index = 1;
	for (int radius : radii)
		append_radius(radius, &index);
	for (int radius : final_radii)
		append_radius(radius, &index);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_food_processing_steps(lua_State *L)
{
	luaL_checkstack(L, 20, "native village food processing planner stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	if (!lua_isnoneornil(L, 2))
		luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	const int base = lua_gettop(L);
	if (lua_istable(L, 4)) {
		lua_getfield(L, 1, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absolute_index(L, -1);
			lua_pushnil(L);
			while (lua_next(L, jobs) != 0) {
				bool pending = false;
				if (lua_istable(L, -1)) {
					const int job = absolute_index(L, -1);
					lua_getfield(L, job, "kind");
					const char *kind = lua_tostring(L, -1);
					const bool food_job =
							kind && (std::string_view(kind) == "cook" ||
											std::string_view(kind) == "process");
					lua_pop(L, 1);
					if (food_job) {
						lua_getfield(L, job, "output");
						if (lua_type(L, -1) == LUA_TSTRING) {
							lua_pushvalue(L, -1);
							lua_gettable(L, 4);
							pending = !lua_isnil(L, -1);
							lua_pop(L, 2);
						} else {
							lua_pop(L, 1);
							pending = false;
						}
					}
					if (food_job && !pending) {
						lua_getfield(L, job, "input");
						const char *input = lua_tostring(L, -1);
						pending = input &&
								  (std::string_view(input) == "farming:flour" ||
										  std::string_view(input) == "farming:wheat");
						lua_pop(L, 1);
					}
					if (food_job && !pending) {
						lua_getfield(L, job, "inputs");
						if (lua_istable(L, -1)) {
							const int inputs = absolute_index(L, -1);
							lua_pushnil(L);
							while (lua_next(L, inputs) != 0) {
								const char *input = lua_type(L, -2) == LUA_TSTRING
															? lua_tostring(L, -2)
															: nullptr;
								pending = input &&
										  (std::string_view(input) == "farming:flour" ||
												  std::string_view(input) ==
														  "farming:wheat");
								lua_pop(L, 1);
								if (pending)
									break;
							}
						}
						lua_pop(L, 1);
						if (!free) {
							lua_pop(L, 1);
							break;
						}
					}
				}
				lua_pop(L, 1);
				if (pending) {
					lua_settop(L, base);
					lua_pushnil(L);
					lua_pushliteral(L, "food work pending");
					return 2;
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_createtable(L, 2, 0);
	const int result = absolute_index(L, -1);
	if (!lua_istable(L, 2))
		return 1;
	lua_getfield(L, 2, "reliable");
	const bool reliable = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!reliable)
		return 1;
	auto read_number = [L](int table, const char *field, double fallback) {
		lua_getfield(L, table, field);
		const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : fallback;
		lua_pop(L, 1);
		return std::isfinite(value) ? value : fallback;
	};
	auto count_for = [L](const char *name) {
		lua_getfield(L, 3, name);
		const double count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		return std::isfinite(count) && count > 0.0 ? count : 0.0;
	};
	lua_Integer resident_count = 0;
	lua_getfield(L, 1, "residents");
	if (lua_istable(L, -1)) {
		const int residents = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			++resident_count;
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	const double daily_budget = read_number(2, "daily_budget", 0.0);
	const double residents = std::max(1.0, read_number(2, "residents", 0.0));
	const double healthy_checks = read_number(2, "healthy_checks", 0.0);
	const double meals = read_number(2, "meals", 0.0);
	const double wanted =
			(static_cast<double>(resident_count) + 1.0) * daily_budget / residents +
			healthy_checks;
	auto add_step = [&](int index, const char *input, const char *output,
							lua_Integer count) {
		lua_createtable(L, 0, 3);
		lua_pushstring(L, input);
		lua_setfield(L, -2, "input");
		lua_pushstring(L, output);
		lua_setfield(L, -2, "output");
		lua_pushinteger(L, count);
		lua_setfield(L, -2, "count");
		lua_rawseti(L, result, index);
	};
	if (std::isfinite(meals) && meals <= wanted && count_for("farming:flour") > 0.0)
		add_step(1, "farming:flour", "farming:bread", 1);
	if (std::isfinite(meals) && meals <= wanted && count_for("farming:wheat") >= 4.0 &&
			count_for("farming:seed_wheat") > 0.0) {
		const lua_Integer index = static_cast<lua_Integer>(lua_objlen(L, result)) + 1;
		add_step(static_cast<int>(index), "farming:wheat", "farming:flour", 4);
	}
	return 1;
}
