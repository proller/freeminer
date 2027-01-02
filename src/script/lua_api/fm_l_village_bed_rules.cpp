// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_rules_common.h"

int ModApiFmMob::l_native_village_install_bed(lua_State *L)
{
	luaL_checkstack(L, 24, "native bed installation stack");
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4))
		return fail("invalid bed installation input");
	const bool complete = [&]() {
		lua_getfield(L, 3, "complete");
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	}();
	const bool complete_flag = [&]() {
		lua_getfield(L, 3, "complete");
		const bool result = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
		lua_pop(L, 1);
		return result;
	}();

	lua_getfield(L, 1, "beds");
	const int previous_beds = lua_gettop(L);
	lua_newtable(L);
	const int beds = lua_gettop(L);
	if (lua_istable(L, previous_beds)) {
		lua_pushnil(L);
		while (lua_next(L, previous_beds) != 0) {
			lua_pushvalue(L, -2);
			lua_pushvalue(L, -2);
			lua_settable(L, beds);
			lua_pop(L, 1);
		}
	}

	std::size_t count = 0;
	lua_pushnil(L);
	while (lua_next(L, beds) != 0) {
		++count;
		const int key = lua_gettop(L) - 1;
		const int bed = lua_gettop(L);
		if (lua_istable(L, bed)) {
			lua_getfield(L, bed, "pos");
			const bool matches = inside_radius(L, -1, 2, 0.01);
			lua_pop(L, 1);
			if (matches) {
				lua_getfield(L, bed, "resident");
				const bool has_resident = !lua_isnil(L, -1) && lua_toboolean(L, -1);
				const int resident_key = lua_gettop(L);
				bool restoring_resident_bed = false;
				if (has_resident) {
					lua_getfield(L, 1, "residents");
					if (lua_istable(L, -1)) {
						lua_pushvalue(L, resident_key);
						lua_gettable(L, -2);
						if (lua_istable(L, -1)) {
							lua_getfield(L, -1, "bed");
							restoring_resident_bed = inside_radius(L, -1, 2, 0.01);
							lua_pop(L, 1);
						}
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
				}
				if (has_resident && !restoring_resident_bed)
					return fail("occupied bed");
				if (!restoring_resident_bed) {
					lua_getfield(L, 4, "guest_bed_reserved_at");
					if (lua_isfunction(L, -1)) {
						lua_pushvalue(L, 1);
						lua_pushvalue(L, 2);
						const bool ok = lua_pcall(L, 2, 1, 0) == 0;
						const bool reserved = !ok || lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
						if (reserved)
							return fail("bed is booked by a visitor");
					} else {
						lua_pop(L, 1);
					}
				}
				if (!complete) {
					lua_pushboolean(L, true);
					lua_pushvalue(L, key);
					return 2;
				}
				lua_getfield(L, 4, "get_bed_standing");
				if (!lua_isfunction(L, -1)) {
					lua_pop(L, 1);
					return fail("bed shelter incomplete");
				}
				lua_pushvalue(L, 2);
				lua_getfield(L, 3, "actor");
				if (lua_pcall(L, 2, 1, 0) != 0 || lua_isnil(L, -1)) {
					lua_pop(L, 1);
					return fail("bed shelter incomplete");
				}
				lua_pop(L, 1);
				lua_pushboolean(L, true);
				lua_setfield(L, bed, "usable");
				lua_pushvalue(L, beds);
				lua_setfield(L, 1, "beds");
				lua_getfield(L, 4, "_save");
				if (!lua_isfunction(L, -1)) {
					lua_pop(L, 1);
					lua_pushvalue(L, previous_beds);
					lua_setfield(L, 1, "beds");
					return fail("village storage unavailable");
				}
				lua_pushvalue(L, 1);
				const bool saved = lua_pcall(L, 1, 1, 0) == 0 && lua_toboolean(L, -1);
				lua_pop(L, 1);
				if (!saved) {
					lua_pushvalue(L, previous_beds);
					lua_setfield(L, 1, "beds");
					return fail("village storage unavailable");
				}
				lua_pushboolean(L, true);
				lua_pushvalue(L, key);
				return 2;
			}
		}
		lua_pop(L, 1);
	}
	if (count >= 32)
		return fail("bed limit reached");
	if (complete) {
		lua_getfield(L, 4, "get_bed_standing");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return fail("bed shelter incomplete");
		}
		lua_pushvalue(L, 2);
		lua_getfield(L, 3, "actor");
		if (lua_pcall(L, 2, 1, 0) != 0 || lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return fail("bed shelter incomplete");
		}
		lua_pop(L, 1);
	}

	lua_getfield(L, 3, "bed_id");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "bed");
	}
	const char *axes[] = {"x", "y", "z"};
	for (const char *axis : axes) {
		lua_pushliteral(L, ":");
		lua_getfield(L, 2, axis);
	}
	lua_concat(L, 7);
	const int id = lua_gettop(L);
	lua_createtable(L, 0, 2);
	lua_createtable(L, 0, 3);
	for (const char *axis : axes) {
		lua_getfield(L, 2, axis);
		lua_setfield(L, -2, axis);
	}
	lua_setfield(L, -2, "pos");
	lua_pushboolean(L, complete_flag);
	lua_setfield(L, -2, "usable");
	lua_pushvalue(L, id);
	lua_pushvalue(L, -2);
	lua_settable(L, beds);
	lua_pop(L, 1);
	lua_pushvalue(L, beds);
	lua_setfield(L, 1, "beds");
	lua_getfield(L, 4, "_save");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushvalue(L, previous_beds);
		lua_setfield(L, 1, "beds");
		return fail("village storage unavailable");
	}
	lua_pushvalue(L, 1);
	const bool saved = lua_pcall(L, 1, 1, 0) == 0 && lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!saved) {
		lua_pushvalue(L, previous_beds);
		lua_setfield(L, 1, "beds");
		return fail("village storage unavailable");
	}
	lua_pushboolean(L, true);
	lua_pushvalue(L, id);
	return 2;
}

int ModApiFmMob::l_native_village_validate_template_step(lua_State *L)
{
	luaL_checkstack(L, 24, "native template step validation stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING ||
			(!lua_isnil(L, 5) && !lua_isfunction(L, 5)) || !lua_istable(L, 6)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 2, "work_pos");
	const bool safe_work = safe_position_table(L, -1);
	const int work = lua_gettop(L);
	lua_getfield(L, 2, "target");
	const bool safe_target = safe_position_table(L, -1);
	const int target = lua_gettop(L);
	if (!safe_work || !safe_target || !inside_radius(L, target, work, 2.5)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t work_pos = read_v3pos(L, work);
	const v3pos_t target_pos = read_v3pos(L, target);
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || env->getScriptIface()->fm_mob_IsProtected(work_pos, lua_tostring(L, 4)) ||
			env->getScriptIface()->fm_mob_IsProtected(target_pos, lua_tostring(L, 4)) ||
			env->getScriptIface()->fm_mob_IsProtected(work_pos, "") ||
			env->getScriptIface()->fm_mob_IsProtected(target_pos, "")) {
		lua_pushboolean(L, false);
		return 1;
	}

	lua_getfield(L, 6, "inside_village");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, work);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pop(L, 1);

	const MapNode node = env->getMap().getNodeTry(work_pos);
	if (node.getContent() == CONTENT_IGNORE) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 3, "name");
	const bool name_matches = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) ==
									  env->getGameDef()->ndef()->get(node).name;
	lua_pop(L, 1);
	if (!name_matches) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 3, "param2");
	const int expected_param2 = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	if (node.param2 != expected_param2) {
		lua_pushboolean(L, false);
		return 1;
	}

	lua_getfield(L, 6, "object_intersects_box");
	if (lua_isfunction(L, -1)) {
		lua_createtable(L, 0, 2);
		const int box = lua_gettop(L);
		const char *edges[] = {"min", "max"};
		const char *axes[] = {"x", "y", "z"};
		for (const char *edge : edges) {
			lua_createtable(L, 0, 3);
			const int point = lua_gettop(L);
			for (const char *axis : axes) {
				lua_getfield(L, work, axis);
				double value = lua_tonumber(L, -1);
				lua_pop(L, 1);
				value += std::string_view(edge) == "min" ? -0.5 : 0.5;
				if (axis[0] == 'y')
					value += std::string_view(edge) == "min" ? 0.0 : 2.0;
				lua_pushnumber(L, value);
				lua_setfield(L, point, axis);
			}
			lua_setfield(L, box, edge);
		}
		lua_pushvalue(L, 2);
		lua_getfield(L, -1, "ignore_object");
		lua_remove(L, -2);
		if (lua_pcall(L, 2, 1, 0) != 0 || lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}

	const int validator = 5;
	if (lua_isfunction(L, validator)) {
		lua_pushvalue(L, validator);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 4);
		if (lua_pcall(L, 3, 1, 0) != 0 || lua_type(L, -1) != LUA_TBOOLEAN ||
				!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pop(L, 1);
	} else {
		lua_getfield(L, 6, "find_standing");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushvalue(L, work);
		lua_pushvalue(L, 4);
		lua_getfield(L, 2, "max_down");
		if (lua_pcall(L, 3, 1, 0) != 0 || lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_inspect_bed(lua_State *L)
{
	luaL_checkstack(L, 12, "native bed inspection stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			!lua_istable(L, 4)) {
		lua_pushnil(L);
		lua_pushliteral(L, "no authorized bed");
		return 2;
	}
	lua_getfield(L, 2, "bed");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, 2, "pos");
	}
	const int bed = lua_gettop(L);
	if (!lua_toboolean(L, bed)) {
		lua_pushnil(L);
		lua_pushliteral(L, "no authorized bed");
		return 2;
	}
	lua_getfield(L, 4, "inside_village");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "no authorized bed");
		return 2;
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, bed);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "no authorized bed");
		return 2;
	}
	lua_pop(L, 1);
	lua_getfield(L, 4, "get_bed_standing");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "bed shelter is unusable");
		return 2;
	}
	lua_pushvalue(L, bed);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 3, 2, 0) != 0) {
		lua_pop(L, 1);
		lua_pushnil(L);
		lua_pushliteral(L, "bed shelter is unusable");
		return 2;
	}
	return 2;
}

int ModApiFmMob::l_native_village_place_node(lua_State *L)
{
	luaL_checkstack(L, 24, "native village node placement stack");
	if (lua_isnoneornil(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 1, "get_name");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushvalue(L, 1);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	const int item_name = lua_gettop(L);
	if (lua_type(L, item_name) != LUA_TSTRING) {
		lua_pushvalue(L, 1);
		return 1;
	}
	const std::string name = lua_tostring(L, item_name);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushvalue(L, 1);
		return 1;
	}
	const int core = lua_gettop(L);
	auto fallback = [L, core]() {
		lua_getfield(L, core, "item_place_node");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			lua_pushvalue(L, 1);
			return 1;
		}
		for (int argument = 1; argument <= 4; ++argument)
			lua_pushvalue(L, argument);
		lua_call(L, 4, 1);
		return 1;
	};
	lua_getfield(L, core, "registered_items");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return fallback();
	}
	lua_pushvalue(L, item_name);
	lua_gettable(L, -2);
	const int definition = lua_gettop(L);
	if (!lua_istable(L, definition))
		return fallback();
	lua_getfield(L, definition, "on_place");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return fallback();
	}
	const int on_place = lua_gettop(L);
	const bool door = name == "doors:door_wood";
	const bool bed_or_torch = name == "beds:bed_bottom" || name == "default:torch";
	if (door || bed_or_torch) {
		lua_pushvalue(L, 5);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "");
		}
		const int actor_name = lua_gettop(L);
		const bool needs_direction = door || name == "beds:bed_bottom";
		if (needs_direction) {
			lua_getfield(L, core, "facedir_to_dir");
			if (!lua_isfunction(L, -1)) {
				lua_pop(L, 1);
				lua_pushvalue(L, 1);
				return 1;
			}
			if (lua_isnil(L, 4))
				lua_pushinteger(L, 0);
			else
				lua_pushvalue(L, 4);
			lua_call(L, 1, 1);
			if (lua_isnil(L, -1)) {
				lua_pushvalue(L, 1);
				return 1;
			}
		} else {
			lua_createtable(L, 0, 3);
			lua_pushinteger(L, 0);
			lua_setfield(L, -2, "x");
			lua_pushinteger(L, 0);
			lua_setfield(L, -2, "y");
			lua_pushinteger(L, 1);
			lua_setfield(L, -2, "z");
		}
		const int look_direction = lua_gettop(L);
		push_village_placer(L, actor_name, look_direction);
		const int placer = lua_gettop(L);
		lua_pushvalue(L, on_place);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, placer);
		lua_pushvalue(L, 3);
		lua_call(L, 3, 1);
		return 1;
	}
	lua_pushvalue(L, on_place);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_call(L, 4, 1);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_checked_standing(lua_State *L)
{
	luaL_checkstack(L, 16, "native guest bed standing stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 2, "usable");
	const bool usable = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "resident");
	const bool assigned = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!usable || assigned) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 2, "pos");
	const int bed_position = lua_gettop(L);
	lua_getfield(L, 1, "residents");
	if (lua_istable(L, -1)) {
		const int residents = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "bed");
				const bool claimed =
						lua_toboolean(L, -1) && inside_radius(L, -1, bed_position, 0.01);
				lua_pop(L, 1);
				if (claimed) {
					lua_pushnil(L);
					return 1;
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, 3, "get_bed_standing");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, bed_position);
	lua_pushliteral(L, "");
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int standing = lua_gettop(L);
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 1, "setup_actor");
	const char *actor_value = lua_tostring(L, -1);
	const std::string actor = actor_value ? actor_value : "";
	lua_pop(L, 1);
	const v3pos_t stand_pos = read_v3pos(L, standing);
	if (env->getScriptIface()->fm_mob_IsProtected(stand_pos, actor) ||
			env->getScriptIface()->fm_mob_IsProtected(stand_pos, "")) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, standing);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_game_time(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushnumber(L, env->getGameTime());
	return 1;
}

int ModApiFmMob::l_native_guest_bed_reservation_active(lua_State *L)
{
	bool active = false;
	if (lua_istable(L, 1) && lua_type(L, 2) == LUA_TNUMBER &&
			std::isfinite(lua_tonumber(L, 2)) && lua_tonumber(L, 2) >= 0.0) {
		lua_getfield(L, 1, "player");
		const bool player_valid =
				lua_type(L, -1) == LUA_TSTRING && lua_tostring(L, -1)[0] != '\0';
		lua_pop(L, 1);
		lua_getfield(L, 1, "id");
		const bool id_valid = lua_type(L, -1) == LUA_TNUMBER &&
							  std::isfinite(lua_tonumber(L, -1)) &&
							  std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, 1, "expires");
		const bool expiry_valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		const double expires = expiry_valid ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		active = player_valid && id_valid && expiry_valid && expires > lua_tonumber(L, 2);
	}
	lua_pushboolean(L, active);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_seconds_remaining(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 1))) {
		lua_pushnil(L);
		return 1;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const double remaining = lua_tonumber(L, 1) - env->getGameTime();
	lua_pushnumber(L, remaining > 0.0 ? remaining : 0.0);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_is_reserved(lua_State *L)
{
	luaL_checkstack(L, 16, "native guest bed reservation stack");
	if (!lua_istable(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 1, "guest_bed_reservations");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 2);
	lua_gettable(L, -2);
	const int reservation = lua_gettop(L);
	if (!lua_istable(L, reservation)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool has_time = lua_type(L, 4) == LUA_TNUMBER &&
						  std::isfinite(lua_tonumber(L, 4)) && lua_tonumber(L, 4) >= 0.0;
	if (!has_time) {
		lua_pushboolean(L, guest_reservation_player_differs(L, reservation, 3));
		return 1;
	}
	if (!guest_reservation_active(L, reservation, lua_tonumber(L, 4))) {
		clear_guest_reservation_index(L, 5, reservation);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, guest_reservation_player_differs(L, reservation, 3));
	return 1;
}

int ModApiFmMob::l_native_guest_bed_reserved_at(lua_State *L)
{
	luaL_checkstack(L, 20, "native guest bed position reservation stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 1, "beds");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int beds = lua_gettop(L);
	const bool has_time = lua_type(L, 3) == LUA_TNUMBER &&
						  std::isfinite(lua_tonumber(L, 3)) && lua_tonumber(L, 3) >= 0.0;
	lua_pushnil(L);
	while (lua_next(L, beds) != 0) {
		const int bed_id = lua_gettop(L) - 1;
		const int bed = lua_gettop(L);
		if (lua_istable(L, bed)) {
			lua_getfield(L, bed, "pos");
			const bool matches = inside_radius(L, -1, 2, 0.01);
			lua_pop(L, 1);
			if (matches) {
				lua_getfield(L, 1, "guest_bed_reservations");
				if (lua_istable(L, -1)) {
					lua_pushvalue(L, bed_id);
					lua_gettable(L, -2);
					const int reservation = lua_gettop(L);
					if (lua_istable(L, reservation)) {
						if (!has_time) {
							lua_getfield(L, reservation, "player");
							const bool reserved = !lua_isnil(L, -1);
							lua_pop(L, 1);
							if (reserved) {
								lua_pushboolean(L, true);
								return 1;
							}
						} else if (guest_reservation_active(
										   L, reservation, lua_tonumber(L, 3))) {
							lua_pushboolean(L, true);
							return 1;
						} else {
							clear_guest_reservation_index(L, 4, reservation);
						}
					}
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_remove_expired(lua_State *L)
{
	luaL_checkstack(L, 20, "native guest bed expiry sweep stack");
	if (!lua_istable(L, 1))
		return 0;
	lua_getfield(L, 1, "guest_bed_reservations");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_setfield(L, 1, "guest_bed_reservations");
		return 0;
	}
	const int reservations = lua_gettop(L);
	lua_getfield(L, 1, "beds");
	const int beds = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, reservations) != 0) {
		const int bed_id = lua_gettop(L) - 1;
		const int reservation = lua_gettop(L);
		bool has_bed = false;
		if (lua_type(L, bed_id) == LUA_TSTRING && lua_istable(L, beds)) {
			lua_pushvalue(L, bed_id);
			lua_gettable(L, beds);
			has_bed = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		const bool active = lua_type(L, bed_id) == LUA_TSTRING &&
							lua_type(L, 2) == LUA_TNUMBER &&
							std::isfinite(lua_tonumber(L, 2)) &&
							guest_reservation_active(L, reservation, lua_tonumber(L, 2));
		if (!active || !has_bed) {
			if (lua_istable(L, reservation))
				clear_guest_reservation_index(L, 3, reservation);
			lua_pushvalue(L, bed_id);
			lua_pushnil(L);
			lua_settable(L, reservations);
		}
		lua_pop(L, 1);
	}
	return 0;
}

int ModApiFmMob::l_native_guest_bed_booking(lua_State *L)
{
	luaL_checkstack(L, 12, "native guest bed booking lookup stack");
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 3)) ||
			lua_tonumber(L, 3) < 0.0)
		return 0;
	lua_getfield(L, 1, "guest_bed_reservations");
	if (!lua_istable(L, -1))
		return 0;
	const int reservations = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, reservations) != 0) {
		const int bed_id = lua_gettop(L) - 1;
		const int reservation = lua_gettop(L);
		if (lua_type(L, bed_id) == LUA_TSTRING &&
				guest_reservation_active(L, reservation, lua_tonumber(L, 3))) {
			lua_getfield(L, reservation, "player");
			const bool matches =
					lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 2) != 0;
			lua_pop(L, 1);
			if (matches) {
				lua_pushvalue(L, bed_id);
				push_guest_reservation_copy(L, reservation);
				return 2;
			}
		}
		lua_pop(L, 1);
	}
	return 0;
}

int ModApiFmMob::l_native_guest_bed_can_renew(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 3)) ||
			lua_tonumber(L, 3) < 0.0 || lua_type(L, 4) != LUA_TNUMBER ||
			!std::isfinite(lua_tonumber(L, 4)) || lua_tonumber(L, 4) < 0.0 ||
			lua_type(L, 5) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 5)) ||
			lua_tonumber(L, 5) < 0.0) {
		lua_pushboolean(L, false);
		return 1;
	}
	const double current_time = lua_tonumber(L, 3);
	const double reservation_seconds = lua_tonumber(L, 4);
	const double maximum_seconds = lua_tonumber(L, 5);
	lua_getfield(L, 1, "guest_bed_reservations");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int reservations = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, reservations) != 0) {
		const int key = lua_gettop(L) - 1;
		const int reservation = lua_gettop(L);
		bool matches = lua_type(L, key) == LUA_TSTRING &&
					   guest_reservation_active(L, reservation, current_time);
		if (matches) {
			lua_getfield(L, reservation, "player");
			matches = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 2) != 0;
			lua_pop(L, 1);
		}
		if (matches) {
			lua_getfield(L, reservation, "expires");
			const double expires = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, reservation, "created");
			const bool valid_created = lua_type(L, -1) == LUA_TNUMBER &&
									   std::isfinite(lua_tonumber(L, -1)) &&
									   lua_tonumber(L, -1) >= 0.0 &&
									   lua_tonumber(L, -1) <= current_time;
			const double created = valid_created
										   ? lua_tonumber(L, -1)
										   : std::max(0.0, expires - reservation_seconds);
			lua_pop(L, 1);
			lua_pushboolean(L, expires < created + maximum_seconds);
			return 1;
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, false);
	return 1;
}
