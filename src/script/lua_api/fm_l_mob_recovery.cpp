// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_recovery_common.h"

int ModApiFmMob::l_native_mob_resident_recovery_state(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const int worker = absolute_index(L, 1);
	const int current_pos = absolute_index(L, 2);
	const double now = lua_tonumber(L, 3);
	if (!std::isfinite(now) || now < 0.0) {
		lua_pushnil(L);
		return 1;
	}

	lua_getfield(L, worker, "unreachable_drop_job");
	if (!lua_isnil(L, -1)) {
		const int drop_job = absolute_index(L, -1);
		lua_getfield(L, worker, "travel");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "job");
			if (lua_istable(L, -1))
				lua_getfield(L, -1, "id");
			else
				lua_pushnil(L);
		} else {
			lua_pushnil(L);
		}
		const bool same_job = lua_rawequal(L, drop_job, -1) != 0;
		lua_pop(L, 3);
		if (!same_job) {
			lua_pushnil(L);
			lua_setfield(L, worker, "unreachable_drop_job");
			lua_pushnil(L);
			lua_setfield(L, worker, "unreachable_drop_since");
		}
	} else {
		lua_pop(L, 1);
	}

	lua_getfield(L, worker, "recovery_targets");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, worker, "recovery_targets");
	}
	const int targets = absolute_index(L, -1);
	lua_getfield(L, worker, "recovery_origin");
	if (lua_istable(L, -1)) {
		double origin_x = 0.0, origin_y = 0.0, origin_z = 0.0;
		double current_x = 0.0, current_y = 0.0, current_z = 0.0;
		const bool valid_origin = position(L, -1, origin_x, origin_y, origin_z);
		const bool valid_current =
				position(L, current_pos, current_x, current_y, current_z);
		const double dx = current_x - origin_x;
		const double dy = current_y - origin_y;
		const double dz = current_z - origin_z;
		if (!valid_origin || !valid_current || dx * dx + dy * dy + dz * dz > 36.0) {
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, worker, "recovery_targets");
			lua_pop(L, 1);
			lua_getfield(L, worker, "recovery_targets");
			lua_replace(L, targets);
			lua_pushnil(L);
			lua_setfield(L, worker, "recovery_origin");
		}
	}
	lua_pop(L, 1);

	std::size_t count = lua_objlen(L, targets);
	std::size_t index = 1;
	while (index <= count) {
		lua_rawgeti(L, targets, static_cast<int>(index));
		const bool target_is_table = lua_istable(L, -1);
		if (target_is_table)
			lua_getfield(L, -1, "at");
		else
			lua_pushnil(L);
		const bool valid_time = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		const bool expired = valid_time && now - lua_tonumber(L, -1) > 45.0;
		lua_pop(L, 2);
		if (!valid_time || expired) {
			for (std::size_t next = index; next < count; ++next) {
				lua_rawgeti(L, targets, static_cast<int>(next + 1));
				lua_rawseti(L, targets, static_cast<int>(next));
			}
			lua_pushnil(L);
			lua_rawseti(L, targets, static_cast<int>(count));
			// Recount after removing an entry to keep the target array dense.
			count = lua_objlen(L, targets);
		} else {
			++index;
		}
	}
	lua_pushvalue(L, targets);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_recovery_context(lua_State *L)
{
	luaL_checkstack(L, 24, "resident recovery context stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!std::isfinite(lua_tonumber(L, 3)) || lua_tonumber(L, 3) < 0.0) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	const int worker = absolute_index(L, 1);
	const int api = absolute_index(L, 2);
	const int now = absolute_index(L, 3);
	auto reject = [&]() {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	};
	lua_getfield(L, worker, "object");
	if (!lua_isuserdata(L, -1))
		return reject();
	const int object = absolute_index(L, -1);
	lua_getfield(L, object, "get_pos");
	if (!lua_isfunction(L, -1))
		return reject();
	lua_pushvalue(L, object);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	const int pos = absolute_index(L, -1);
	double pos_x = 0.0, pos_y = 0.0, pos_z = 0.0;
	if (!position(L, pos, pos_x, pos_y, pos_z))
		return reject();
	lua_getfield(L, object, "get_attach");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		const bool attached = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (attached)
			return reject();
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, object, "get_properties");
	if (!lua_isfunction(L, -1))
		return reject();
	lua_pushvalue(L, object);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return lua_error(L);
	if (!lua_istable(L, -1))
		return reject();
	const int properties = absolute_index(L, -1);
	lua_getfield(L, properties, "collisionbox");
	if (!lua_istable(L, -1) || lua_objlen(L, -1) < 6)
		return reject();
	const int box = absolute_index(L, -1);
	double edges[6] = {};
	for (int index = 0; index < 6; ++index) {
		lua_rawgeti(L, box, index + 1);
		const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			edges[index] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return reject();
	}
	if (edges[0] < -0.5 || edges[2] < -0.5 || edges[3] > 0.5 || edges[5] > 0.5 ||
			edges[4] - edges[1] > 2.0)
		return reject();
	lua_getfield(L, worker, "village");
	const int village_id = absolute_index(L, -1);
	const int village_call_base = lua_gettop(L);
	if (!call_api(L, api, "get", {village_id}, 1)) {
		if (lua_gettop(L) > village_call_base)
			return lua_error(L);
		return reject();
	}
	const int village = absolute_index(L, -1);
	if (!lua_istable(L, village))
		return reject();
	const double center_x = std::floor(pos_x + 0.5);
	const double center_y = std::floor(pos_y + 0.5);
	const double center_z = std::floor(pos_z + 0.5);
	push_position(L, center_x, center_y, center_z);
	const int center = absolute_index(L, -1);
	if (!call_core(L, "native_mob_resident_recovery_state", {worker, pos, now}, 1)) {
		if (lua_gettop(L) > center)
			return lua_error(L);
		return reject();
	}
	const int recovery_targets = absolute_index(L, -1);
	if (!lua_istable(L, recovery_targets))
		return reject();
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absolute_index(L, -1);
	if (!call_core(L, "native_mob_resident_recovery_observe",
				{api, center, pos, box, object, actor}, 1)) {
		if (lua_gettop(L) > actor)
			return lua_error(L);
		return reject();
	}
	const int observation = absolute_index(L, -1);
	if (!lua_istable(L, observation))
		return reject();
	lua_createtable(L, 0, 8);
	const int result = absolute_index(L, -1);
	auto set_ref = [&](const char *name, int value) {
		lua_pushvalue(L, value);
		lua_setfield(L, result, name);
	};
	set_ref("object", object);
	set_ref("position", pos);
	set_ref("center", center);
	lua_pushnumber(L, lua_tonumber(L, now));
	lua_setfield(L, result, "now");
	set_ref("village", village);
	set_ref("box", box);
	set_ref("actor", actor);
	set_ref("recovery_targets", recovery_targets);
	set_ref("observation", observation);
	return 1;
}

int ModApiFmMob::l_native_mob_resident_recovery_candidate(lua_State *L)
{
	luaL_checkstack(L, 40, "native resident recovery candidate stack");
	const int base = lua_gettop(L);
	auto reject = [&](const char *reason) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, reason);
		return 2;
	};
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isuserdata(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || lua_type(L, 6) != LUA_TSTRING ||
			!lua_istable(L, 7) || !lua_isboolean(L, 9))
		return reject("unloaded_or_unknown_definition");
	const int api = 1;
	const int village = 2;
	const int object = 3;
	const int feet = 4;
	const int box = 5;
	const int actor = 6;
	const int recovery_targets = 7;
	const int preferred_landing = 8;
	const bool allow_water = lua_toboolean(L, 9) != 0;
	double feet_x = 0.0, feet_y = 0.0, feet_z = 0.0;
	if (!position(L, feet, feet_x, feet_y, feet_z))
		return reject("outside_village");
	double body[6] = {};
	for (int i = 0; i < 6; ++i) {
		lua_rawgeti(L, box, i + 1);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			body[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid)
			return reject("unloaded_or_unknown_definition");
	}
	const int feet_ref = absolute_index(L, feet);
	push_position(L, feet_x, feet_y - 1.0, feet_z);
	const int floor = absolute_index(L, -1);
	push_position(L, feet_x, feet_y + 1.0, feet_z);
	const int head = absolute_index(L, -1);
	for (int check : {floor, head}) {
		if (!call_api(L, api, "is_safe_node_position", {check}, 1))
			return reject("outside_village");
		const bool safe = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!safe)
			return reject("outside_village");
	}
	if (!call_api(L, api, "inside_village", {village, feet_ref}, 1))
		return reject("outside_village");
	const bool inside = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!inside)
		return reject("outside_village");
	lua_pushliteral(L, "");
	const int empty_actor = absolute_index(L, -1);
	for (int check : {floor, feet_ref, head}) {
		if (!call_core(L, "is_protected", {check, actor}, 1))
			return reject("protected");
		const bool protected_actor = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!call_core(L, "is_protected", {check, empty_actor}, 1))
			return reject("protected");
		const bool protected_empty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (protected_actor || protected_empty)
			return reject("protected");
	}
	if (!call_core(L, "get_node_or_nil", {feet_ref}, 1))
		return reject("unloaded_or_unknown_definition");
	if (!lua_istable(L, -1))
		return reject("unloaded_or_unknown_definition");
	const int feet_node = absolute_index(L, -1);
	lua_pushvalue(L, feet_node);
	const int feet_node_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	if (!call_core(L, "get_node_or_nil", {floor}, 1) || !lua_istable(L, -1)) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		return reject("unloaded_or_unknown_definition");
	}
	const int floor_node = absolute_index(L, -1);
	lua_pushvalue(L, floor_node);
	const int floor_node_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	if (!call_core(L, "get_node_or_nil", {head}, 1) || !lua_istable(L, -1)) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		return reject("unloaded_or_unknown_definition");
	}
	const int head_node = absolute_index(L, -1);
	lua_pushvalue(L, head_node);
	const int head_node_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pop(L, 3);
	lua_getglobal(L, "core");
	const int core = absolute_index(L, -1);
	lua_getfield(L, core, "registered_nodes");
	if (!lua_istable(L, -1)) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("unloaded_or_unknown_definition");
	}
	const int definitions = absolute_index(L, -1);
	lua_rawgeti(L, LUA_REGISTRYINDEX, feet_node_ref);
	const int feet_node_table = absolute_index(L, -1);
	lua_rawgeti(L, LUA_REGISTRYINDEX, floor_node_ref);
	const int floor_node_table = absolute_index(L, -1);
	lua_rawgeti(L, LUA_REGISTRYINDEX, head_node_ref);
	const int head_node_table = absolute_index(L, -1);
	int feet_definition = 0, floor_definition = 0, head_definition = 0;
	const bool feet_defined =
			node_definition(L, definitions, feet_node_table, feet_definition);
	const bool floor_defined =
			node_definition(L, definitions, floor_node_table, floor_definition);
	const bool head_defined =
			node_definition(L, definitions, head_node_table, head_definition);
	if (!feet_defined || !floor_defined || !head_defined) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("unloaded_or_unknown_definition");
	}
	const std::string feet_name = node_name(L, feet_node_table);
	const std::string floor_name = node_name(L, floor_node_table);
	const std::string head_name = node_name(L, head_node_table);
	if (feet_name == "ignore" || floor_name == "ignore" || head_name == "ignore") {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("unloaded");
	}
	if (node_boolean(L, feet_definition, "walkable") ||
			node_boolean(L, head_definition, "walkable")) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		return reject("solid_feet_or_head");
	}
	if (!node_boolean(L, floor_definition, "walkable") ||
			!call_api(L, api, "is_stable_build_support",
					{floor_node_table, floor_definition, floor}, 1)) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("unstable_floor");
	}
	const bool stable = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stable) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("unstable_floor");
	}
	if (node_number(L, feet_definition, "damage_per_second") > 0.0 ||
			node_number(L, floor_definition, "damage_per_second") > 0.0 ||
			node_number(L, head_definition, "damage_per_second") > 0.0) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("damaging_node");
	}
	if (node_text(L, head_definition, "liquidtype") != "none") {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("liquid_head");
	}
	if (node_text(L, feet_definition, "liquidtype") != "none") {
		if (!allow_water ||
				!call_api(L, api, "is_shallow_standing_water",
						{feet_node_table, floor_node_table, head_node_table, feet_ref},
						1)) {
			luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
			return reject("liquid_feet");
		}
		const bool shallow = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!shallow) {
			luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
			return reject("liquid_feet");
		}
	}
	lua_pushliteral(L, "collision_box");
	const int box_type = absolute_index(L, -1);
	if (!call_core(L, "get_node_boxes", {box_type, floor, floor_node_table}, 1) ||
			!lua_istable(L, -1)) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("non_full_support");
	}
	lua_remove(L, box_type);
	const int ground_boxes = absolute_index(L, -1);
	bool supported = false;
	for (std::size_t index = 1; index <= lua_objlen(L, ground_boxes); ++index) {
		lua_rawgeti(L, ground_boxes, static_cast<int>(index));
		const int ground = absolute_index(L, -1);
		double edges[6] = {};
		bool valid = true;
		for (int edge = 0; edge < 6; ++edge) {
			lua_rawgeti(L, ground, edge + 1);
			valid = valid && lua_isnumber(L, -1);
			if (lua_isnumber(L, -1))
				edges[edge] = lua_tonumber(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (valid && edges[0] <= body[0] && edges[2] <= body[2] && edges[3] >= body[3] &&
				edges[5] >= body[5] && edges[4] == 0.5) {
			supported = true;
			break;
		}
	}
	lua_pop(L, 1);
	if (!supported) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("non_full_support");
	}
	const double target_x = feet_x;
	const double target_y = feet_y - 0.5 - body[1];
	const double target_z = feet_z;
	if (lua_istable(L, preferred_landing)) {
		double preferred_x = 0.0, preferred_y = 0.0, preferred_z = 0.0;
		if (position(L, preferred_landing, preferred_x, preferred_y, preferred_z) &&
				(target_x - preferred_x) * (target_x - preferred_x) +
								(target_y - preferred_y) * (target_y - preferred_y) +
								(target_z - preferred_z) * (target_z - preferred_z) >
						0.000001) {
			luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
			return reject("other_preferred_landing");
		}
	}
	for (std::size_t index = 1; index <= lua_objlen(L, recovery_targets); ++index) {
		lua_rawgeti(L, recovery_targets, static_cast<int>(index));
		double previous_x = 0.0, previous_y = 0.0, previous_z = 0.0;
		const bool valid = position(L, -1, previous_x, previous_y, previous_z);
		lua_pop(L, 1);
		if (valid && (target_x - previous_x) * (target_x - previous_x) +
									 (target_y - previous_y) * (target_y - previous_y) +
									 (target_z - previous_z) * (target_z - previous_z) <
							 0.04) {
			luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
			return reject("recent_landing");
		}
	}
	lua_createtable(L, 0, 2);
	const int bounds = absolute_index(L, -1);
	push_position(L, target_x + body[0], target_y + body[1], target_z + body[2]);
	lua_setfield(L, bounds, "min");
	push_position(L, target_x + body[3], target_y + body[4], target_z + body[5]);
	lua_setfield(L, bounds, "max");
	if (!call_api(L, api, "object_intersects_box", {bounds, object}, 1)) {
		luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
		luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
		return reject("object_collision");
	}
	const bool intersects = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	luaL_unref(L, LUA_REGISTRYINDEX, feet_node_ref);
	luaL_unref(L, LUA_REGISTRYINDEX, floor_node_ref);
	luaL_unref(L, LUA_REGISTRYINDEX, head_node_ref);
	if (intersects)
		return reject("object_collision");
	lua_settop(L, base);
	push_position(L, target_x, target_y, target_z);
	lua_pushnil(L);
	return 2;
}

int ModApiFmMob::l_native_mob_resident_recovery_observe(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_isuserdata(L, 5) || lua_type(L, 6) != LUA_TSTRING)
		return luaL_error(L, "invalid resident recovery observation arguments");
	const int api = absolute_index(L, 1);
	const int center = absolute_index(L, 2);
	const int position_index = absolute_index(L, 3);
	const int box = absolute_index(L, 4);
	const int object = absolute_index(L, 5);
	const int actor = absolute_index(L, 6);
	double position_x = 0.0, position_y = 0.0, position_z = 0.0;
	if (!position(L, position_index, position_x, position_y, position_z))
		return luaL_error(L, "invalid resident recovery position");
	lua_rawgeti(L, box, 2);
	if (!lua_isnumber(L, -1))
		return luaL_error(L, "invalid resident recovery collision box");
	const double box_bottom = lua_tonumber(L, -1);
	lua_pop(L, 1);
	const double foot_y = std::floor(position_y + box_bottom + 0.5 + 0.001);

	const int base = lua_gettop(L);
	if (!call_core(L, "native_mob_body_intersects_nodes", {position_index, box}, 1))
		return luaL_error(L, "native mob body collision query failed");
	const bool embedded = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	bool trapped = false;
	double raised_sides = 0.0;
	if (!embedded) {
		const int foot_index = lua_gettop(L) + 1;
		lua_pushnumber(L, foot_y);
		if (!call_core(L, "native_mob_resident_one_node_hole",
					{api, center, foot_index, actor}, 2))
			return luaL_error(L, "native resident hole query failed");
		trapped = lua_toboolean(L, -2) != 0;
		raised_sides = lua_tonumber(L, -1);
		lua_settop(L, base);
	}
	lua_pushliteral(L, "last_failure");
	const int scalar_key = absolute_index(L, -1);
	if (!call_core(L, "get_native_mob_scalar", {object, scalar_key}, 1))
		return luaL_error(L, "native mob scalar query failed");
	const int last_failure = absolute_index(L, -1);
	if (!call_core(L, "get_native_mob_task_status", {object}, 1))
		return luaL_error(L, "native mob task status query failed");
	const int task = absolute_index(L, -1);

	lua_createtable(L, 0, 6);
	lua_pushboolean(L, embedded);
	lua_setfield(L, -2, "embedded");
	lua_pushnumber(L, foot_y);
	lua_setfield(L, -2, "foot_y");
	lua_pushboolean(L, trapped);
	lua_setfield(L, -2, "trapped");
	lua_pushnumber(L, raised_sides);
	lua_setfield(L, -2, "raised_sides");
	lua_pushvalue(L, last_failure);
	lua_setfield(L, -2, "last_failure");
	lua_pushvalue(L, task);
	lua_setfield(L, -2, "task");
	return 1;
}

int ModApiFmMob::l_native_mob_resident_recovery_stuck_gate(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isboolean(L, 5) || !lua_isboolean(L, 6) || !lua_isboolean(L, 7) ||
			!lua_isboolean(L, 8))
		return luaL_error(L, "invalid resident recovery stuck gate arguments");
	const int worker = absolute_index(L, 1);
	const int current_pos = absolute_index(L, 2);
	const double now = lua_tonumber(L, 3);
	const int task = absolute_index(L, 4);
	const bool trapped = lua_toboolean(L, 5) != 0;
	const bool failed_drop_waiting = lua_toboolean(L, 6) != 0;
	const bool shallow_pit = lua_toboolean(L, 7) != 0;
	const bool movement_task = lua_toboolean(L, 8) != 0;
	double position_x = 0.0, position_y = 0.0, position_z = 0.0;
	if (!std::isfinite(now) ||
			!position(L, current_pos, position_x, position_y, position_z))
		return luaL_error(L, "invalid resident recovery stuck gate state");
	lua_getfield(L, worker, "stranded_since");
	const bool has_stranded_since = lua_isnumber(L, -1);
	const double stranded_since = has_stranded_since ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	const bool stalled_pit = shallow_pit && movement_task && has_stranded_since &&
							 now - stranded_since >= 15.0;
	const bool arrived = lua_type(L, task) == LUA_TSTRING &&
						 std::strcmp(lua_tostring(L, task), "arrived") == 0;
	const bool evidence = trapped || movement_task || failed_drop_waiting;
	if ((arrived && !trapped && !failed_drop_waiting) || !evidence) {
		lua_pushnil(L);
		lua_setfield(L, worker, "stranded_since");
		lua_pushnil(L);
		lua_setfield(L, worker, "stranded_pos");
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_getfield(L, worker, "stranded_pos");
	double previous_x = 0.0, previous_y = 0.0, previous_z = 0.0;
	const bool has_previous = position(L, -1, previous_x, previous_y, previous_z);
	lua_pop(L, 1);
	const double dx = position_x - previous_x;
	const double dy = position_y - previous_y;
	const double dz = position_z - previous_z;
	const bool moved = !has_previous || dx * dx + dy * dy + dz * dz > 0.04;
	if (moved) {
		lua_pushnumber(L, now);
		lua_setfield(L, worker, "stranded_since");
		push_position(L, position_x, position_y, position_z);
		lua_setfield(L, worker, "stranded_pos");
		if (!trapped && !failed_drop_waiting) {
			lua_pushboolean(L, false);
			lua_pushboolean(L, false);
			return 2;
		}
	}
	lua_getfield(L, worker, "stranded_since");
	const double current_stranded_since = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : now;
	lua_pop(L, 1);
	if (!trapped && !failed_drop_waiting && now - current_stranded_since < 15.0) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_pushboolean(L, true);
	lua_pushboolean(L, stalled_pit);
	return 2;
}
