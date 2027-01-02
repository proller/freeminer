// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_auto_resident_spawn_position(lua_State *L)
{
	luaL_checkstack(L, 16, "native automatic resident spawn stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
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
		lua_pushnil(L);
		return 1;
	}
	const v3pos_t feet(x, y, z);
	const v3pos_t positions[] = {v3pos_t(x, y - 1, z), feet, v3pos_t(x, y + 1, z)};
	const char *actors[] = {"", lua_tostring(L, 2)};
	auto call_predicate = [&](const char *function, const v3pos_t &pos, const char *actor,
								  bool missing) {
		const int base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, function);
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, base);
			return missing;
		}
		push_v3pos(L, pos);
		int arguments = 1;
		if (actor) {
			lua_pushstring(L, actor);
			++arguments;
		}
		if (lua_pcall(L, arguments, 1, 0) != 0) {
			lua_settop(L, base);
			return missing;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_settop(L, base);
		return result;
	};
	for (const v3pos_t &pos : positions) {
		if (!call_predicate("native_mob_safe_node_position", pos, nullptr, false)) {
			lua_pushnil(L);
			return 1;
		}
		for (const char *actor : actors) {
			if (call_predicate("is_protected", pos, actor, true)) {
				lua_pushnil(L);
				return 1;
			}
		}
	}
	auto get_node = [&](const v3pos_t &pos) {
		const int base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "get_node_or_nil");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, base);
			return false;
		}
		push_v3pos(L, pos);
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
			lua_settop(L, base);
			return false;
		}
		const int node = absolute_index(L, -1);
		std::string name;
		const bool valid = read_string(L, node, "name", &name) && name != "ignore";
		if (valid) {
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "registered_nodes");
			lua_remove(L, -2);
			if (!lua_istable(L, -1)) {
				lua_settop(L, base);
				return false;
			}
			lua_getfield(L, -1, name.c_str());
			lua_remove(L, -2);
			if (!lua_istable(L, -1)) {
				lua_settop(L, base);
				return false;
			}
		}
		lua_settop(L, base);
		return valid;
	};
	if (!get_node(positions[0]) || !get_node(positions[1]) || !get_node(positions[2])) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_node_or_nil");
	lua_remove(L, -2);
	push_v3pos(L, positions[0]);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, -1, "name");
	const char *floor_name_text = lua_tostring(L, -1);
	const std::string floor_name = floor_name_text ? floor_name_text : "";
	lua_pop(L, 2);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_nodes");
	lua_remove(L, -2);
	lua_getfield(L, -1, floor_name.c_str());
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, -1, "walkable");
	const bool walkable = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, -1, "damage_per_second");
	const double damage = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_settop(L, base);
	if (!walkable || !std::isfinite(damage) || damage > 0.0) {
		lua_pushnil(L);
		return 1;
	}
	for (int index = 1; index <= 2; ++index) {
		const int node_base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "get_node_or_nil");
		lua_remove(L, -2);
		push_v3pos(L, positions[index]);
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
			lua_settop(L, node_base);
			lua_pushnil(L);
			return 1;
		}
		lua_getfield(L, -1, "name");
		const char *name_text = lua_tostring(L, -1);
		const std::string name = name_text ? name_text : "";
		lua_pop(L, 1);
		const bool is_air = name == "air";
		if (!is_air) {
			lua_pushcfunction(L, l_native_village_removable_flora);
			lua_pushvalue(L, -2);
			if (lua_pcall(L, 1, 1, 0) != 0 || !lua_toboolean(L, -1)) {
				lua_settop(L, node_base);
				lua_pushnil(L);
				return 1;
			}
			lua_pop(L, 1);
		}
		lua_settop(L, node_base);
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_objects_inside_radius");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, static_cast<double>(y) + 0.4);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
	lua_pushnumber(L, 0.75);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pushnil(L);
		return 1;
	}
	const bool occupied = lua_istable(L, -1) && lua_objlen(L, -1) > 0;
	lua_pop(L, 1);
	if (occupied) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, static_cast<double>(y) + 0.4);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_stock_targets(lua_State *L)
{
	luaL_checkstack(L, 12, "native automatic village stock target stack");
	if (!lua_isnoneornil(L, 1) && !lua_istable(L, 1))
		return luaL_error(L, "invalid automatic village woodlot");
	if (!lua_isnoneornil(L, 2) && !lua_isstring(L, 2))
		return luaL_error(L, "invalid stored building wood");
	if (!lua_isnoneornil(L, 3) && !lua_isstring(L, 3))
		return luaL_error(L, "invalid forestry sapling");
	if (!lua_isnoneornil(L, 4) && !lua_isboolean(L, 4))
		return luaL_error(L, "invalid bootstrap target mode");
	const bool bootstrap = lua_toboolean(L, 4) != 0;
	const int woodlot = lua_isnoneornil(L, 1) ? 0 : absolute_index(L, 1);
	const char *saved_wood_text = lua_tostring(L, 2);
	std::string building_wood = "default:wood";
	std::string woodlot_item;
	std::string woodlot_sapling;
	if (woodlot) {
		read_string(L, woodlot, "item", &woodlot_item);
		read_string(L, woodlot, "sapling", &woodlot_sapling);
	}
	const std::array<std::pair<std::string_view, std::string_view>, 5> woods = {{
			{"default:tree", "default:wood"},
			{"default:jungletree", "default:junglewood"},
			{"default:pine_tree", "default:pine_wood"},
			{"default:acacia_tree", "default:acacia_wood"},
			{"default:aspen_tree", "default:aspen_wood"},
	}};
	for (const auto &[tree, plank] : woods) {
		if (woodlot_item == tree)
			building_wood = plank;
		if (saved_wood_text && std::string_view(saved_wood_text) == plank)
			building_wood = plank;
	}
	const char *fallback_sapling_text = lua_tostring(L, 3);
	const std::string fallback_sapling =
			fallback_sapling_text ? fallback_sapling_text : "";
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	const int registered_items = absolute_index(L, -1);
	lua_newtable(L);
	const int targets = absolute_index(L, -1);
	auto has_item = [&](const std::string &name) {
		lua_getfield(L, registered_items, name.c_str());
		const bool result = !lua_isnil(L, -1);
		lua_pop(L, 1);
		return result;
	};
	auto add_target = [&](const std::string &name, lua_Integer base,
							  lua_Integer per_resident) {
		if (name.empty())
			return;
		lua_createtable(L, 0, 2);
		lua_pushinteger(L, base);
		lua_setfield(L, -2, "base");
		lua_pushinteger(L, per_resident);
		lua_setfield(L, -2, "per_resident");
		lua_setfield(L, targets, name.c_str());
	};
	if (bootstrap) {
		add_target("default:cobble", 38, 0);
		add_target("farming:bread", 6, 3);
		add_target("farming:seed_wheat", 2, 1);
		if (has_item("default:sapling"))
			add_target("default:sapling", 2, 0);
	} else {
		add_target("default:stone", 8, 0);
		add_target("default:cobble", 38, 0);
		add_target("default:torch", 2, 0);
		add_target("farming:bread", 6, 3);
		add_target("farming:seed_wheat", 2, 1);
	}
	if (has_item("stairs:stair_cobble"))
		add_target("stairs:stair_cobble", 1, 0);
	if (has_item("doors:door_wood"))
		add_target("doors:door_wood", 1, 0);
	if (!bootstrap && has_item("default:stick"))
		add_target("default:stick", 4, 0);
	if (bootstrap || has_item(building_wood))
		add_target(building_wood, 16, 0);
	const std::array<std::pair<std::string_view, lua_Integer>, 7> ores = {{
			{"default:coal_lump", 4},
			{"default:iron_lump", 2},
			{"default:copper_lump", 2},
			{"default:tin_lump", 2},
			{"default:gold_lump", 1},
			{"default:mese_crystal", 1},
			{"default:diamond", 1},
	}};
	if (!bootstrap) {
		for (const auto &[name, count] : ores) {
			const std::string item(name);
			if (has_item(item))
				add_target(item, count, 0);
		}
	}
	const std::array<std::pair<std::string_view, lua_Integer>, 4> ingots = {{
			{"default:steel_ingot", 2},
			{"default:copper_ingot", 2},
			{"default:tin_ingot", 2},
			{"default:gold_ingot", 1},
	}};
	if (!bootstrap) {
		for (const auto &[name, count] : ingots) {
			const std::string item(name);
			if (has_item(item))
				add_target(item, count, 0);
		}
	}
	if (woodlot) {
		add_target(woodlot_item, 4, 0);
		add_target(woodlot_sapling, 2, 0);
	} else if (!bootstrap && has_item(fallback_sapling)) {
		add_target(fallback_sapling, 2, 0);
	}
	lua_remove(L, registered_items);
	lua_pushlstring(L, building_wood.data(), building_wood.size());
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_auto_ensure_inventory_count(lua_State *L)
{
	luaL_checkstack(L, 12, "native automatic inventory count stack");
	if (!lua_isuserdata(L, 1) && !lua_istable(L, 1))
		return luaL_error(L, "invalid automatic village inventory");
	luaL_checktype(L, 2, LUA_TSTRING);
	const lua_Integer wanted = luaL_checkinteger(L, 3);
	if (wanted <= 0) {
		lua_pushboolean(L, true);
		return 1;
	}
	const char *name_text = lua_tostring(L, 2);
	const std::string name = name_text ? name_text : "";
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, name.c_str());
	const bool registered = !lua_isnil(L, -1);
	lua_pop(L, 2);
	if (!registered) {
		lua_pushboolean(L, true);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_getfield(L, 1, "get_list");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "main");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const int list = absolute_index(L, -1);
	lua_Integer count = 0;
	lua_pushnil(L);
	while (lua_next(L, list) != 0) {
		const int stack = absolute_index(L, -1);
		lua_getfield(L, stack, "get_name");
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushvalue(L, stack);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		const char *stack_name = lua_tostring(L, -1);
		const bool matches = stack_name && name == stack_name;
		lua_pop(L, 1);
		if (matches) {
			lua_getfield(L, stack, "get_count");
			if (!lua_isfunction(L, -1)) {
				lua_settop(L, base);
				lua_pushboolean(L, false);
				return 1;
			}
			lua_pushvalue(L, stack);
			if (lua_pcall(L, 1, 1, 0) != 0 || !lua_isnumber(L, -1)) {
				lua_settop(L, base);
				lua_pushboolean(L, false);
				return 1;
			}
			const lua_Integer stack_count = lua_tointeger(L, -1);
			lua_pop(L, 1);
			if (stack_count > 0 &&
					count <= std::numeric_limits<lua_Integer>::max() - stack_count)
				count += stack_count;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	if (count >= wanted) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string stack_text = name + " " + std::to_string(wanted - count);
	lua_pushlstring(L, stack_text.data(), stack_text.size());
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_isnil(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const int item_stack = absolute_index(L, -1);
	lua_getfield(L, 1, "add_item");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "main");
	lua_pushvalue(L, item_stack);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_provision_bootstrap_inventory(
		lua_State *L)
{
	luaL_checkstack(L, 12, "native automatic bootstrap inventory stack");
	if ((!lua_isuserdata(L, 1) && !lua_istable(L, 1)) || !lua_istable(L, 2) ||
			(!lua_isnoneornil(L, 3) && !lua_istable(L, 3)))
		return luaL_error(L, "invalid automatic bootstrap inventory arguments");
	const int base = lua_gettop(L);
	auto ensure_count = [&](const char *name, lua_Integer count) {
		lua_pushcfunction(L, l_native_village_auto_ensure_inventory_count);
		lua_pushvalue(L, 1);
		lua_pushstring(L, name);
		lua_pushinteger(L, count);
		if (lua_pcall(L, 3, 1, 0) != 0)
			return false;
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		const char *name = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : nullptr;
		const double count_value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : -1.0;
		if (!name || !std::isfinite(count_value) ||
				std::floor(count_value) != count_value || count_value < 0.0 ||
				count_value > static_cast<double>(
									  std::numeric_limits<lua_Integer>::max() / 3)) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		if (!ensure_count(name, static_cast<lua_Integer>(count_value * 3.0))) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pop(L, 1);
	}
	const std::array<std::pair<std::string_view, lua_Integer>, 12> supplies = {{
			{"farming:bread", 18},
			{"farming:seed_wheat", 6},
			{"farming:hoe_wood", 1},
			{"default:pick_wood", 1},
			{"default:axe_wood", 1},
			{"default:torch", 4},
			{"default:furnace", 1},
			{"default:coal_lump", 4},
			{"default:water_source", 1},
			{"default:gravel", 4},
			{"default:stone", 4},
			{"default:sapling", 2},
	}};
	for (const auto &[name, count] : supplies) {
		const std::string item(name);
		if (!ensure_count(item.c_str(), count)) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
	}
	if (lua_istable(L, 3)) {
		std::string sapling;
		if (read_string(L, 3, "sapling", &sapling) && !ensure_count(sapling.c_str(), 2)) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_resident_retry_feet(lua_State *L)
{
	luaL_checkstack(L, 14, "native automatic resident retry stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	const lua_Integer version = luaL_optinteger(L, 4, 0);
	const char *id = lua_tostring(L, 3);
	const std::string_view id_view(id);
	if (id_view.size() != 10 || id_view.substr(0, 9) != "resident_" || id_view[9] < '1' ||
			id_view[9] > '3') {
		lua_pushnil(L);
		return 1;
	}
	const int index = id_view[9] - '0';
	lua_getfield(L, 1, "bootstrap_stockpile_pending");
	const bool pending = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (pending) {
		lua_getfield(L, 1, "bootstrap_stockpile_resident");
		const char *assigned = lua_tostring(L, -1);
		const bool allowed = assigned ? std::string_view(assigned) == id_view
									  : id_view == "resident_1";
		lua_pop(L, 1);
		if (!allowed) {
			lua_pushnil(L);
			return 1;
		}
	}
	auto read_position = [L](int table, v3pos_t *position) {
		auto read_axis = [L, table](const char *name, pos_t *value) {
			lua_getfield(L, table, name);
			const double number = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1e30;
			const bool valid = std::isfinite(number) && std::floor(number) == number &&
							   std::abs(number) < MAX_MAP_GENERATION_LIMIT - 8;
			if (valid)
				*value = static_cast<pos_t>(number);
			lua_pop(L, 1);
			return valid;
		};
		return read_axis("x", &position->X) && read_axis("y", &position->Y) &&
			   read_axis("z", &position->Z);
	};
	v3pos_t center(0, 0, 0);
	if (!read_position(2, &center)) {
		lua_pushnil(L);
		return 1;
	}
	const pos_t z_offset = version == 2 ? -2 : -6;
	v3pos_t feet(static_cast<pos_t>(center.X + index - 2), center.Y,
			static_cast<pos_t>(center.Z + z_offset));
	lua_getfield(L, 1, "bootstrap_home");
	if (lua_istable(L, -1)) {
		v3pos_t home(0, 0, 0);
		if (read_position(absolute_index(L, -1), &home))
			feet = v3pos_t(static_cast<pos_t>(home.X + index - 2), home.Y,
					static_cast<pos_t>(home.Z + z_offset));
	}
	lua_pop(L, 1);
	bool found_standing = false;
	if (pending) {
		lua_getfield(L, 1, "jobs");
		if (lua_istable(L, -1)) {
			const int jobs = absolute_index(L, -1);
			const lua_Integer count = static_cast<lua_Integer>(lua_objlen(L, jobs));
			for (lua_Integer i = 1; i <= count && !found_standing; ++i) {
				lua_rawgeti(L, jobs, i);
				if (lua_istable(L, -1)) {
					const int job = absolute_index(L, -1);
					lua_getfield(L, job, "kind");
					const char *kind = lua_tostring(L, -1);
					const bool is_build = kind && std::string_view(kind) == "build";
					lua_pop(L, 1);
					lua_getfield(L, job, "managed_adapter");
					const char *adapter = lua_tostring(L, -1);
					const bool is_bootstrap =
							adapter && std::string_view(adapter) == "bootstrap_stockpile";
					lua_pop(L, 1);
					if (is_build && is_bootstrap) {
						lua_getfield(L, job, "standing");
						if (lua_istable(L, -1))
							found_standing = read_position(absolute_index(L, -1), &feet);
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, feet.X);
	lua_setfield(L, -2, "x");
	lua_pushinteger(L, feet.Y);
	lua_setfield(L, -2, "y");
	lua_pushinteger(L, feet.Z);
	lua_setfield(L, -2, "z");
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_auto_retry_site(lua_State *L)
{
	luaL_checkstack(L, 12, "native automatic village retry selection stack");
	if ((!lua_isuserdata(L, 1) && !lua_istable(L, 1)) || !lua_istable(L, 2) ||
			!lua_istable(L, 3))
		return luaL_error(L, "invalid automatic village retry selection arguments");
	const lua_Integer player_cursor = luaL_checkinteger(L, 4);
	luaL_checktype(L, 5, LUA_TSTRING);
	const int top = lua_gettop(L);
	const lua_Integer player_count = static_cast<lua_Integer>(lua_objlen(L, 3));
	if (player_count <= 0) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushinteger(L, 0);
		return 3;
	}
	const lua_Integer player_index = player_cursor % player_count + 1;
	lua_rawgeti(L, 3, player_index);
	const int player = absolute_index(L, -1);
	lua_getfield(L, player, "get_pos");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, top);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushinteger(L, player_index);
		return 3;
	}
	lua_pushvalue(L, player);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, top);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushinteger(L, player_index);
		return 3;
	}
	const int player_position = absolute_index(L, -1);
	auto read_axis = [L](int table, const char *name, double *value) {
		lua_getfield(L, table, name);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	double player_x = 0.0, player_z = 0.0;
	if (!read_axis(player_position, "x", &player_x) ||
			!read_axis(player_position, "z", &player_z)) {
		lua_settop(L, top);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushinteger(L, player_index);
		return 3;
	}
	const char *cursor_text = lua_tostring(L, 5);
	const std::string cursor = cursor_text ? cursor_text : "";
	std::string first, next;
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
			const int center = absolute_index(L, -1);
			double x = 0.0, y = 0.0, z = 0.0;
			if (read_axis(center, "x", &x) && read_axis(center, "y", &y) &&
					read_axis(center, "z", &z) &&
					(player_x - x) * (player_x - x) + (player_z - z) * (player_z - z) <=
							96.0 * 96.0) {
				const int base = lua_gettop(L);
				const int id_index = absolute_index(L, -2);
				const char *id_text = lua_tostring(L, id_index);
				lua_getfield(L, 1, "get_string");
				if (lua_isfunction(L, -1)) {
					lua_pushvalue(L, 1);
					const std::string key =
							std::string("auto_site:") + (id_text ? id_text : "");
					lua_pushlstring(L, key.data(), key.size());
					if (lua_pcall(L, 2, 1, 0) == 0) {
						const char *intent = lua_tostring(L, -1);
						if (intent && *intent) {
							const std::string id = id_text ? id_text : "";
							if (first.empty() || id < first)
								first = id;
							if (id > cursor && (next.empty() || id < next))
								next = id;
						}
					}
				}
				lua_settop(L, base);
			}
		}
		lua_pop(L, 1);
	}
	const std::string &selected = next.empty() ? first : next;
	if (selected.empty()) {
		lua_pushnil(L);
	} else {
		lua_pushlstring(L, selected.data(), selected.size());
	}
	lua_pushvalue(L, player_position);
	lua_pushinteger(L, player_index);
	return 3;
}

int ModApiFmVillagePlanning::l_native_village_auto_retry_resident(lua_State *L)
{
	luaL_checkstack(L, 18, "native automatic resident retry stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TSTRING);
	luaL_checktype(L, 6, LUA_TSTRING);
	const int base = lua_gettop(L);
	auto fail = [&]() {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	};
	lua_getfield(L, 1, "get");
	if (!lua_isfunction(L, -1))
		return fail();
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
		return fail();
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1))
		return fail();
	lua_getfield(L, -1, lua_tostring(L, 4));
	if (!lua_istable(L, -1))
		return fail();
	const int resident = absolute_index(L, -1);
	lua_getfield(L, resident, "spawned");
	const bool spawned = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	bool rejected = false;
	if (spawned) {
		lua_getfield(L, 1, "resident_spawn_rejected");
		if (!lua_isfunction(L, -1))
			return fail();
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, resident);
		if (lua_pcall(L, 3, 1, 0) != 0)
			return fail();
		rejected = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!rejected)
			return fail();
	}
	lua_getfield(L, 1, "get_active_resident");
	if (!lua_isfunction(L, -1))
		return fail();
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 4);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return fail();
	const bool active = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (active)
		return fail();
	lua_pushcfunction(L, l_native_village_auto_resident_retry_feet);
	lua_pushvalue(L, village);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 5);
	if (lua_pcall(L, 4, 1, 0) != 0 || !lua_istable(L, -1))
		return fail();
	const int feet = absolute_index(L, -1);
	lua_pushcfunction(L, l_native_village_auto_resident_spawn_position);
	lua_pushvalue(L, feet);
	lua_pushvalue(L, 6);
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_isnil(L, -1))
		return fail();
	const int spawn_position = absolute_index(L, -1);
	lua_getfield(L, 1, rejected ? "retry_rejected_resident" : "spawn_resident");
	if (!lua_isfunction(L, -1))
		return fail();
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, spawn_position);
	if (lua_pcall(L, 3, 1, 0) != 0)
		return fail();
	const bool inserted = !lua_isnil(L, -1);
	lua_settop(L, base);
	lua_pushboolean(L, inserted);
	return 1;
}
