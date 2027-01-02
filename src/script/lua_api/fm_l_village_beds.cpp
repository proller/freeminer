// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_needs_common.h"

int ModApiFmVillagePlanning::l_native_village_release_orphan_beds(lua_State *L)
{
	luaL_checkstack(L, 40, "native orphan bed recovery stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING)
		return luaL_error(L, "invalid orphan bed recovery arguments");
	const int api = 1;
	const int village_id = 2;
	if (!call_api(L, api, "_load", {village_id}, 1) || !lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int residents = absolute_index(L, -1);
	lua_getfield(L, village, "beds");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int beds = absolute_index(L, -1);
	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor_index = absolute_index(L, -1);
	lua_pushliteral(L, "");
	const int empty_actor = absolute_index(L, -1);
	auto same_position = [&](int first, int second) {
		first = absolute_index(L, first);
		second = absolute_index(L, second);
		if (!lua_istable(L, first) || !lua_istable(L, second))
			return false;
		double distance_squared = 0.0;
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, first, axis);
			const bool first_valid =
					lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
			const double a = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, second, axis);
			const bool second_valid =
					lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
			const double b = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!first_valid || !second_valid)
				return false;
			const double difference = a - b;
			distance_squared += difference * difference;
		}
		return distance_squared <= 0.0001;
	};
	lua_getfield(L, api, "is_safe_node_position");
	const bool safe_position_available = lua_isfunction(L, -1);
	lua_pop(L, 1);
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "get_node_or_nil");
	const bool node_query_available = lua_isfunction(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, core, "is_protected");
	const bool protection_available = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (!safe_position_available || !node_query_available || !protection_available) {
		lua_pushboolean(L, false);
		return 1;
	}
	bool changed = false;
	lua_pushnil(L);
	while (lua_next(L, residents) != 0) {
		const int resident_id = absolute_index(L, -2);
		const int resident = absolute_index(L, -1);
		if (!lua_istable(L, resident)) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, resident, "bed");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		const int pos = absolute_index(L, -1);
		if (!call_api(L, api, "is_safe_node_position", {pos}, 1))
			return lua_error(L);
		const bool safe = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!safe) {
			lua_pop(L, 2);
			continue;
		}
		if (!call_core(L, "get_node_or_nil", {pos}, 1))
			return lua_error(L);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 3);
			continue;
		}
		const int node = absolute_index(L, -1);
		lua_getfield(L, node, "name");
		const std::string node_name = lua_type(L, -1) == LUA_TSTRING
											  ? std::string(lua_tostring(L, -1))
											  : std::string();
		lua_pop(L, 1);
		bool missing = node_name == "air";
		if (!node_name.empty() && node_name != "ignore") {
			lua_getfield(L, core, "get_item_group");
			const bool group_query_available = lua_isfunction(L, -1);
			lua_pop(L, 1);
			if (group_query_available) {
				lua_pushlstring(L, node_name.data(), node_name.size());
				const int name = absolute_index(L, -1);
				lua_pushliteral(L, "bed");
				const int group = absolute_index(L, -1);
				if (!call_core(L, "get_item_group", {name, group}, 1))
					return lua_error(L);
				missing = !lua_isnumber(L, -1) || lua_tonumber(L, -1) != 1.0;
				lua_pop(L, 3);
			}
		}
		lua_pop(L, 1);
		if (!missing) {
			lua_pop(L, 2);
			continue;
		}
		if (!call_core(L, "is_protected", {pos, actor_index}, 1))
			return lua_error(L);
		const bool owner_protected = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (owner_protected) {
			lua_pop(L, 2);
			continue;
		}
		if (!call_core(L, "is_protected", {pos, empty_actor}, 1))
			return lua_error(L);
		const bool protected_at_all = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (protected_at_all) {
			lua_pop(L, 2);
			continue;
		}
		bool repair_possible = false;
		lua_getfield(L, api, "get_template_cells");
		const bool cells_api_available = lua_isfunction(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, village, "projects");
		const int projects = absolute_index(L, -1);
		if (!cells_api_available) {
			repair_possible = true;
		} else if (lua_istable(L, projects)) {
			lua_pushnil(L);
			while (lua_next(L, projects) != 0) {
				const int project = absolute_index(L, -1);
				if (!lua_istable(L, project)) {
					repair_possible = true;
					lua_pop(L, 2);
					break;
				}
				lua_getfield(L, project, "template");
				const int template_name = absolute_index(L, -1);
				lua_getfield(L, project, "origin");
				const int origin = absolute_index(L, -1);
				bool valid_project = lua_type(L, template_name) == LUA_TSTRING &&
									 lua_istable(L, origin);
				if (valid_project) {
					for (const char *axis : {"x", "y", "z"}) {
						lua_getfield(L, origin, axis);
						valid_project = valid_project && lua_type(L, -1) == LUA_TNUMBER;
						lua_pop(L, 1);
					}
				}
				if (!valid_project) {
					repair_possible = true;
					lua_pop(L, 3);
					lua_pop(L, 1);
					break;
				}
				lua_getfield(L, project, "rotation");
				if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
					lua_pop(L, 1);
					lua_pushinteger(L, 0);
				}
				const int rotation = absolute_index(L, -1);
				lua_getfield(L, project, "template_definition");
				const int definition = absolute_index(L, -1);
				if (!call_api(L, api, "get_template_cells",
							{template_name, rotation, definition}, 1))
					return lua_error(L);
				if (!lua_istable(L, -1)) {
					repair_possible = true;
					lua_pop(L, 5);
					lua_pop(L, 2);
					break;
				}
				const int cells = absolute_index(L, -1);
				lua_pushnil(L);
				while (lua_next(L, cells) != 0) {
					const int cell = absolute_index(L, -1);
					if (!lua_istable(L, cell)) {
						repair_possible = true;
						lua_pop(L, 2);
						break;
					}
					lua_getfield(L, cell, "bed");
					const bool is_bed = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					if (is_bed) {
						lua_getfield(L, cell, "pos");
						const int local_pos = absolute_index(L, -1);
						bool match = lua_istable(L, local_pos);
						for (const char *axis : {"x", "y", "z"}) {
							if (!match)
								break;
							lua_getfield(L, origin, axis);
							const double offset = lua_tonumber(L, -1);
							lua_pop(L, 1);
							lua_getfield(L, local_pos, axis);
							const bool local_valid = lua_isnumber(L, -1);
							const double local = lua_tonumber(L, -1);
							lua_pop(L, 1);
							lua_getfield(L, pos, axis);
							const bool bed_valid = lua_isnumber(L, -1);
							const double absolute = lua_tonumber(L, -1);
							lua_pop(L, 1);
							match = match && local_valid && bed_valid &&
									offset + local == absolute;
						}
						lua_pop(L, 1);
						if (match)
							repair_possible = true;
					}
					lua_pop(L, 1);
					if (repair_possible) {
						lua_pop(L, 1);
						break;
					}
				}
				lua_pop(L, 5);
				if (repair_possible) {
					lua_pop(L, 1);
					lua_pop(L, 1);
					break;
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		if (repair_possible) {
			lua_pop(L, 2);
			continue;
		}
		lua_pushnil(L);
		lua_setfield(L, resident, "bed");
		lua_pushnil(L);
		while (lua_next(L, beds) != 0) {
			const int bed = absolute_index(L, -1);
			if (lua_istable(L, bed)) {
				lua_getfield(L, bed, "pos");
				if (same_position(-1, pos)) {
					lua_pushboolean(L, false);
					lua_setfield(L, bed, "usable");
					lua_getfield(L, bed, "resident");
					const bool same_resident = lua_rawequal(L, -1, resident_id) != 0;
					lua_pop(L, 1);
					if (same_resident) {
						lua_pushnil(L);
						lua_setfield(L, bed, "resident");
					}
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
		changed = true;
		lua_pop(L, 2);
	}
	if (changed) {
		lua_createtable(L, 0, 3);
		lua_pushvalue(L, beds);
		lua_setfield(L, -2, "beds");
		lua_pushvalue(L, residents);
		lua_setfield(L, -2, "residents");
		lua_getfield(L, village, "guest_bed_reservations");
		lua_setfield(L, -2, "guest_bed_reservations");
		const int updates = absolute_index(L, -1);
		if (!call_core(L, "native_village_store_set_village_fields",
					{village_id, updates}, 1))
			return lua_error(L);
		if (!lua_toboolean(L, -1)) {
			lua_pushnil(L);
			lua_pushliteral(L, "could not save orphan bed recovery");
			return 2;
		}
		changed = true;
	}
	lua_pushboolean(L, changed);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_assign_homeless_beds(lua_State *L)
{
	luaL_checkstack(L, 32, "native homeless bed assignment stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING)
		return luaL_error(L, "invalid homeless bed assignment arguments");
	const int api = 1;
	const int village_id = 2;
	if (!call_api(L, api, "_load", {village_id}, 1) || !lua_istable(L, -1)) {
		lua_pushinteger(L, 0);
		return 1;
	}
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1)) {
		lua_pushinteger(L, 0);
		return 1;
	}
	const int residents = absolute_index(L, -1);
	lua_getfield(L, village, "beds");
	if (!lua_istable(L, -1)) {
		lua_pushinteger(L, 0);
		return 1;
	}
	const int beds = absolute_index(L, -1);
	std::vector<std::string> resident_ids;
	lua_pushnil(L);
	while (lua_next(L, residents) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
			lua_getfield(L, -1, "bed");
			const bool homeless = lua_isnil(L, -1);
			lua_pop(L, 1);
			if (homeless)
				resident_ids.emplace_back(lua_tostring(L, -2));
		}
		lua_pop(L, 1);
	}
	std::sort(resident_ids.begin(), resident_ids.end());
	if (resident_ids.empty()) {
		lua_pushinteger(L, 0);
		return 1;
	}
	std::string actor;
	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) == LUA_TSTRING)
		actor = lua_tostring(L, -1);
	else
		lua_pushliteral(L, "");
	const int actor_index = absolute_index(L, -1);
	std::vector<std::string> bed_ids;
	lua_pushnil(L);
	while (lua_next(L, beds) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
			const int bed = absolute_index(L, -1);
			lua_getfield(L, bed, "usable");
			const bool usable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, bed, "resident");
			const bool occupied = !lua_isnil(L, -1) && lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (usable && !occupied) {
				const int bed_id = absolute_index(L, -2);
				if (!call_api(L, api, "guest_bed_is_reserved", {village, bed_id}, 1))
					return lua_error(L);
				const bool reserved = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!reserved)
					bed_ids.emplace_back(lua_tostring(L, bed_id));
			}
		}
		lua_pop(L, 1);
	}
	std::sort(bed_ids.begin(), bed_ids.end());
	auto positions_match = [&](int first, int second) {
		first = absolute_index(L, first);
		second = absolute_index(L, second);
		if (!lua_istable(L, first) || !lua_istable(L, second))
			return false;
		double distance_squared = 0.0;
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, first, axis);
			const bool first_valid =
					lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
			const double a = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, second, axis);
			const bool second_valid =
					lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
			const double b = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!first_valid || !second_valid)
				return false;
			const double difference = a - b;
			distance_squared += difference * difference;
		}
		return distance_squared <= 0.0001;
	};
	std::size_t next_resident = 0;
	lua_Integer assigned = 0;
	for (const std::string &bed_id_text : bed_ids) {
		if (next_resident >= resident_ids.size())
			break;
		lua_pushlstring(L, bed_id_text.data(), bed_id_text.size());
		lua_gettable(L, beds);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int bed = absolute_index(L, -1);
		lua_getfield(L, bed, "pos");
		const int bed_pos = absolute_index(L, -1);
		if (!lua_istable(L, bed_pos)) {
			lua_pop(L, 2);
			continue;
		}
		bool claimed = false;
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "bed");
				if (!lua_isnil(L, -1) && positions_match(-1, bed_pos))
					claimed = true;
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
			if (claimed) {
				lua_pop(L, 1);
				break;
			}
		}
		if (!claimed) {
			lua_pushlstring(L, bed_id_text.data(), bed_id_text.size());
			const int bed_id = absolute_index(L, -1);
			if (!call_api(L, api, "guest_bed_is_reserved", {village, bed_id}, 1))
				return lua_error(L);
			const bool reserved = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_pop(L, 1);
			if (!reserved) {
				if (!call_api(L, api, "inspect_bed", {village, bed, actor_index}, 1))
					return lua_error(L);
				const bool inspected = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (inspected) {
					const std::string &resident_id_text = resident_ids[next_resident++];
					lua_pushlstring(L, resident_id_text.data(), resident_id_text.size());
					lua_gettable(L, residents);
					if (lua_istable(L, -1)) {
						const int resident = absolute_index(L, -1);
						lua_pushlstring(
								L, resident_id_text.data(), resident_id_text.size());
						lua_setfield(L, bed, "resident");
						lua_createtable(L, 0, 3);
						for (const char *axis : {"x", "y", "z"}) {
							lua_getfield(L, bed_pos, axis);
							lua_setfield(L, -2, axis);
						}
						lua_setfield(L, resident, "bed");
						++assigned;
					}
					lua_pop(L, 1);
				}
			}
		}
		lua_pop(L, 2);
	}
	if (assigned > 0) {
		lua_createtable(L, 0, 3);
		lua_pushvalue(L, beds);
		lua_setfield(L, -2, "beds");
		lua_pushvalue(L, residents);
		lua_setfield(L, -2, "residents");
		lua_getfield(L, village, "guest_bed_reservations");
		lua_setfield(L, -2, "guest_bed_reservations");
		const int updates = absolute_index(L, -1);
		if (!call_core(L, "native_village_store_set_village_fields",
					{village_id, updates}, 1) ||
				!lua_toboolean(L, -1)) {
			lua_pushinteger(L, 0);
			return 1;
		}
	}
	lua_pushinteger(L, assigned);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_create_settlement(lua_State *L)
{
	luaL_checkstack(L, 24, "native settlement creation stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3) ||
			lua_type(L, 5) != LUA_TSTRING)
		return luaL_error(L, "invalid settlement creation arguments");
	const int api = 1;
	const int village_id = 2;
	const int meeting = 3;
	const int stockpile = 4;
	const int actor = 5;
	const int beds = 6;
	auto fail = [&](const std::string &message) {
		lua_pushboolean(L, false);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	if (!call_api(L, api, "create", {village_id, meeting, stockpile}, 2))
		return lua_error(L);
	if (!lua_toboolean(L, -2))
		return 2;
	lua_pop(L, 2);
	lua_pushnil(L);
	const int no_boundary = absolute_index(L, -1);
	lua_pushinteger(L, 4);
	const int population_cap = absolute_index(L, -1);
	if (!call_api(L, api, "configure_village",
				{village_id, actor, no_boundary, population_cap}, 1) ||
			!lua_toboolean(L, -1))
		return fail("invalid settlement");
	lua_pop(L, 1);
	if (!call_api(L, api, "bind_stockpile", {village_id, actor}, 1) ||
			!lua_toboolean(L, -1))
		return fail("invalid settlement");
	lua_pop(L, 1);
	const int loop_base = lua_gettop(L);
	const std::array<const char *, 3> roles = {"lumberjack", "farmer", "guard"};
	for (int index = 1; index <= 3; ++index) {
		bool supplied_bed = false;
		if (lua_istable(L, beds)) {
			lua_rawgeti(L, beds, index);
			supplied_bed = lua_istable(L, -1);
		} else {
			lua_pushnil(L);
		}
		if (!supplied_bed) {
			lua_pop(L, 1);
			lua_createtable(L, 0, 3);
			for (const char *axis : {"x", "y", "z"}) {
				lua_getfield(L, meeting, axis);
				double coordinate = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
				lua_pop(L, 1);
				if (axis[0] == 'x')
					coordinate += static_cast<double>(index + 1);
				lua_pushnumber(L, coordinate);
				lua_setfield(L, -2, axis);
			}
		}
		const int bed = absolute_index(L, -1);
		const std::string resident_id = "resident_" + std::to_string(index);
		lua_pushlstring(L, resident_id.data(), resident_id.size());
		const int resident = absolute_index(L, -1);
		lua_pushstring(L, roles[static_cast<std::size_t>(index - 1)]);
		const int role = absolute_index(L, -1);
		if (!call_api(L, api, "add_resident", {village_id, resident, bed, role}, 1) ||
				!lua_toboolean(L, -1))
			return fail("invalid starter bed");
		lua_pop(L, 1);
		lua_getfield(L, meeting, "x");
		const double x = lua_tonumber(L, -1) + static_cast<double>(index);
		lua_pop(L, 1);
		lua_getfield(L, meeting, "y");
		const double y = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, meeting, "z");
		const double z = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, x);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, y);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, z);
		lua_setfield(L, -2, "z");
		const int requested_spawn = absolute_index(L, -1);
		if (!call_api(L, api, "find_standing", {requested_spawn, actor}, 1))
			return lua_error(L);
		if (!lua_istable(L, -1))
			return fail("resident registered; spawn deferred for " + resident_id);
		const int standing = absolute_index(L, -1);
		lua_createtable(L, 0, 3);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, standing, axis);
			double coordinate = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (axis[0] == 'y')
				coordinate += 0.9;
			lua_pushnumber(L, coordinate);
			lua_setfield(L, -2, axis);
		}
		const int spawn = absolute_index(L, -1);
		if (!call_api(L, api, "spawn_resident", {village_id, resident, spawn}, 1) ||
				!lua_toboolean(L, -1))
			return fail("resident registered; spawn deferred for " + resident_id);
		lua_settop(L, loop_base);
	}
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "registered_items");
	const int registered_items = absolute_index(L, -1);
	lua_createtable(L, 0, 8);
	const int targets = absolute_index(L, -1);
	auto set_target = [&](const char *name, int base, int per_resident) {
		lua_createtable(L, 0, 2);
		lua_pushinteger(L, base);
		lua_setfield(L, -2, "base");
		lua_pushinteger(L, per_resident);
		lua_setfield(L, -2, "per_resident");
		lua_setfield(L, targets, name);
	};
	set_target("default:tree", 4, 1);
	set_target("default:sapling", 1, 0);
	set_target("default:cobble", 38, 0);
	set_target("default:wood", 16, 0);
	set_target("farming:seed_wheat", 2, 1);
	set_target("farming:bread", 3, 0);
	for (const auto &optional :
			{std::pair{"stairs:stair_cobble", 1}, std::pair{"doors:door_wood", 1}}) {
		lua_pushstring(L, optional.first);
		lua_gettable(L, registered_items);
		const bool registered = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (registered)
			set_target(optional.first, optional.second, 0);
	}
	if (!call_api(L, api, "set_stock_targets", {village_id, targets}, 1))
		return lua_error(L);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_configure(lua_State *L)
{
	luaL_checkstack(L, 24, "native village configure stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 5) != LUA_TNUMBER)
		return luaL_error(L, "invalid village policy arguments");
	const int api = 1;
	const int village_id = 2;
	const int actor = 3;
	const int boundary_arg = 4;
	const int cap_arg = 5;
	auto reject = [&](const char *message) {
		lua_pushboolean(L, false);
		lua_pushstring(L, message);
		return 2;
	};
	const std::size_t actor_length = lua_objlen(L, actor);
	const double cap = lua_tonumber(L, cap_arg);
	if (actor_length == 0 || actor_length > 64 || !std::isfinite(cap) ||
			std::floor(cap) != cap || cap < 1.0 || cap > 128.0)
		return reject("invalid village policy");
	if (!call_api(L, api, "_load", {village_id}, 1) || !lua_istable(L, -1))
		return reject("invalid village policy");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "population_cap_base");
	const bool has_base = lua_type(L, -1) == LUA_TNUMBER;
	double base = has_base ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (has_base && !std::isfinite(base))
		return reject("invalid village policy");
	if (!has_base) {
		lua_getfield(L, village, "sectors");
		lua_Integer sector_count = 0;
		if (lua_istable(L, -1)) {
			lua_pushnil(L);
			while (lua_next(L, -2) != 0) {
				++sector_count;
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		base = std::max(1.0, cap - static_cast<double>(sector_count) * 4.0);
	}
	lua_createtable(L, 0, 4);
	const int updates = absolute_index(L, -1);
	lua_pushvalue(L, actor);
	lua_setfield(L, updates, "setup_actor");
	lua_pushnumber(L, cap);
	lua_setfield(L, updates, "population_cap");
	lua_getfield(L, village, "food");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_createtable(L, 0, 2);
		lua_pushinteger(L, 0);
		lua_setfield(L, -2, "healthy_checks");
		lua_pushinteger(L, 0);
		lua_setfield(L, -2, "meals");
	}
	lua_setfield(L, updates, "food");
	if (!has_base) {
		lua_pushnumber(L, base);
		lua_setfield(L, updates, "population_cap_base");
	}
	if (lua_toboolean(L, boundary_arg)) {
		if (!lua_istable(L, boundary_arg))
			return reject("invalid village policy");
		lua_getfield(L, boundary_arg, "min");
		const int min_arg = absolute_index(L, -1);
		lua_getfield(L, boundary_arg, "max");
		const int max_arg = absolute_index(L, -1);
		if (!call_api(L, api, "_position", {min_arg}, 1) || !lua_istable(L, -1))
			return reject("invalid village policy");
		const int minimum = absolute_index(L, -1);
		if (!call_api(L, api, "_position", {max_arg}, 1) || !lua_istable(L, -1))
			return reject("invalid village policy");
		const int maximum = absolute_index(L, -1);
		lua_getfield(L, village, "meeting");
		const int meeting = absolute_index(L, -1);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, minimum, axis);
			const bool min_valid =
					lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
			const double min_value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, maximum, axis);
			const bool max_valid =
					lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
			const double max_value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, meeting, axis);
			const bool meeting_valid =
					lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
			const double meeting_value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!min_valid || !max_valid || !meeting_valid || min_value > max_value ||
					max_value - min_value > 128.0 ||
					std::abs(meeting_value - min_value) > 128.0 ||
					std::abs(meeting_value - max_value) > 128.0)
				return reject("invalid village policy");
			if ((axis[0] == 'x' || axis[0] == 'z') &&
					(meeting_value < min_value || meeting_value > max_value))
				return reject("invalid village policy");
		}
		lua_createtable(L, 0, 2);
		lua_pushvalue(L, minimum);
		lua_setfield(L, -2, "min");
		lua_pushvalue(L, maximum);
		lua_setfield(L, -2, "max");
		lua_setfield(L, updates, "boundary");
	}
	if (!call_core(
				L, "native_village_store_set_village_fields", {village_id, updates}, 1) ||
			!lua_toboolean(L, -1))
		return reject("village storage unavailable");
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_set_entrance(lua_State *L)
{
	luaL_checkstack(L, 24, "native village entrance stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING)
		return luaL_error(L, "invalid village entrance arguments");
	const int base = lua_gettop(L);
	const int api = 1;
	const int village_id = 2;
	const int entrance = 3;
	const int actor = 4;
	auto reject = [&](const char *message) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushstring(L, message);
		return 2;
	};
	if (lua_objlen(L, actor) == 0)
		return reject("invalid village entrance");
	if (!call_api(L, api, "_position", {entrance}, 1) || !lua_istable(L, -1))
		return reject("invalid village entrance");
	const int position = absolute_index(L, -1);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		lua_pop(L, 1);
		if (!valid)
			return reject("invalid village entrance");
	}
	if (!call_api(L, api, "_load", {village_id}, 1) || !lua_istable(L, -1))
		return reject("unknown village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "setup_actor");
	const bool authorized =
			lua_type(L, -1) == LUA_TSTRING && lua_type(L, actor) == LUA_TSTRING &&
			std::string_view(lua_tostring(L, -1)) == lua_tostring(L, actor);
	lua_pop(L, 1);
	if (!authorized)
		return reject("invalid village entrance");
	lua_getfield(L, api, "inside_village");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village);
		lua_pushvalue(L, position);
		if (lua_pcall(L, 2, 1, 0) != 0)
			return lua_error(L);
		const bool inside = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!inside)
			return reject("invalid village entrance");
	} else {
		lua_pop(L, 1);
	}
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, position);
	lua_setfield(L, -2, "entrance");
	const int updates = absolute_index(L, -1);
	if (!call_core(
				L, "native_village_store_set_village_fields", {village_id, updates}, 1) ||
			!lua_toboolean(L, -1))
		return reject("village storage unavailable");
	lua_pop(L, 1);
	lua_pushliteral(L, "entrance");
	const int field_name = absolute_index(L, -1);
	if (!call_core(L, "native_village_store_field", {village_id, field_name}, 1) ||
			!lua_istable(L, -1))
		return reject("village entrance commit could not be verified");
	const int committed = absolute_index(L, -1);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, committed, axis);
		const double actual = lua_isnumber(L, -1)
									  ? lua_tonumber(L, -1)
									  : std::numeric_limits<double>::quiet_NaN();
		lua_pop(L, 1);
		lua_getfield(L, position, axis);
		const double expected = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(actual) || std::abs(actual - expected) > 0.01)
			return reject("village entrance commit could not be verified");
	}
	lua_pushboolean(L, true);
	return 1;
}
