// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_auto_queue_tool_if_missing(lua_State *L)
{
	luaL_checkstack(L, 16, "native automatic tool job reconciliation stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	const int actor_type = lua_type(L, 4);
	if (actor_type != LUA_TSTRING && actor_type != LUA_TTABLE &&
			actor_type != LUA_TUSERDATA)
		return luaL_error(L, "invalid automatic tool job actor");
	if (actor_type == LUA_TSTRING && lua_objlen(L, 4) > 64)
		return luaL_error(L, "invalid automatic tool job actor");
	luaL_checktype(L, 5, LUA_TSTRING);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushstring(L, message);
		return 2;
	};
	lua_getfield(L, 1, "_load");
	if (!lua_isfunction(L, -1))
		return fail("village state loader is unavailable");
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1))
		return fail("could not load village state");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, jobs) != 0) {
			bool matches = false;
			if (lua_istable(L, -1)) {
				const int job = absolute_index(L, -1);
				lua_getfield(L, job, "kind");
				matches = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "fetch_tool";
				lua_pop(L, 1);
				auto same_string = [L, job](const char *field, int expected) {
					lua_getfield(L, job, field);
					const char *actual = lua_tostring(L, -1);
					const char *wanted = lua_tostring(L, expected);
					const bool equal =
							actual && wanted &&
							std::string_view(actual) == std::string_view(wanted);
					lua_pop(L, 1);
					return equal;
				};
				matches = matches && same_string("resident", 3) && same_string("tool", 5);
			}
			lua_pop(L, 1);
			if (matches) {
				lua_settop(L, base);
				lua_pushboolean(L, true);
				return 1;
			}
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, 1, "queue_tool_pickup");
	if (!lua_isfunction(L, -1))
		return fail("tool pickup queue is unavailable");
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 5);
	if (lua_pcall(L, 4, 2, 0) != 0)
		return fail("tool pickup queue failed");
	const bool queued = !lua_isnil(L, -2) && lua_toboolean(L, -2);
	const char *error = lua_tostring(L, -1);
	const std::string message = error ? error : "tool pickup queue rejected the request";
	lua_settop(L, base);
	lua_pushboolean(L, queued);
	if (queued)
		return 1;
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_site_candidates(lua_State *L)
{
	const double x_value = luaL_checknumber(L, 1);
	const double z_value = luaL_checknumber(L, 2);
	const double near_y_value = luaL_checknumber(L, 3);
	if (!std::isfinite(x_value) || !std::isfinite(z_value) ||
			!std::isfinite(near_y_value) || std::floor(x_value) != x_value ||
			std::floor(z_value) != z_value ||
			std::abs(x_value) > MAX_MAP_GENERATION_LIMIT - 32 ||
			std::abs(z_value) > MAX_MAP_GENERATION_LIMIT - 32 ||
			std::abs(near_y_value) > MAX_MAP_GENERATION_LIMIT - 32) {
		lua_newtable(L);
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_newtable(L);
		return 1;
	}
	const pos_t x = static_cast<pos_t>(x_value);
	const pos_t z = static_cast<pos_t>(z_value);
	const pos_t center_y = static_cast<pos_t>(std::floor(near_y_value));
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	lua_createtable(L, 33, 0);
	const int result = lua_gettop(L);
	int result_index = 1;
	for (pos_t y = center_y + 16; y >= center_y - 16; --y) {
		const v3pos_t floor_pos(x, y - 1, z);
		const MapNode floor = map.getNodeTry(floor_pos);
		if (floor.getContent() == CONTENT_IGNORE)
			continue;
		const ContentFeatures &definition = ndef->get(floor);
		bool stable = definition.walkable && definition.damage_per_second <= 0 &&
					  definition.liquid_type == LIQUID_NONE;
		if (lua_isfunction(L, 4)) {
			lua_pushvalue(L, 4);
			pushnode(L, floor);
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "registered_nodes");
			lua_remove(L, -2);
			lua_getfield(L, -1, definition.name.c_str());
			lua_remove(L, -2);
			push_v3pos(L, floor_pos);
			if (lua_pcall(L, 3, 1, 0) != 0)
				return lua_error(L);
			stable = lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		if (!stable)
			continue;
		push_v3pos(L, v3pos_t(x, y, z));
		lua_rawseti(L, result, result_index++);
	}
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_find_site(lua_State *L)
{
	// Reuse the native stable-ground enumeration, then apply the optional
	// mod-defined acceptance predicate in candidate order.
	l_native_village_site_candidates(L);
	const int candidates = lua_gettop(L);
	const int accept = 5;
	if (!lua_isfunction(L, accept)) {
		lua_rawgeti(L, candidates, 1);
		return 1;
	}
	const std::size_t count = lua_objlen(L, candidates);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, candidates, i);
		const int candidate = lua_gettop(L);
		lua_pushvalue(L, accept);
		lua_pushvalue(L, candidate);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const bool accepted = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (accepted)
			return 1;
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_find_starter_plant_site(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checktype(L, 4, LUA_TTABLE);
	if (!lua_isnoneornil(L, 5) && !lua_isfunction(L, 5))
		return luaL_error(L, "starter plant-site callback must be a function or nil");
	if (!lua_isfunction(L, 6) || !lua_isfunction(L, 7))
		return luaL_error(L, "starter plant-site route callbacks are unavailable");
	const auto read_axis = [L](const char *name, pos_t &value) {
		lua_getfield(L, 1, name);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
						   std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1) &&
						   std::abs(lua_tonumber(L, -1)) < MAX_MAP_GENERATION_LIMIT - 32;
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
		lua_pushnil(L);
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const std::string actor = lua_tostring(L, 2);
	const int base = lua_gettop(L);
	auto protected_at = [&](const v3pos_t &pos, const char *name) {
		const int stack_base = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "is_protected");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, stack_base);
			return true;
		}
		push_v3pos(L, pos);
		lua_pushstring(L, name);
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_settop(L, stack_base);
			return true;
		}
		const bool protected_node = lua_toboolean(L, -1) != 0;
		lua_settop(L, stack_base);
		return protected_node;
	};
	auto accepted = [&](const v3pos_t &base_pos) {
		if (!lua_isfunction(L, 5))
			return true;
		lua_pushvalue(L, 5);
		push_v3pos(L, base_pos);
		push_v3pos(L, base_pos + v3pos_t(0, 3, 0));
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	constexpr std::array<pos_t, 7> vertical_offsets{{0, 2, -2, 4, -4, 8, -8}};
	for (pos_t radius = 2; radius <= 16; ++radius) {
		for (pos_t dx = -radius; dx <= radius; ++dx) {
			for (pos_t dz = -radius; dz <= radius; ++dz) {
				if (std::max(std::abs(dx), std::abs(dz)) != radius)
					continue;
				for (pos_t dy : vertical_offsets) {
					const v3pos_t candidate(center_x + dx, center_y + dy, center_z + dz);
					const v3pos_t support_pos = candidate + v3pos_t(0, -1, 0);
					const MapNode support = map.getNodeTry(support_pos);
					if (support.getContent() == CONTENT_IGNORE)
						continue;
					const ContentFeatures &support_def = ndef->get(support);
					if (!support_def.walkable || support_def.damage_per_second > 0 ||
							support_def.liquid_type != LIQUID_NONE)
						continue;
					bool clear = true;
					for (pos_t dy_clear = 0; dy_clear <= 3; ++dy_clear) {
						const v3pos_t pos = candidate + v3pos_t(0, dy_clear, 0);
						if (std::abs(pos.X) >= MAX_MAP_GENERATION_LIMIT - 32 ||
								std::abs(pos.Y) >= MAX_MAP_GENERATION_LIMIT - 32 ||
								std::abs(pos.Z) >= MAX_MAP_GENERATION_LIMIT - 32 ||
								protected_at(pos, actor.c_str()) ||
								protected_at(pos, "")) {
							clear = false;
							break;
						}
						const MapNode node = map.getNodeTry(pos);
						if (node.getContent() == CONTENT_IGNORE) {
							clear = false;
							break;
						}
						const ContentFeatures &definition = ndef->get(node);
						const bool is_air = definition.name == "air";
						if (!is_air && !definition.buildable_to) {
							clear = false;
							break;
						}
					}
					if (!clear || !accepted(candidate))
						continue;

					lua_pushvalue(L, 6);
					push_v3pos(L, candidate);
					lua_pushvalue(L, 2);
					lua_pushinteger(L, 2);
					if (lua_pcall(L, 3, 1, 0) != 0) {
						lua_pop(L, 1);
						continue;
					}
					if (!lua_istable(L, -1)) {
						lua_pop(L, 1);
						continue;
					}
					const int standing = lua_gettop(L);
					lua_pushvalue(L, 7);
					lua_pushvalue(L, 4);
					lua_createtable(L, 1, 0);
					lua_pushvalue(L, standing);
					lua_rawseti(L, -2, 1);
					lua_pushinteger(L, 1);
					lua_pushinteger(L, 2);
					const bool route_ok = lua_pcall(L, 4, 1, 0) == 0;
					const bool reachable =
							route_ok && !lua_isnil(L, -1) && lua_toboolean(L, -1) != 0;
					lua_settop(L, standing - 1);
					if (!reachable)
						continue;
					push_v3pos(L, candidate);
					return 1;
				}
			}
		}
	}
	lua_settop(L, base);
	lua_pushnil(L);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_scan_woodlot(lua_State *L)
{
	luaL_checkstack(L, 24, "native woodlot scan stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	if (!lua_isnumber(L, 4) || !std::isfinite(lua_tonumber(L, 4)) ||
			lua_tonumber(L, 4) < 0 || lua_tonumber(L, 4) > 70000 ||
			std::floor(lua_tonumber(L, 4)) != lua_tonumber(L, 4))
		return luaL_error(L, "invalid woodlot scan cursor");
	if (!lua_istable(L, 5) || !lua_isfunction(L, 6) || !lua_isfunction(L, 7))
		return luaL_error(L, "woodlot route callbacks are unavailable");
	if (!lua_isnoneornil(L, 8) && !lua_isfunction(L, 8))
		return luaL_error(L, "woodlot plant-site callback must be a function or nil");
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
	pos_t cx = 0, cy = 0, cz = 0;
	if (!axis("x", cx) || !axis("y", cy) || !axis("z", cz)) {
		lua_createtable(L, 0, 1);
		lua_pushliteral(L, "complete");
		lua_setfield(L, -2, "action");
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	Map &map = env->getMap();
	const NodeDefManager *ndef = env->getGameDef()->ndef();
	const std::string actor = lua_tostring(L, 2);
	const std::string preferred = lua_tostring(L, 3);
	const std::size_t start = static_cast<std::size_t>(lua_tonumber(L, 4));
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
	constexpr std::array<pos_t, 7> offsets{{0, 2, -2, 4, -4, 8, -8}};
	struct Candidate
	{
		v3pos_t base;
		pos_t length;
		std::string tree, sapling;
		bool planted;
	};
	std::vector<Candidate> found;
	std::size_t probe = 0;
	for (pos_t radius = 2; radius <= 48; ++radius) {
		for (pos_t dx = -radius; dx <= radius; ++dx)
			for (pos_t dz = -radius; dz <= radius; ++dz) {
				if (std::max(std::abs(dx), std::abs(dz)) != radius)
					continue;
				for (pos_t dy : offsets) {
					++probe;
					if (probe <= start || probe > start + 8192)
						continue;
					const v3pos_t p(cx + dx, cy + dy, cz + dz);
					const MapNode n = map.getNodeTry(p);
					if (n.getContent() == CONTENT_IGNORE)
						continue;
					const std::string name = ndef->get(n).name;
					std::string tree = name, sapling;
					bool planted = false;
					if (name == "default:sapling") {
						tree = "default:tree";
						sapling = name;
						planted = true;
					} else if (name == "default:junglesapling") {
						tree = "default:jungletree";
						sapling = name;
						planted = true;
					} else if (name == "default:pine_sapling") {
						tree = "default:pine_tree";
						sapling = name;
						planted = true;
					} else if (name == "default:acacia_sapling") {
						tree = "default:acacia_tree";
						sapling = name;
						planted = true;
					} else if (name == "default:aspen_sapling") {
						tree = "default:aspen_tree";
						sapling = name;
						planted = true;
					} else if (name == "default:tree")
						sapling = "default:sapling";
					else if (name == "default:jungletree")
						sapling = "default:junglesapling";
					else if (name == "default:pine_tree")
						sapling = "default:pine_sapling";
					else if (name == "default:acacia_tree")
						sapling = "default:acacia_sapling";
					else if (name == "default:aspen_tree")
						sapling = "default:aspen_sapling";
					else
						continue;
					if (!preferred.empty() && tree != preferred)
						continue;
					v3pos_t base = p;
					if (!planted)
						for (int i = 0; i < 3; ++i) {
							const MapNode below =
									map.getNodeTry(base + v3pos_t(0, -1, 0));
							if (below.getContent() == CONTENT_IGNORE ||
									ndef->get(below).name != name)
								break;
							base.Y--;
						}
					pos_t length = planted ? 4 : 0;
					bool too_tall = false;
					if (!planted)
						for (pos_t y = 0; y <= 3; ++y) {
							const MapNode trunk = map.getNodeTry(base + v3pos_t(0, y, 0));
							if (trunk.getContent() == CONTENT_IGNORE) {
								too_tall = true;
								break;
							}
							if (ndef->get(trunk).name != name)
								break;
							if (++length > 3) {
								too_tall = true;
								break;
							}
						}
					const MapNode support = map.getNodeTry(base + v3pos_t(0, -1, 0));
					if (support.getContent() == CONTENT_IGNORE ||
							!ndef->get(support).walkable ||
							ndef->get(support).damage_per_second > 0 ||
							protected_at(base, actor.c_str()) || protected_at(base, ""))
						continue;
					bool clear = true;
					for (pos_t y = 0; y < length; ++y) {
						const v3pos_t pos = base + v3pos_t(0, y, 0);
						if (protected_at(pos, actor.c_str()) || protected_at(pos, "")) {
							clear = false;
							break;
						}
					}
					if (clear && planted)
						for (pos_t y = 1; y <= 3; ++y) {
							const v3pos_t pos = base + v3pos_t(0, y, 0);
							const MapNode above = map.getNodeTry(pos);
							if (above.getContent() == CONTENT_IGNORE ||
									(ndef->get(above).name != "air" &&
											!ndef->get(above).buildable_to) ||
									protected_at(pos, actor.c_str()) ||
									protected_at(pos, "")) {
								clear = false;
								break;
							}
						}
					if (!clear)
						continue;
					if (lua_isfunction(L, 8)) {
						lua_pushvalue(L, 8);
						push_v3pos(L, base);
						push_v3pos(L, base + v3pos_t(0, 3, 0));
						if (lua_pcall(L, 2, 1, 0) != 0) {
							lua_pop(L, 1);
							continue;
						}
						const bool accepted = lua_toboolean(L, -1);
						lua_pop(L, 1);
						if (!accepted)
							continue;
					}
					if (too_tall)
						continue;
					found.push_back({base, length, tree, sapling, planted});
				}
			}
		if (probe >= start + 8192)
			break;
	}
	// Route filtering is still delegated to the engine's existing path API.
	std::size_t route_checks = 0;
	for (const Candidate &c : found) {
		if (route_checks++ >= 16)
			break;
		lua_pushvalue(L, 6);
		push_v3pos(L, c.planted ? c.base : c.base + v3pos_t(0, c.length - 1, 0));
		lua_pushvalue(L, 2);
		lua_pushinteger(L, 2);
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_pop(L, 1);
			continue;
		}
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int standing = lua_gettop(L);
		lua_pushvalue(L, 7);
		lua_pushvalue(L, 5);
		lua_createtable(L, 1, 0);
		lua_pushvalue(L, standing);
		lua_rawseti(L, -2, 1);
		lua_pushinteger(L, 1);
		lua_pushinteger(L, 2);
		if (lua_pcall(L, 4, 1, 0) != 0) {
			lua_settop(L, standing - 1);
			continue;
		}
		const bool reachable = !lua_isnil(L, -1) && lua_toboolean(L, -1);
		lua_settop(L, standing - 1);
		if (!reachable)
			continue;
		lua_createtable(L, 0, 7);
		lua_pushliteral(L, "found");
		lua_setfield(L, -2, "action");
		lua_createtable(L, 0, 3);
		push_v3pos(L, c.base);
		lua_setfield(L, -2, "base");
		lua_pushinteger(L, c.length);
		lua_setfield(L, -2, "length");
		lua_pushlstring(L, c.tree.data(), c.tree.size());
		lua_setfield(L, -2, "tree");
		lua_pushlstring(L, c.sapling.data(), c.sapling.size());
		lua_setfield(L, -2, "sapling");
		lua_setfield(L, -2, "woodlot");
		return 1;
	}
	lua_createtable(L, 0, 2);
	if (probe >= start + 8192 && probe < 68544u) {
		lua_pushliteral(L, "partial");
		lua_setfield(L, -2, "action");
		lua_pushnumber(L, static_cast<lua_Number>(probe));
		lua_setfield(L, -2, "cursor");
	} else {
		lua_pushliteral(L, "complete");
		lua_setfield(L, -2, "action");
	}
	return 1;
}
