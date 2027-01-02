// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_register_builtin_templates(lua_State *L)
{
	luaL_checkstack(L, 32, "native village template registration stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = absolute_index(L, 1);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto registered = [&](const char *registry, const char *name) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, registry);
		lua_remove(L, -2);
		const bool result = lua_istable(L, -1);
		if (result)
			lua_getfield(L, -1, name);
		else
			lua_pushnil(L);
		const bool exists = result && !lua_isnil(L, -1);
		lua_pop(L, 2);
		return exists;
	};
	auto walkable_item = [&](const char *name) {
		if (!registered("registered_items", name))
			return false;
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "get_item_group");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushstring(L, name);
		lua_pushliteral(L, "falling_node");
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool safe = lua_tonumber(L, -1) <= 0.0;
		lua_pop(L, 1);
		for (const char *group : {"water", "lava"}) {
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "get_item_group");
			lua_remove(L, -2);
			lua_pushstring(L, name);
			lua_pushstring(L, group);
			if (lua_pcall(L, 2, 1, 0) != 0) {
				lua_pop(L, 1);
				return false;
			}
			if (lua_tonumber(L, -1) > 0.0) {
				lua_pop(L, 1);
				return false;
			}
			lua_pop(L, 1);
		}
		return safe;
	};
	auto push_pos = [&](lua_Integer x, lua_Integer y, lua_Integer z) {
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, x);
		lua_setfield(L, -2, "x");
		lua_pushinteger(L, y);
		lua_setfield(L, -2, "y");
		lua_pushinteger(L, z);
		lua_setfield(L, -2, "z");
	};
	auto push_step = [&](lua_Integer x, lua_Integer y, lua_Integer z, lua_Integer sx,
							 lua_Integer sy, lua_Integer sz, const char *item,
							 const char *node, lua_Integer param2, bool bed,
							 const char *bed_id, bool door) {
		lua_createtable(L, 0, 7);
		push_pos(x, y, z);
		lua_setfield(L, -2, "pos");
		push_pos(sx, sy, sz);
		lua_setfield(L, -2, "support");
		lua_pushstring(L, item);
		lua_setfield(L, -2, "item");
		lua_createtable(L, 0, 2);
		lua_pushstring(L, node);
		lua_setfield(L, -2, "name");
		lua_pushinteger(L, param2);
		lua_setfield(L, -2, "param2");
		lua_setfield(L, -2, "node");
		if (bed) {
			lua_pushboolean(L, true);
			lua_setfield(L, -2, "bed");
			lua_pushstring(L, bed_id);
			lua_setfield(L, -2, "bed_id");
		}
		if (door) {
			lua_pushboolean(L, true);
			lua_setfield(L, -2, "door");
		}
	};
	auto register_template = [&](const std::string &name, const char *title, int steps) {
		lua_getfield(L, api, "register_build_template");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushlstring(L, name.data(), name.size());
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, 1);
		lua_setfield(L, -2, "version");
		lua_pushstring(L, title);
		lua_setfield(L, -2, "title");
		lua_pushvalue(L, steps);
		lua_setfield(L, -2, "steps");
		if (lua_pcall(L, 2, 2, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool success = lua_toboolean(L, -2) != 0;
		lua_pop(L, 2);
		return success;
	};
	const bool base_house = registered("registered_nodes", "default:wood") &&
							registered("registered_nodes", "default:stone") &&
							registered("registered_nodes", "beds:bed_bottom") &&
							registered("registered_nodes", "default:cobble");
	if (base_house) {
		lua_createtable(L, 0, 1);
		const int steps = absolute_index(L, -1);
		push_step(0, 0, 0, 0, -1, 0, "default:cobble", "default:cobble", 0, false,
				nullptr, false);
		lua_rawseti(L, steps, 1);
		if (!register_template("grade_fill", "Plot foundation fill", steps))
			return fail("could not register grade fill template");
		lua_pop(L, 1);
		for (const char *material : {"default:dirt", "default:stone"}) {
			if (!registered("registered_nodes", material) || !walkable_item(material))
				continue;
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "registered_nodes");
			lua_remove(L, -2);
			lua_getfield(L, -1, material);
			lua_remove(L, -2);
			lua_getfield(L, -1, "walkable");
			const bool walkable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_pop(L, 1);
			if (!walkable)
				continue;
			lua_createtable(L, 1, 0);
			const int fill_steps = absolute_index(L, -1);
			push_step(0, 0, 0, 0, -1, 0, material, material, 0, false, nullptr, false);
			lua_rawseti(L, fill_steps, 1);
			std::string suffix = material;
			const auto colon = suffix.find(':');
			if (colon != std::string::npos)
				suffix.erase(0, colon + 1);
			if (!register_template(
						"grade_fill_" + suffix, "Plot foundation fill", fill_steps))
				return fail("could not register material grade fill template");
			lua_pop(L, 1);
		}
	}
	const bool stair_available = registered("registered_items", "stairs:stair_cobble") &&
								 registered("registered_nodes", "stairs:stair_cobble");
	const bool door_available = registered("registered_items", "doors:door_wood") &&
								registered("registered_nodes", "doors:door_wood_a");
	const char *woods[] = {"default:wood", "default:junglewood", "default:pine_wood",
			"default:acacia_wood", "default:aspen_wood"};
	const char *house_ids[] = {"starter_house", "starter_house_junglewood",
			"starter_house_pine_wood", "starter_house_acacia_wood",
			"starter_house_aspen_wood"};
	lua_createtable(L, 0, 5);
	const int house_planks = absolute_index(L, -1);
	if (base_house) {
		for (std::size_t wood = 0; wood < std::size(woods); ++wood) {
			if (!registered("registered_nodes", woods[wood]))
				continue;
			const std::string base_id = house_ids[wood];
			for (int with_stair = 0; with_stair <= 1; ++with_stair) {
				if (with_stair && !stair_available)
					continue;
				lua_createtable(L, 64, 0);
				const int house_steps = absolute_index(L, -1);
				lua_Integer index = 1;
				auto append = [&](lua_Integer x, lua_Integer y, lua_Integer z,
									  lua_Integer sx, lua_Integer sy, lua_Integer sz,
									  const char *item, const char *node,
									  lua_Integer param2, bool bed = false,
									  const char *bed_id = nullptr, bool door = false) {
					push_step(x, y, z, sx, sy, sz, item, node, param2, bed, bed_id, door);
					lua_rawseti(L, house_steps, index++);
				};
				for (lua_Integer x = 0; x < 4; ++x)
					for (lua_Integer z = 0; z < 4; ++z)
						append(x, 0, z, x, -1, z, woods[wood], woods[wood], 0);
				if (with_stair) {
					lua_Integer facedir = 0;
					lua_getglobal(L, "core");
					lua_getfield(L, -1, "dir_to_facedir");
					lua_remove(L, -2);
					lua_createtable(L, 0, 3);
					lua_pushinteger(L, 1);
					lua_setfield(L, -2, "x");
					lua_pushinteger(L, 0);
					lua_setfield(L, -2, "y");
					lua_pushinteger(L, 0);
					lua_setfield(L, -2, "z");
					if (lua_pcall(L, 1, 1, 0) == 0) {
						facedir = lua_tointeger(L, -1);
						lua_pop(L, 1);
					} else {
						lua_pop(L, 1);
					}
					append(-1, -1, 1, -1, -2, 1, "stairs:stair_cobble",
							"stairs:stair_cobble", facedir);
				}
				for (lua_Integer y = 1; y <= 2; ++y) {
					for (lua_Integer x = 0; x < 4; ++x) {
						for (lua_Integer z = 0; z < 4; ++z) {
							const bool perimeter = x == 0 || x == 3 || z == 0 || z == 3;
							const bool doorway = x == 0 && z == 1;
							if (perimeter && !doorway)
								append(x, y, z, x, y - 1, z, "default:cobble",
										"default:cobble", 0);
						}
					}
				}
				if (door_available)
					append(0, 1, 1, 0, 0, 1, "doors:door_wood", "doors:door_wood_a", 0,
							false, nullptr, true);
				append(1, 1, 1, 1, 0, 1, "beds:bed_bottom", "beds:bed_bottom", 0, true,
						"house");
				for (lua_Integer x = 0; x < 4; ++x) {
					for (lua_Integer z = 0; z < 4; ++z) {
						const lua_Integer sx = x > 0 ? x - 1 : 0;
						const lua_Integer sy = x > 0 || z > 0 ? 3 : 2;
						const lua_Integer sz = x > 0 ? z : z > 0 ? z - 1 : 0;
						append(x, 3, z, sx, sy, sz, "default:cobble", "default:cobble",
								0);
					}
				}
				const std::string template_id = base_id + (with_stair ? "_stairs" : "");
				const char *title = with_stair
											? "One-bed village house with entrance stair"
											: "One-bed village house";
				const bool template_registered =
						register_template(template_id, title, house_steps);
				if (!template_registered && !with_stair)
					return fail("could not register starter house template");
				if (!with_stair || (stair_available && template_registered))
					lua_pushstring(L, template_id.c_str());
				else
					lua_pushstring(L, base_id.c_str());
				lua_setfield(L, house_planks, woods[wood]);
				lua_pop(L, 1);
			}
		}
	}
	if (base_house && registered("registered_nodes", "default:wood") &&
			registered("registered_nodes", "default:stone") &&
			registered("registered_nodes", "beds:bed_bottom")) {
		lua_createtable(L, 7, 0);
		const int room_steps = absolute_index(L, -1);
		const char *items[] = {"default:wood", "default:wood", "default:stone",
				"default:stone", "beds:bed_bottom", "default:stone", "default:stone"};
		const lua_Integer positions[][6] = {{0, 0, 0, 0, -1, 0}, {1, 0, 0, 0, 0, 0},
				{0, 1, 0, 0, 0, 0}, {0, 2, 0, 0, 1, 0}, {1, 1, 0, 1, 0, 0},
				{0, 3, 0, 0, 2, 0}, {1, 3, 0, 0, 3, 0}};
		for (std::size_t i = 0; i < std::size(items); ++i) {
			const bool bed = i == 4;
			push_step(positions[i][0], positions[i][1], positions[i][2], positions[i][3],
					positions[i][4], positions[i][5], items[i], items[i], 0, bed,
					bed ? "starter" : nullptr, false);
			lua_rawseti(L, room_steps, static_cast<lua_Integer>(i + 1));
		}
		if (!register_template("starter_room", "One-bed room extension", room_steps))
			return fail("could not register starter room template");
		lua_pop(L, 1);
	}
	if (registered("registered_nodes", "default:gravel")) {
		lua_createtable(L, 4, 0);
		const int path_steps = absolute_index(L, -1);
		for (lua_Integer x = 0; x < 4; ++x) {
			push_step(x, 0, 0, x, -1, 0, "default:gravel", "default:gravel", 0, false,
					nullptr, false);
			lua_rawseti(L, path_steps, x + 1);
		}
		if (!register_template("starter_path", "Four-node village path", path_steps))
			return fail("could not register starter path template");
		lua_pop(L, 1);
	}
	if (registered("registered_nodes", "default:torch")) {
		lua_createtable(L, 2, 0);
		const int light_steps = absolute_index(L, -1);
		push_step(0, 0, 0, 0, -1, 0, "default:torch", "default:torch", 1, false, nullptr,
				false);
		lua_rawseti(L, light_steps, 1);
		push_step(3, 0, 0, 3, -1, 0, "default:torch", "default:torch", 1, false, nullptr,
				false);
		lua_rawseti(L, light_steps, 2);
		if (!register_template("starter_lighting", "Two entrance torches", light_steps))
			return fail("could not register starter lighting template");
		lua_pop(L, 1);
		lua_createtable(L, 1, 0);
		const int road_light_steps = absolute_index(L, -1);
		push_step(0, 0, 0, 0, -1, 0, "default:torch", "default:torch", 1, false, nullptr,
				false);
		lua_rawseti(L, road_light_steps, 1);
		if (!register_template("road_light", "Roadside torch", road_light_steps))
			return fail("could not register roadside light template");
		lua_pop(L, 1);
	}
	lua_pushvalue(L, house_planks);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_plan_initial_housing(lua_State *L)
{
	luaL_checkstack(L, 32, "native initial housing planning stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	const int base = lua_gettop(L);
	const int api = absolute_index(L, 1);
	const int village_id = absolute_index(L, 2);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	auto field_truthy = [&](int table, const char *name) {
		lua_getfield(L, table, name);
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	auto push_village = [&](const char *const *fields, std::size_t count) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_fields");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, village_id);
			lua_createtable(L, static_cast<int>(count), 0);
			for (std::size_t i = 0; i < count; ++i) {
				lua_pushstring(L, fields[i]);
				lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
			}
			if (lua_pcall(L, 2, 1, 0) != 0) {
				lua_pop(L, 1);
				return false;
			}
			if (lua_istable(L, -1))
				return true;
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		lua_getfield(L, api, "_load");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushvalue(L, village_id);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		return lua_istable(L, -1);
	};
	const char *fields[] = {"alarm", "beds", "bootstrap_clearance", "building_wood",
			"guest_bed_reservations", "initial_house_cursor", "meeting",
			"pending_house_plot", "projects", "residents", "resource_areas",
			"setup_actor"};
	if (!push_village(fields, std::size(fields)) || !lua_istable(L, -1))
		return fail("unknown village");
	const int village = absolute_index(L, -1);
	if (field_truthy(village, "alarm")) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	const std::string actor = lua_tostring(L, -1);
	lua_pop(L, 1);
	bool homeless = false;
	lua_getfield(L, village, "residents");
	if (lua_istable(L, -1)) {
		const int residents = absolute_index(L, -1);
		lua_pushnil(L);
		while (!homeless && lua_next(L, residents) != 0) {
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "bed");
				homeless = !lua_toboolean(L, -1);
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	if (!homeless) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, village, "beds");
	if (lua_istable(L, -1)) {
		const int beds = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, beds) != 0) {
			const int bed_id = absolute_index(L, -2);
			const int bed = absolute_index(L, -1);
			const bool available = lua_istable(L, bed) && field_truthy(bed, "usable") &&
								   !field_truthy(bed, "resident");
			if (available) {
				lua_getfield(L, api, "guest_bed_is_reserved");
				if (!lua_isfunction(L, -1))
					return fail("guest bed reservation check is unavailable");
				lua_pushvalue(L, village);
				lua_pushvalue(L, bed_id);
				if (lua_pcall(L, 2, 1, 0) != 0)
					return fail("guest bed reservation check failed");
				const bool reserved = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!reserved) {
					lua_getfield(L, api, "inspect_bed");
					if (!lua_isfunction(L, -1))
						return fail("bed inspection callback is unavailable");
					lua_pushvalue(L, village);
					lua_pushvalue(L, bed);
					lua_pushlstring(L, actor.data(), actor.size());
					if (lua_pcall(L, 3, 1, 0) != 0)
						return fail("bed inspection callback failed");
					const bool inspected = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					if (inspected) {
						lua_settop(L, base);
						lua_pushnil(L);
						return 1;
					}
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	if (field_truthy(village, "bootstrap_clearance")) {
		lua_getfield(L, api, "advance_bootstrap_clearance");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, village_id);
			if (lua_pcall(L, 1, 3, 0) != 0)
				return fail("bootstrap clearance advance failed");
			return 3;
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "pending_house_plot");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "template");
		const std::string pending_template =
				lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
		lua_pop(L, 2);
		lua_getfield(L, api, "plan_plot");
		if (lua_isfunction(L, -1) && !pending_template.empty()) {
			lua_pushvalue(L, village_id);
			lua_pushlstring(L, pending_template.data(), pending_template.size());
			lua_pushboolean(L, true);
			if (lua_pcall(L, 3, 3, 0) != 0)
				return fail("pending starter house planning failed");
			return 3;
		}
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "building_wood");
	const std::string wood =
			lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "default:wood";
	lua_pop(L, 1);
	lua_getfield(L, api, "_house_plank_templates");
	if (!lua_istable(L, -1))
		return fail("no starter house template");
	lua_getfield(L, -1, wood.c_str());
	if (lua_type(L, -1) != LUA_TSTRING)
		return fail("no starter house template");
	std::string house_template = lua_tostring(L, -1);
	lua_pop(L, 2);
	lua_getfield(L, village, "projects");
	if (lua_istable(L, -1)) {
		const int projects = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "complete");
				const bool complete = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				lua_getfield(L, -1, "template");
				const char *name =
						lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
				const bool starter =
						std::string_view(name).rfind("starter_house", 0) == 0;
				lua_pop(L, 1);
				if (!complete && starter) {
					lua_settop(L, base);
					lua_pushnil(L);
					lua_pushliteral(L, "starter housing is already under construction");
					return 2;
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	std::vector<std::string> family;
	lua_getfield(L, api, "house_layout_alternatives");
	if (lua_isfunction(L, -1)) {
		lua_pushlstring(L, house_template.data(), house_template.size());
		if (lua_pcall(L, 1, 1, 0) != 0)
			return fail("house layout alternatives lookup failed");
		if (lua_istable(L, -1)) {
			const int table = absolute_index(L, -1);
			for (std::size_t i = 1; i <= lua_objlen(L, table); ++i) {
				lua_rawgeti(L, table, static_cast<lua_Integer>(i));
				if (lua_type(L, -1) == LUA_TSTRING)
					family.emplace_back(lua_tostring(L, -1));
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	std::string level_template;
	const bool has_family = family.size() > 1;
	if (has_family) {
		level_template = family[1];
	} else if (house_template.size() > 7 &&
			   house_template.compare(house_template.size() - 7, 7, "_stairs") == 0) {
		level_template = house_template.substr(0, house_template.size() - 7);
	}
	std::vector<std::string> candidates;
	auto add_candidate = [&](const std::string &candidate) {
		if (!candidate.empty() && std::find(candidates.begin(), candidates.end(),
										  candidate) == candidates.end())
			candidates.push_back(candidate);
	};
	auto get_bounds = [&](const std::string &name, lua_Integer rotation, int definition) {
		lua_getfield(L, api, "get_template_bounds");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushlstring(L, name.data(), name.size());
		lua_pushinteger(L, rotation);
		if (definition > 0)
			lua_pushvalue(L, definition);
		else
			lua_pushnil(L);
		if (lua_pcall(L, 3, 1, 0) != 0)
			return false;
		return lua_istable(L, -1);
	};
	if (!level_template.empty()) {
		if (get_bounds(level_template, 0, 0))
			add_candidate(level_template);
		else
			level_template.clear();
		lua_pop(L, 1);
	}
	add_candidate(house_template);
	if (has_family) {
		for (const std::string &variant : family) {
			if (variant != family[1])
				add_candidate(variant);
		}
	}
	const std::pair<int, int> offsets[] = {{6, 0}, {0, 6}, {-9, 0}, {0, -9}, {6, 6},
			{-9, 6}, {6, -9}, {-9, -9}, {15, 0}, {0, 15}, {-15, 0}, {0, -15}, {15, 15},
			{-15, 15}, {15, -15}, {-15, -15}, {24, 0}, {0, 24}, {-24, 0}, {0, -24},
			{24, 12}, {-24, 12}, {24, -12}, {-24, -12}, {12, 24}, {-12, 24}, {12, -24},
			{-12, -24}};
	lua_getfield(L, village, "initial_house_cursor");
	const lua_Integer cursor = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	lua_getfield(L, village, "meeting");
	if (!lua_istable(L, -1))
		return fail("village meeting point is missing");
	const int meeting = absolute_index(L, -1);
	lua_getfield(L, meeting, "x");
	const double meeting_x = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, meeting, "y");
	const double meeting_y = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, meeting, "z");
	const double meeting_z = lua_tonumber(L, -1);
	lua_pop(L, 1);
	struct Bounds
	{
		double min_x, min_y, min_z, max_x, max_y, max_z;
	};
	auto read_bounds = [&](int table, Bounds *bounds) {
		auto read = [&](const char *key, double *value) {
			lua_getfield(L, table, key);
			const bool valid = lua_isnumber(L, -1);
			if (valid)
				*value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			return valid;
		};
		return read("min_x", &bounds->min_x) && read("min_y", &bounds->min_y) &&
			   read("min_z", &bounds->min_z) && read("max_x", &bounds->max_x) &&
			   read("max_y", &bounds->max_y) && read("max_z", &bounds->max_z);
	};
	auto overlaps = [](double x, double y, double z, const Bounds &a, double ox,
							double oy, double oz, const Bounds &b) {
		return x + a.max_x >= ox + b.min_x && x + a.min_x <= ox + b.max_x &&
			   y + a.max_y >= oy + b.min_y && y + a.min_y - 1.0 <= oy + b.max_y &&
			   z + a.max_z >= oz + b.min_z && z + a.min_z <= oz + b.max_z;
	};
	const int project_table = [&]() {
		lua_getfield(L, village, "projects");
		return absolute_index(L, -1);
	}();
	const int resource_areas = [&]() {
		lua_getfield(L, village, "resource_areas");
		return absolute_index(L, -1);
	}();
	for (int plot = 0; plot < 2; ++plot) {
		const lua_Integer cursor_offset =
				((cursor % static_cast<lua_Integer>(std::size(offsets))) +
						static_cast<lua_Integer>(std::size(offsets))) %
				static_cast<lua_Integer>(std::size(offsets));
		const auto &offset = offsets[(cursor_offset + plot) % std::size(offsets)];
		const double origin_x = meeting_x + offset.first;
		const double origin_y = meeting_y;
		const double origin_z = meeting_z + offset.second;
		for (const std::string &candidate : candidates) {
			lua_createtable(L, 0, 3);
			const int origin = absolute_index(L, -1);
			lua_pushnumber(L, origin_x);
			lua_setfield(L, origin, "x");
			lua_pushnumber(L, origin_y);
			lua_setfield(L, origin, "y");
			lua_pushnumber(L, origin_z);
			lua_setfield(L, origin, "z");
			std::vector<std::pair<lua_Integer, Bounds>> layouts;
			lua_getfield(L, api, "house_layout_candidates");
			if (lua_isfunction(L, -1)) {
				lua_pushlstring(L, candidate.data(), candidate.size());
				lua_pushvalue(L, origin);
				if (lua_pcall(L, 2, 1, 0) != 0)
					return fail("house layout candidate lookup failed");
			}
			if (lua_istable(L, -1)) {
				const int choices = absolute_index(L, -1);
				for (std::size_t i = 1; i <= lua_objlen(L, choices); ++i) {
					lua_rawgeti(L, choices, static_cast<lua_Integer>(i));
					if (lua_istable(L, -1)) {
						const int layout = absolute_index(L, -1);
						lua_getfield(L, layout, "rotation");
						const lua_Integer rotation =
								lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
						lua_pop(L, 1);
						lua_getfield(L, layout, "bounds");
						Bounds bounds{};
						const bool valid = lua_istable(L, -1) &&
										   read_bounds(absolute_index(L, -1), &bounds);
						lua_pop(L, 1);
						if (!valid)
							return fail("starter house bounds unavailable");
						layouts.emplace_back(rotation, bounds);
					}
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
				if (!get_bounds(candidate, 0, 0))
					return fail("starter house bounds unavailable");
				Bounds bounds{};
				const bool valid = read_bounds(absolute_index(L, -1), &bounds);
				lua_pop(L, 1);
				if (!valid)
					return fail("starter house bounds unavailable");
				layouts.emplace_back(0, bounds);
			}
			bool clearance_ready = false;
			Bounds clearance_bounds{};
			for (const auto &[rotation, bounds] : layouts) {
				bool free = true;
				if (lua_istable(L, resource_areas)) {
					lua_pushnil(L);
					while (lua_next(L, resource_areas) != 0) {
						if (lua_istable(L, -1)) {
							const int area = absolute_index(L, -1);
							lua_getfield(L, area, "min");
							const int minimum = absolute_index(L, -1);
							lua_getfield(L, area, "max");
							const int maximum = absolute_index(L, -1);
							const double min_x = number_field(L, minimum, "x");
							const double min_y = number_field(L, minimum, "y");
							const double min_z = number_field(L, minimum, "z");
							const double max_x = number_field(L, maximum, "x");
							const double max_y = number_field(L, maximum, "y");
							const double max_z = number_field(L, maximum, "z");
							lua_pop(L, 2);
							Bounds area_bounds{min_x, min_y, min_z, max_x, max_y, max_z};
							if (overlaps(origin_x, origin_y, origin_z, bounds, 0, 0, 0,
										area_bounds))
								free = false;
						}
						lua_pop(L, 1);
						if (!free) {
							lua_pop(L, 1);
							break;
						}
					}
				}
				if (free && lua_istable(L, project_table)) {
					lua_pushnil(L);
					while (lua_next(L, project_table) != 0) {
						if (lua_istable(L, -1)) {
							const int project = absolute_index(L, -1);
							if (!field_truthy(project, "complete")) {
								lua_getfield(L, project, "origin");
								if (lua_istable(L, -1)) {
									const int project_origin = absolute_index(L, -1);
									const double px =
											number_field(L, project_origin, "x");
									const double py =
											number_field(L, project_origin, "y");
									const double pz =
											number_field(L, project_origin, "z");
									lua_pop(L, 1);
									lua_getfield(L, project, "template");
									const std::string project_template =
											lua_type(L, -1) == LUA_TSTRING
													? lua_tostring(L, -1)
													: "";
									lua_pop(L, 1);
									lua_getfield(L, project, "rotation");
									const lua_Integer project_rotation =
											lua_isnumber(L, -1) ? lua_tointeger(L, -1)
																: 0;
									lua_pop(L, 1);
									lua_getfield(L, project, "template_definition");
									const int definition = absolute_index(L, -1);
									if (get_bounds(project_template, project_rotation,
												definition)) {
										Bounds occupied{};
										if (read_bounds(
													absolute_index(L, -1), &occupied) &&
												overlaps(origin_x, origin_y, origin_z,
														bounds, px, py, pz, occupied))
											free = false;
										lua_pop(L, 1);
									} else {
										lua_pop(L, 1);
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
					std::set<std::string> existing_ids;
					if (lua_istable(L, project_table)) {
						lua_pushnil(L);
						while (lua_next(L, project_table) != 0) {
							if (lua_type(L, -2) == LUA_TSTRING)
								existing_ids.emplace(lua_tostring(L, -2));
							else if (lua_type(L, -2) == LUA_TNUMBER)
								existing_ids.emplace(std::to_string(lua_tonumber(L, -2)));
							lua_pop(L, 1);
						}
					}
					int job_ref = LUA_REFNIL;
					if (free) {
						lua_getfield(L, api, "add_build_project");
						if (!lua_isfunction(L, -1))
							return fail("starter house project admission is unavailable");
						lua_pushvalue(L, village_id);
						lua_pushlstring(L, candidate.data(), candidate.size());
						lua_pushvalue(L, origin);
						lua_pushlstring(L, actor.data(), actor.size());
						lua_pushinteger(L, rotation);
						lua_pushnil(L);
						lua_pushnil(L);
						lua_pushnil(L);
						lua_pushboolean(L, true);
						if (lua_pcall(L, 9, 1, 0) != 0)
							return fail("starter house project admission failed");
						job_ref = luaL_ref(L, LUA_REGISTRYINDEX);
					}
					const char *updated_fields[] = {"projects"};
					if (!push_village(updated_fields, 1) || !lua_istable(L, -1)) {
						if (job_ref != LUA_REFNIL)
							luaL_unref(L, LUA_REGISTRYINDEX, job_ref);
						return fail("village unavailable after starter house admission");
					}
					lua_getfield(L, -1, "projects");
					const int updated_projects = absolute_index(L, -1);
					bool created = false;
					if (lua_istable(L, updated_projects)) {
						lua_pushnil(L);
						while (!created && lua_next(L, updated_projects) != 0) {
							std::string id;
							if (lua_type(L, -2) == LUA_TSTRING)
								id = lua_tostring(L, -2);
							else if (lua_type(L, -2) == LUA_TNUMBER)
								id = std::to_string(lua_tonumber(L, -2));
							if (existing_ids.count(id) == 0 && lua_istable(L, -1)) {
								lua_getfield(L, -1, "complete");
								created = !lua_toboolean(L, -1);
								lua_pop(L, 1);
							}
							lua_pop(L, 1);
						}
					}
					lua_pop(L, 2);
					if (created) {
						if (job_ref == LUA_REFNIL)
							lua_pushnil(L);
						else
							lua_rawgeti(L, LUA_REGISTRYINDEX, job_ref);
						if (job_ref != LUA_REFNIL)
							luaL_unref(L, LUA_REGISTRYINDEX, job_ref);
						lua_createtable(L, 0, 3);
						lua_pushnumber(L, origin_x);
						lua_setfield(L, -2, "x");
						lua_pushnumber(L, origin_y);
						lua_setfield(L, -2, "y");
						lua_pushnumber(L, origin_z);
						lua_setfield(L, -2, "z");
						return 2;
					}
					if (job_ref != LUA_REFNIL)
						luaL_unref(L, LUA_REGISTRYINDEX, job_ref);
					if (free && rotation == 0) {
						clearance_ready = true;
						clearance_bounds = bounds;
					}
					if (clearance_ready) {
						lua_getfield(L, api, "start_bootstrap_clearance");
						if (lua_isfunction(L, -1)) {
							lua_pushvalue(L, village_id);
							lua_createtable(L, 0, 3);
							lua_pushnumber(L, origin_x);
							lua_setfield(L, -2, "x");
							lua_pushnumber(L, origin_y);
							lua_setfield(L, -2, "y");
							lua_pushnumber(L, origin_z);
							lua_setfield(L, -2, "z");
							lua_pushlstring(L, candidate.data(), candidate.size());
							lua_createtable(L, 0, 6);
							const char *keys[] = {
									"min_x", "min_y", "min_z", "max_x", "max_y", "max_z"};
							const double values[] = {clearance_bounds.min_x,
									clearance_bounds.min_y, clearance_bounds.min_z,
									clearance_bounds.max_x, clearance_bounds.max_y,
									clearance_bounds.max_z};
							for (std::size_t i = 0; i < std::size(keys); ++i) {
								lua_pushnumber(L, values[i]);
								lua_setfield(L, -2, keys[i]);
							}
							lua_pushnil(L);
							lua_pushboolean(L, true);
							if (lua_pcall(L, 6, 1, 0) != 0)
								return fail("bootstrap clearance start failed");
							const bool started = lua_toboolean(L, -1) != 0;
							lua_pop(L, 1);
							if (started) {
								lua_settop(L, base);
								lua_pushnil(L);
								lua_pushliteral(L, "clearing starter plot");
								return 2;
							}
						} else {
							lua_pop(L, 1);
						}
					}
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			}
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_village_store_set_village_fields");
			lua_remove(L, -2);
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, village_id);
				lua_createtable(L, 0, 1);
				const lua_Integer next_cursor = ((cursor % 28) + 28) % 28;
				lua_pushinteger(L, (next_cursor + 2) % 28);
				lua_setfield(L, -2, "initial_house_cursor");
				if (lua_pcall(L, 2, 1, 0) != 0)
					return fail("starter house survey cursor save failed");
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
			if (!level_template.empty())
				house_template = level_template;
			lua_settop(L, base);
			lua_getfield(L, api, "plan_plot");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, village_id);
				lua_pushlstring(L, house_template.data(), house_template.size());
				lua_pushboolean(L, true);
				if (lua_pcall(L, 3, 3, 0) != 0)
					return fail("fallback starter house planning failed");
				return 3;
			}
			lua_pop(L, 1);
			return fail("no starter house plot found in this survey");
		}
	}
	return fail("no starter house plot found in this survey");
}
