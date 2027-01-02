// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_forage_reachable(lua_State *L)
{
	luaL_checkstack(L, 12, "native forage reachability stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	double position[3] = {};
	const auto read_axis = [L](int table, const char *name, double *value) {
		lua_getfield(L, table, name);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	if (!read_axis(2, "x", &position[0]) || !read_axis(2, "y", &position[1]) ||
			!read_axis(2, "z", &position[2])) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_inside");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		if (lua_pcall(L, 2, 1, 0) == 0) {
			const bool inside = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (inside) {
				lua_pushboolean(L, true);
				return 1;
			}
		} else {
			lua_pop(L, 1);
		}
	} else {
		lua_pop(L, 1);
	}
	for (const char *anchor_name : {"meeting", "stockpile"}) {
		lua_getfield(L, 1, anchor_name);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int anchor = lua_gettop(L);
		double anchor_position[3] = {};
		const bool valid = read_axis(anchor, "x", &anchor_position[0]) &&
						   read_axis(anchor, "y", &anchor_position[1]) &&
						   read_axis(anchor, "z", &anchor_position[2]);
		lua_pop(L, 1);
		if (!valid)
			continue;
		const double dx = position[0] - anchor_position[0];
		const double dy = position[1] - anchor_position[1];
		const double dz = position[2] - anchor_position[2];
		if (dx * dx + dz * dz <= 48.0 * 48.0 && std::abs(dy) <= 12.0) {
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_forage_stands(lua_State *L)
{
	luaL_checkstack(L, 20, "native forage standing scan stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TTABLE);
	if (!lua_isfunction(L, 4))
		return luaL_error(L, "forage standing callbacks are unavailable");
	if (!lua_isnoneornil(L, 5) && !lua_istable(L, 5))
		return luaL_error(L, "forage node-to-item map must be a table or nil");
	if (!lua_isnoneornil(L, 6) && !lua_isstring(L, 6))
		return luaL_error(L, "forage expected item must be a string or nil");
	const auto axis = [L](const char *name, pos_t &value) {
		lua_getfield(L, 1, name);
		const double n = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1e30;
		const bool ok = std::isfinite(n) && std::floor(n) == n &&
						std::abs(n) < MAX_MAP_GENERATION_LIMIT - 8;
		if (ok)
			value = static_cast<pos_t>(n);
		lua_pop(L, 1);
		return ok;
	};
	pos_t x = 0, y = 0, z = 0;
	if (!axis("x", x) || !axis("y", y) || !axis("z", z)) {
		lua_newtable(L);
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_newtable(L);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const std::string actor = lua_tostring(L, 2);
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
		const bool result = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return result;
	};
	if (lua_istable(L, 5)) {
		const v3pos_t source(x, y, z);
		const MapNode food = map.getNodeTry(source);
		if (food.getContent() == CONTENT_IGNORE) {
			lua_newtable(L);
			return 1;
		}
		const std::string node_name = ndef->get(food).name;
		lua_getfield(L, 5, node_name.c_str());
		const bool mapped = lua_type(L, -1) == LUA_TSTRING &&
							(lua_isnoneornil(L, 6) || std::string_view(lua_tostring(L,
															  -1)) == lua_tostring(L, 6));
		lua_pop(L, 1);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_nodes");
		lua_remove(L, -2);
		lua_getfield(L, -1, node_name.c_str());
		lua_remove(L, -2);
		lua_getfield(L, -1, "on_dig");
		const bool diggable = lua_isfunction(L, -1);
		lua_pop(L, 2);
		if (!mapped || !diggable || protected_at(source, actor.c_str()) ||
				protected_at(source, "")) {
			lua_newtable(L);
			return 1;
		}
	}
	auto standing_reachable = [&](const v3pos_t &pos) {
		lua_pushcfunction(L, l_native_village_forage_reachable);
		lua_pushvalue(L, 3);
		push_v3pos(L, pos);
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool result = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return result;
	};
	if (lua_istable(L, 5) && !standing_reachable(v3pos_t(x, y, z))) {
		lua_newtable(L);
		return 1;
	}
	auto stable_support = [&](const MapNode &node, const v3pos_t &pos) {
		lua_pushvalue(L, 4);
		pushnode(L, node);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_nodes");
		lua_remove(L, -2);
		lua_getfield(L, -1, ndef->get(node).name.c_str());
		lua_remove(L, -2);
		push_v3pos(L, pos);
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool result = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return result;
	};
	lua_createtable(L, 8, 0);
	const int result = lua_gettop(L);
	int index = 1;
	constexpr std::array<std::array<pos_t, 2>, 4> directions{
			{{{1, 0}}, {{-1, 0}}, {{0, 1}}, {{0, -1}}}};
	for (pos_t dy : {static_cast<pos_t>(0), static_cast<pos_t>(-1)}) {
		for (const auto &direction : directions) {
			const v3pos_t stand(x + direction[0], y + dy, z + direction[1]);
			const v3pos_t floor_pos = stand + v3pos_t(0, -1, 0);
			const MapNode feet = map.getNodeTry(stand);
			const MapNode floor = map.getNodeTry(floor_pos);
			const MapNode head = map.getNodeTry(stand + v3pos_t(0, 1, 0));
			if (feet.getContent() == CONTENT_IGNORE ||
					floor.getContent() == CONTENT_IGNORE ||
					head.getContent() == CONTENT_IGNORE ||
					ndef->get(feet).name != "air" || ndef->get(head).name != "air" ||
					!ndef->get(floor).walkable || protected_at(stand, actor.c_str()) ||
					protected_at(stand, "") || !stable_support(floor, floor_pos) ||
					!standing_reachable(stand))
				continue;
			push_v3pos(L, stand);
			lua_rawseti(L, result, index++);
		}
	}
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_scan_forage_nodes(lua_State *L)
{
	luaL_checkstack(L, 12, "native forage node scan stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	if (!lua_isnumber(L, 2) || !std::isfinite(lua_tonumber(L, 2)) ||
			std::floor(lua_tonumber(L, 2)) != lua_tonumber(L, 2))
		return luaL_error(L, "invalid forage scan cursor");
	luaL_checktype(L, 3, LUA_TTABLE);
	if (!lua_isnoneornil(L, 4) && !lua_istable(L, 4))
		return luaL_error(L, "forage fallback map must be a table or nil");
	const auto axis = [L](const char *name, pos_t &value) {
		lua_getfield(L, 1, name);
		const double n = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1e30;
		const bool ok = std::isfinite(n) && std::floor(n) == n &&
						std::abs(n) < MAX_MAP_GENERATION_LIMIT - 64;
		if (ok)
			value = static_cast<pos_t>(n);
		lua_pop(L, 1);
		return ok;
	};
	pos_t center_x = 0, center_y = 0, center_z = 0;
	if (!axis("x", center_x) || !axis("y", center_y) || !axis("z", center_z)) {
		lua_newtable(L);
		lua_pushinteger(L, 1);
		return 2;
	}
	const lua_Number cursor_value = lua_tonumber(L, 2);
	const int cursor =
			cursor_value >= 1 && cursor_value <= 16 ? static_cast<int>(cursor_value) : 1;
	const int x_index = (cursor - 1) % 4;
	const int z_index = (cursor - 1) / 4;
	constexpr std::array<pos_t, 4> offsets{{-12, 12, -36, 36}};
	const pos_t cx = center_x + offsets[x_index];
	const pos_t cz = center_z + offsets[z_index];
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_newtable(L);
		lua_pushinteger(L, cursor % 16 + 1);
		return 2;
	}
	std::map<std::string, bool> selected;
	const std::size_t names_count = lua_objlen(L, 3);
	for (std::size_t i = 1; i <= names_count; ++i) {
		lua_rawgeti(L, 3, static_cast<int>(i));
		if (lua_type(L, -1) == LUA_TSTRING) {
			const std::string name = lua_tostring(L, -1);
			bool fallback = false;
			if (lua_istable(L, 4)) {
				lua_getfield(L, 4, name.c_str());
				fallback = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
			selected[name] = fallback;
		}
		lua_pop(L, 1);
	}
	struct Match
	{
		v3pos_t pos;
		bool fallback;
		std::int64_t distance;
	};
	std::vector<Match> matches;
	Map &map = env->getMap();
	const pos_t min_x = cx - 12, max_x = cx + 12;
	const pos_t min_y = center_y - 8, max_y = center_y + 8;
	const pos_t min_z = cz - 12, max_z = cz + 12;
	for (pos_t x = min_x; x <= max_x; ++x) {
		for (pos_t y = min_y; y <= max_y; ++y) {
			for (pos_t z = min_z; z <= max_z; ++z) {
				const MapNode node = map.getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE)
					continue;
				const std::string &name = env->getGameDef()->ndef()->get(node).name;
				auto selected_node = selected.find(name);
				if (selected_node == selected.end())
					continue;
				const std::int64_t dx = static_cast<std::int64_t>(x) - center_x;
				const std::int64_t dy = static_cast<std::int64_t>(y) - center_y;
				const std::int64_t dz = static_cast<std::int64_t>(z) - center_z;
				matches.push_back({v3pos_t(x, y, z), selected_node->second,
						dx * dx + dy * dy + dz * dz});
			}
		}
	}
	std::sort(matches.begin(), matches.end(), [](const Match &a, const Match &b) {
		if (a.fallback != b.fallback)
			return !a.fallback;
		if (a.distance != b.distance)
			return a.distance < b.distance;
		if (a.pos.X != b.pos.X)
			return a.pos.X < b.pos.X;
		if (a.pos.Y != b.pos.Y)
			return a.pos.Y < b.pos.Y;
		return a.pos.Z < b.pos.Z;
	});
	lua_createtable(L, static_cast<int>(matches.size()), 0);
	for (std::size_t i = 0; i < matches.size(); ++i) {
		push_v3pos(L, matches[i].pos);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_pushinteger(L, cursor % 16 + 1);
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_forage_catalog(lua_State *L)
{
	luaL_checkstack(L, 20, "native forage catalog stack");
	if (!lua_isboolean(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) ||
			(!lua_isnoneornil(L, 6) && !lua_isfunction(L, 6)))
		return luaL_error(L, "invalid native forage catalog arguments");
	struct Definition
	{
		std::string node;
		std::string drop;
		bool fallback = false;
	};
	auto read_definitions = [L](int table) {
		std::vector<Definition> definitions;
		const std::size_t count = lua_objlen(L, table);
		definitions.reserve(count);
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, table, static_cast<int>(i));
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "node");
				const bool has_node = lua_type(L, -1) == LUA_TSTRING;
				const std::string node = has_node ? lua_tostring(L, -1) : "";
				lua_pop(L, 1);
				lua_getfield(L, -1, "drop");
				const bool has_drop = lua_type(L, -1) == LUA_TSTRING;
				const std::string drop = has_drop ? lua_tostring(L, -1) : "";
				lua_pop(L, 1);
				lua_getfield(L, -1, "fallback");
				const bool fallback = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (has_node && has_drop)
					definitions.push_back({node, drop, fallback});
			}
			lua_pop(L, 1);
		}
		return definitions;
	};
	const std::vector<Definition> wild_food = read_definitions(2);
	const std::vector<Definition> wild_resources = read_definitions(3);
	auto registered = [L](const char *registry, const std::string &name) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, registry);
		lua_remove(L, -2);
		lua_getfield(L, -1, name.c_str());
		const bool result = !lua_isnil(L, -1);
		lua_pop(L, 2);
		return result;
	};
	std::map<std::string, double> demand;
	const std::size_t shortage_count = lua_objlen(L, 5);
	for (std::size_t i = 1; i <= shortage_count; ++i) {
		lua_rawgeti(L, 5, static_cast<int>(i));
		const int shortage = lua_gettop(L);
		if (!lua_istable(L, shortage)) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, shortage, "pending_transfers");
		const bool no_pending = lua_isnoneornil(L, -1) ||
								(lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0);
		lua_pop(L, 1);
		lua_getfield(L, shortage, "name");
		const std::string item =
				lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
		lua_pop(L, 1);
		bool is_resource = false;
		for (const Definition &definition : wild_resources) {
			if (definition.drop == item) {
				is_resource = true;
				break;
			}
		}
		if (no_pending && is_resource && lua_isfunction(L, 6)) {
			lua_pushvalue(L, 6);
			lua_pushvalue(L, shortage);
			if (lua_pcall(L, 1, 1, 0) == 0) {
				if (lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0)
					demand[item] = lua_tonumber(L, -1);
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	std::map<std::string, std::string> foods;
	std::map<std::string, bool> fallback;
	for (const Definition &definition : wild_resources)
		fallback[definition.node] = definition.fallback;
	auto add = [&](const std::string &node, const std::string &drop) {
		if (!registered("registered_nodes", node) ||
				!registered("registered_items", drop))
			return;
		foods.emplace(node, drop);
	};
	if (lua_toboolean(L, 1)) {
		for (const Definition &definition : wild_food)
			add(definition.node, definition.drop);
		lua_pushnil(L);
		while (lua_next(L, 4) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING)
				add(lua_tostring(L, -2), lua_tostring(L, -1));
			lua_pop(L, 1);
		}
	}
	for (const Definition &definition : wild_resources) {
		if (demand.find(definition.drop) != demand.end())
			add(definition.node, definition.drop);
	}
	lua_createtable(L, 0, static_cast<int>(foods.size()));
	for (const auto &[node, drop] : foods) {
		lua_pushlstring(L, drop.data(), drop.size());
		lua_setfield(L, -2, node.c_str());
	}
	lua_createtable(L, static_cast<int>(foods.size()), 0);
	int name_index = 1;
	for (const auto &[node, drop] : foods) {
		lua_pushlstring(L, node.data(), node.size());
		lua_rawseti(L, -2, name_index++);
	}
	lua_createtable(L, 0, static_cast<int>(demand.size()));
	for (const auto &[item, amount] : demand) {
		lua_pushnumber(L, amount);
		lua_setfield(L, -2, item.c_str());
	}
	lua_createtable(L, 0, static_cast<int>(fallback.size()));
	for (const auto &[node, is_fallback] : fallback) {
		lua_pushboolean(L, is_fallback);
		lua_setfield(L, -2, node.c_str());
	}
	return 4;
}

int ModApiFmVillagePlanning::l_native_village_forage_routes(lua_State *L)
{
	luaL_checkstack(L, 16, "native forage route stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isnumber(L, 4) || lua_tonumber(L, 3) < 0 || lua_tonumber(L, 4) < 0)
		return luaL_error(L, "invalid forage route arguments");
	const int base = lua_gettop(L);
	const std::size_t count = lua_objlen(L, 2);
	lua_createtable(L, static_cast<int>(count), 0);
	const int targets = lua_gettop(L);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 2, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			return luaL_error(L, "invalid forage route candidate");
		}
		lua_getfield(L, -1, "stand");
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			return luaL_error(L, "forage route candidate has no standing position");
		}
		lua_rawseti(L, targets, static_cast<int>(i));
		lua_pop(L, 1);
	}
	bool routes_valid = false;
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_has_ground_paths");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 1);
		lua_pushvalue(L, targets);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 4);
		lua_pushboolean(L, true);
		if (lua_pcall(L, 5, 1, 0) == 0) {
			const std::size_t route_count = lua_istable(L, -1) ? lua_objlen(L, -1) : 0;
			routes_valid = lua_istable(L, -1) && route_count > 0 &&
						   route_count <= count &&
						   (route_count == count || lua_toboolean(L, -1));
			if (routes_valid) {
				for (std::size_t i = 1; i <= route_count; ++i) {
					lua_rawgeti(L, -1, static_cast<int>(i));
					const bool is_boolean = lua_type(L, -1) == LUA_TBOOLEAN;
					lua_pop(L, 1);
					if (!is_boolean) {
						routes_valid = false;
						break;
					}
				}
			}
			if (routes_valid)
				return 1;
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	} else {
		lua_pop(L, 1);
	}
	if (!routes_valid) {
		lua_createtable(L, static_cast<int>(count), 0);
		const int routes = lua_gettop(L);
		for (std::size_t i = 1; i <= count; ++i) {
			bool reachable = false;
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_mob_has_ground_path");
			lua_remove(L, -2);
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, 1);
				lua_rawgeti(L, targets, static_cast<int>(i));
				lua_pushvalue(L, 3);
				lua_pushvalue(L, 4);
				if (lua_pcall(L, 4, 1, 0) == 0) {
					reachable = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
				} else {
					lua_pop(L, 1);
				}
			} else {
				lua_pop(L, 1);
			}
			lua_pushboolean(L, reachable);
			lua_rawseti(L, routes, static_cast<int>(i));
		}
		return 1;
	}
	lua_settop(L, base);
	lua_newtable(L);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_forage_plan(lua_State *L)
{
	luaL_checkstack(L, 24, "native forage plan stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (!lua_isnoneornil(L, 3) && !lua_istable(L, 3))
		return luaL_error(L, "previous forage area must be a table or nil");
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TSTRING);
	luaL_checktype(L, 6, LUA_TSTRING);
	if (!lua_isboolean(L, 7))
		return luaL_error(L, "forage resource-only flag must be boolean");
	const auto read_axis = [L](int table, const char *name, double *value) {
		lua_getfield(L, table, name);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
						   std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
		if (valid)
			*value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return valid;
	};
	double x = 0, y = 0, z = 0;
	if (!read_axis(4, "x", &x) || !read_axis(4, "y", &y) || !read_axis(4, "z", &z))
		return luaL_error(L, "invalid forage candidate position");
	const bool resource_only = lua_toboolean(L, 7) != 0;
	double residents = 1;
	if (lua_isnumber(L, 8) && std::isfinite(lua_tonumber(L, 8)))
		residents = std::max(1.0, lua_tonumber(L, 8));
	double meal_value = 1;
	if (lua_isnumber(L, 9) && std::isfinite(lua_tonumber(L, 9)))
		meal_value = std::max(1.0, lua_tonumber(L, 9));
	const double target_count = std::floor((residents + 1.0) * 3.0 / meal_value) + 1.0;
	const std::string drop = lua_tostring(L, 5);
	lua_newtable(L);
	const int targets = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		lua_pushvalue(L, -2);
		lua_pushvalue(L, -2);
		lua_rawset(L, targets);
		lua_pop(L, 1);
	}
	bool target_changed = false;
	if (!resource_only) {
		lua_getfield(L, targets, drop.c_str());
		const bool current_table = lua_istable(L, -1);
		double base = 0;
		double per_resident = 0;
		if (current_table) {
			lua_getfield(L, -1, "base");
			if (lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)))
				base = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, -1, "per_resident");
			if (lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)))
				per_resident = lua_tonumber(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (base + per_resident * residents < target_count) {
			const double new_base =
					std::max(base, std::ceil(target_count - per_resident * residents));
			lua_newtable(L);
			const int target = lua_gettop(L);
			if (current_table) {
				lua_getfield(L, targets, drop.c_str());
				const int current = lua_gettop(L);
				lua_pushnil(L);
				while (lua_next(L, current) != 0) {
					lua_pushvalue(L, -2);
					lua_pushvalue(L, -2);
					lua_rawset(L, target);
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			}
			lua_pushnumber(L, new_base);
			lua_setfield(L, target, "base");
			lua_pushnumber(L, per_resident);
			lua_setfield(L, target, "per_resident");
			lua_pushvalue(L, target);
			lua_setfield(L, targets, drop.c_str());
			lua_pop(L, 1);
			target_changed = true;
		}
	}
	bool covered = false;
	if (!lua_isnoneornil(L, 3)) {
		lua_getfield(L, 3, "min");
		const int min_table = lua_gettop(L);
		lua_getfield(L, 3, "max");
		const int max_table = lua_gettop(L);
		double min_x = 1e30, min_y = 1e30, min_z = 1e30;
		double max_x = -1e30, max_y = -1e30, max_z = -1e30;
		const bool valid =
				lua_istable(L, min_table) && lua_istable(L, max_table) &&
				read_axis(min_table, "x", &min_x) && read_axis(min_table, "y", &min_y) &&
				read_axis(min_table, "z", &min_z) && read_axis(max_table, "x", &max_x) &&
				read_axis(max_table, "y", &max_y) && read_axis(max_table, "z", &max_z);
		lua_pop(L, 2);
		if (valid && x >= min_x && x <= max_x && y >= min_y && y <= max_y && z >= min_z &&
				z <= max_z) {
			lua_getfield(L, targets, drop.c_str());
			const bool has_target = !lua_isnil(L, -1);
			lua_pop(L, 1);
			covered = resource_only || has_target;
		}
	}
	// Copy the area sequence and replace the planner-owned auto_forage record.
	const std::size_t area_count = lua_objlen(L, 1);
	lua_createtable(L, static_cast<int>(area_count + 1), 0);
	const int areas = lua_gettop(L);
	int area_index = 1;
	for (std::size_t i = 1; i <= area_count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "id");
			const bool auto_forage =
					lua_type(L, -1) == LUA_TSTRING &&
					std::string_view(lua_tostring(L, -1)) == "auto_forage";
			lua_pop(L, 1);
			if (!auto_forage)
				lua_rawseti(L, areas, area_index++);
			else
				lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}
	if (!covered) {
		lua_createtable(L, 0, 5);
		lua_pushliteral(L, "auto_forage");
		lua_setfield(L, -2, "id");
		lua_pushliteral(L, "wild_food");
		lua_setfield(L, -2, "kind");
		lua_pushvalue(L, 6);
		lua_setfield(L, -2, "actor");
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, x - 2);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, y - 1);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, z - 2);
		lua_setfield(L, -2, "z");
		lua_setfield(L, -2, "min");
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, x + 2);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, y + 2);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, z + 2);
		lua_setfield(L, -2, "z");
		lua_setfield(L, -2, "max");
		lua_rawseti(L, areas, area_index);
	}
	lua_createtable(L, 0, 4);
	lua_pushvalue(L, targets);
	lua_setfield(L, -2, "stock_targets");
	lua_pushboolean(L, target_changed);
	lua_setfield(L, -2, "stock_targets_changed");
	lua_pushboolean(L, covered);
	lua_setfield(L, -2, "covered");
	lua_pushvalue(L, areas);
	lua_setfield(L, -2, "resource_areas");
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_forage_gate(lua_State *L)
{
	luaL_checkstack(L, 20, "native forage gate stack");
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	if (!lua_isnoneornil(L, 4) && !lua_isfunction(L, 4))
		return luaL_error(L, "resident lease lookup must be a function or nil");
	luaL_checktype(L, 5, LUA_TFUNCTION);
	if (!lua_isnumber(L, 6) || !std::isfinite(lua_tonumber(L, 6)) ||
			lua_tonumber(L, 6) < 0)
		return luaL_error(L, "invalid forage resource area limit");
	lua_createtable(L, 0, 3);
	const int result = lua_gettop(L);
	auto set_action = [&](const char *action) {
		lua_pushstring(L, action);
		lua_setfield(L, result, "action");
	};
	const std::size_t area_count = lua_objlen(L, 2);
	int previous = 0;
	for (std::size_t i = 1; i <= area_count; ++i) {
		lua_rawgeti(L, 2, static_cast<int>(i));
		if (lua_istable(L, -1)) {
			const int area = lua_gettop(L);
			lua_getfield(L, area, "kind");
			const bool wild_food = lua_type(L, -1) == LUA_TSTRING &&
								   std::string_view(lua_tostring(L, -1)) == "wild_food";
			lua_pop(L, 1);
			lua_getfield(L, area, "id");
			const bool idle_gather =
					lua_type(L, -1) == LUA_TSTRING &&
					std::string_view(lua_tostring(L, -1)) == "idle_gather";
			const bool auto_forage =
					lua_type(L, -1) == LUA_TSTRING &&
					std::string_view(lua_tostring(L, -1)) == "auto_forage";
			lua_pop(L, 1);
			if (wild_food && !idle_gather) {
				previous = area;
				lua_pushvalue(L, area);
				lua_setfield(L, result, "previous");
				set_action(auto_forage ? "scan" : "manual");
				if (!auto_forage) {
					lua_pushvalue(L, result);
					return 1;
				}
				break;
			}
		}
		lua_pop(L, 1);
	}
	if (!previous && area_count >= static_cast<std::size_t>(lua_tonumber(L, 6))) {
		set_action("full");
		return 1;
	}
	if (previous) {
		lua_getfield(L, previous, "id");
		const int previous_id = lua_gettop(L);
		const std::size_t job_count = lua_objlen(L, 3);
		for (std::size_t i = 1; i <= job_count; ++i) {
			lua_rawgeti(L, 3, static_cast<int>(i));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int job = lua_gettop(L);
			lua_getfield(L, job, "area_id");
			const bool matches = lua_rawequal(L, -1, previous_id) != 0;
			lua_pop(L, 1);
			if (!matches) {
				lua_pop(L, 1);
				continue;
			}
			lua_getfield(L, job, "route_failures");
			const lua_Number failures = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
			lua_pop(L, 1);
			bool active_lease = false;
			lua_getfield(L, job, "resident");
			if (lua_isfunction(L, 4) && lua_type(L, -1) == LUA_TSTRING) {
				lua_pushvalue(L, 4);
				lua_pushvalue(L, 1);
				lua_pushvalue(L, -3);
				if (lua_pcall(L, 2, 1, 0) == 0) {
					if (lua_istable(L, -1)) {
						lua_getfield(L, -1, "id");
						lua_getfield(L, job, "id");
						active_lease = lua_rawequal(L, -1, -2) != 0;
						lua_pop(L, 2);
					}
					lua_pop(L, 1);
				} else {
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
			lua_getfield(L, job, "harvest_phase");
			const bool harvesting = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			lua_getfield(L, job, "depends_on");
			const bool dependent = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (failures < 3 || active_lease || harvesting || dependent) {
				set_action("blocked");
				lua_getfield(L, job, "id");
				lua_setfield(L, result, "job_id");
				lua_pushnumber(L, failures);
				lua_setfield(L, result, "failures");
				lua_pushvalue(L, result);
				return 1;
			}
			lua_getfield(L, job, "kind");
			const bool gather = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "gather";
			lua_pop(L, 1);
			if (!gather) {
				set_action("blocked");
				lua_getfield(L, job, "id");
				lua_setfield(L, result, "job_id");
				lua_pushvalue(L, result);
				return 1;
			}
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_village_store_remove_job");
			lua_remove(L, -2);
			if (!lua_isfunction(L, -1)) {
				lua_pop(L, 1);
				set_action("retire_failed");
				lua_pushvalue(L, result);
				return 1;
			}
			lua_pushvalue(L, 1);
			lua_getfield(L, job, "id");
			if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				set_action("retire_failed");
				lua_pushvalue(L, result);
				return 1;
			}
			lua_pop(L, 1);
			lua_createtable(L, static_cast<int>(area_count), 0);
			const int areas = lua_gettop(L);
			int area_index = 1;
			for (std::size_t j = 1; j <= area_count; ++j) {
				lua_rawgeti(L, 2, static_cast<int>(j));
				if (!lua_istable(L, -1)) {
					lua_pop(L, 1);
					continue;
				}
				lua_getfield(L, -1, "id");
				const bool remove = lua_rawequal(L, -1, previous_id) != 0;
				lua_pop(L, 1);
				if (remove)
					lua_pop(L, 1);
				else
					lua_rawseti(L, areas, area_index++);
			}
			lua_pushvalue(L, 5);
			lua_pushvalue(L, 1);
			lua_pushvalue(L, areas);
			const bool set_ok = lua_pcall(L, 2, 1, 0) == 0 && lua_toboolean(L, -1);
			lua_pop(L, 2);
			if (set_ok) {
				set_action("retired");
				lua_getfield(L, job, "id");
				lua_setfield(L, result, "job_id");
			} else {
				set_action("retire_failed");
			}
			lua_pushvalue(L, result);
			return 1;
		}
		lua_pop(L, 1);
	}
	set_action("scan");
	lua_pushvalue(L, result);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_forage_candidates(lua_State *L)
{
	luaL_checkstack(L, 24, "native forage candidate stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	if (!lua_isfunction(L, 5))
		return luaL_error(L, "forage candidate callbacks are unavailable");
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	lua_createtable(L, 64, 0);
	const int result = lua_gettop(L);
	if (!env)
		return 1;
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const std::size_t count = std::min<std::size_t>(lua_objlen(L, 1), 64);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int position = lua_gettop(L);
		pos_t x = 0, y = 0, z = 0;
		auto read_axis = [&](const char *name, pos_t &value) {
			lua_getfield(L, position, name);
			const double number = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1e30;
			const bool valid = std::isfinite(number) && std::floor(number) == number &&
							   std::abs(number) < MAX_MAP_GENERATION_LIMIT - 8;
			if (valid)
				value = static_cast<pos_t>(number);
			lua_pop(L, 1);
			return valid;
		};
		if (!read_axis("x", x) || !read_axis("y", y) || !read_axis("z", z)) {
			lua_pop(L, 1);
			continue;
		}
		const MapNode food = map.getNodeTry(v3pos_t(x, y, z));
		if (food.getContent() == CONTENT_IGNORE) {
			lua_pop(L, 1);
			continue;
		}
		const std::string node_name = ndef->get(food).name;
		lua_getfield(L, 4, node_name.c_str());
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 2);
			continue;
		}
		const std::string drop = lua_tostring(L, -1);
		lua_pop(L, 1);
		lua_pushcfunction(L, l_native_village_forage_stands);
		lua_pushvalue(L, position);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 5);
		lua_pushvalue(L, 4);
		lua_pushlstring(L, drop.data(), drop.size());
		if (lua_pcall(L, 6, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pop(L, 1);
			continue;
		}
		if (lua_istable(L, -1)) {
			const int stands = lua_gettop(L);
			const std::size_t stand_count = lua_objlen(L, stands);
			for (std::size_t j = 1; j <= stand_count; ++j) {
				lua_rawgeti(L, stands, static_cast<int>(j));
				if (lua_istable(L, -1)) {
					const int stand = lua_gettop(L);
					lua_createtable(L, 0, 3);
					lua_pushvalue(L, position);
					lua_setfield(L, -2, "pos");
					lua_pushlstring(L, drop.data(), drop.size());
					lua_setfield(L, -2, "drop");
					lua_pushvalue(L, stand);
					lua_setfield(L, -2, "stand");
					lua_rawseti(L, result, static_cast<int>(lua_objlen(L, result) + 1));
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		lua_pop(L, 1);
	}
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_forage_resolve(lua_State *L)
{
	luaL_checkstack(L, 20, "native forage route resolution stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (!lua_isnumber(L, 3) || !lua_isnumber(L, 4))
		return luaL_error(L, "invalid forage route bounds");
	luaL_checktype(L, 5, LUA_TFUNCTION);
	const std::size_t count = lua_objlen(L, 2);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_forage_routes");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "native forage route query is unavailable");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	if (lua_pcall(L, 4, 1, 0) != 0)
		return lua_error(L);
	if (!lua_istable(L, -1))
		return luaL_error(L, "native forage route query returned no result");
	const int routes = lua_gettop(L);
	const std::size_t route_count = lua_objlen(L, routes);
	std::size_t checked = 0;
	std::size_t reachable_count = 0;
	std::size_t nearest_blocked = 0;
	for (std::size_t i = 1; i <= route_count; ++i) {
		lua_rawgeti(L, routes, static_cast<int>(i));
		const bool reachable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		++checked;
		if (reachable) {
			++reachable_count;
			lua_pushvalue(L, 5);
			lua_rawgeti(L, 2, static_cast<int>(i));
			if (lua_pcall(L, 1, 2, 0) != 0)
				return lua_error(L);
			const bool handled = lua_toboolean(L, -2) != 0;
			const bool committed = lua_toboolean(L, -1) != 0;
			lua_pop(L, 2);
			if (handled) {
				lua_createtable(L, 0, 4);
				lua_pushboolean(L, true);
				lua_setfield(L, -2, "stop");
				lua_pushboolean(L, committed);
				lua_setfield(L, -2, "result");
				lua_pushinteger(L, static_cast<lua_Integer>(checked));
				lua_setfield(L, -2, "checked");
				lua_pushinteger(L, static_cast<lua_Integer>(reachable_count));
				lua_setfield(L, -2, "reachable");
				return 1;
			}
		} else if (nearest_blocked == 0) {
			nearest_blocked = i;
		}
	}
	lua_createtable(L, 0, 4);
	lua_pushboolean(L, false);
	lua_setfield(L, -2, "stop");
	lua_pushinteger(L, static_cast<lua_Integer>(checked));
	lua_setfield(L, -2, "checked");
	lua_pushinteger(L, static_cast<lua_Integer>(reachable_count));
	lua_setfield(L, -2, "reachable");
	if (nearest_blocked > 0) {
		lua_rawgeti(L, 2, static_cast<int>(nearest_blocked));
		lua_setfield(L, -2, "nearest_blocked");
	}
	(void)count;
	return 1;
}
