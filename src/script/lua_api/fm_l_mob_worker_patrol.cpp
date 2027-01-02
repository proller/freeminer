// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_worker_common.h"

int ModApiFmMob::l_native_mob_guard_patrol_points(lua_State *L)
{
	luaL_checkstack(L, 24, "native guard patrol point stack");
	if (!lua_istable(L, 1))
		return luaL_error(L, "invalid guard patrol village");
	const int village = 1;
	lua_newtable(L);
	const int points = absolute_index(L, -1);
	int point_count = 0;
	auto append = [&](double x, double y, double z) {
		if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || x < -32767.0 ||
				x > 32766.0 || y < -32767.0 || y > 32766.0 || z < -32767.0 ||
				z > 32766.0 || std::floor(x) != x || std::floor(y) != y ||
				std::floor(z) != z)
			return;
		lua_createtable(L, 0, 3);
		const int point = absolute_index(L, -1);
		lua_pushnumber(L, x);
		lua_setfield(L, point, "x");
		lua_pushnumber(L, y);
		lua_setfield(L, point, "y");
		lua_pushnumber(L, z);
		lua_setfield(L, point, "z");
		lua_rawseti(L, points, ++point_count);
	};
	auto append_table = [&](int table) {
		table = absolute_index(L, table);
		if (!lua_istable(L, table))
			return;
		double values[3] = {};
		const char *axes[] = {"x", "y", "z"};
		for (int axis = 0; axis < 3; ++axis) {
			lua_getfield(L, table, axes[axis]);
			if (lua_type(L, -1) != LUA_TNUMBER) {
				lua_pop(L, 1);
				return;
			}
			values[axis] = lua_tonumber(L, -1);
			lua_pop(L, 1);
		}
		append(values[0], values[1], values[2]);
	};
	lua_getfield(L, village, "entrance");
	append_table(-1);
	lua_pop(L, 1);
	lua_getfield(L, village, "meeting");
	append_table(-1);
	lua_pop(L, 1);
	lua_getfield(L, village, "resource_areas");
	if (lua_istable(L, -1)) {
		const int areas = absolute_index(L, -1);
		struct AreaRef
		{
			std::string id;
			int ref;
		};
		std::vector<AreaRef> fields;
		const std::size_t count = lua_objlen(L, areas);
		fields.reserve(count);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, areas, static_cast<int>(index));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int area = absolute_index(L, -1);
			lua_getfield(L, area, "kind");
			const bool is_field = lua_type(L, -1) == LUA_TSTRING &&
								  std::string_view(lua_tostring(L, -1)) == "field";
			lua_pop(L, 1);
			lua_getfield(L, area, "id");
			std::size_t id_length = 0;
			const char *id = lua_type(L, -1) == LUA_TSTRING
									 ? lua_tolstring(L, -1, &id_length)
									 : nullptr;
			const std::string id_value = id ? std::string(id, id_length) : std::string();
			lua_pop(L, 1);
			lua_getfield(L, area, "min");
			const bool has_min = lua_istable(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, area, "max");
			const bool has_max = lua_istable(L, -1);
			lua_pop(L, 1);
			if (is_field && !id_value.empty() && has_min && has_max) {
				lua_pushvalue(L, area);
				fields.push_back({id_value, luaL_ref(L, LUA_REGISTRYINDEX)});
			}
			lua_pop(L, 1);
		}
		std::sort(fields.begin(), fields.end(),
				[](const AreaRef &first, const AreaRef &second) {
					return first.id < second.id;
				});
		for (const AreaRef &field : fields) {
			if (point_count >= 6)
				break;
			lua_rawgeti(L, LUA_REGISTRYINDEX, field.ref);
			const int area = absolute_index(L, -1);
			lua_getfield(L, area, "min");
			const int minimum = absolute_index(L, -1);
			lua_getfield(L, area, "max");
			const int maximum = absolute_index(L, -1);
			const char *axes[] = {"x", "y", "z"};
			double min_values[3] = {};
			double max_values[3] = {};
			bool valid = true;
			for (int axis = 0; axis < 3; ++axis) {
				lua_getfield(L, minimum, axes[axis]);
				const bool min_number = lua_type(L, -1) == LUA_TNUMBER;
				min_values[axis] = min_number ? lua_tonumber(L, -1) : 0.0;
				lua_pop(L, 1);
				lua_getfield(L, maximum, axes[axis]);
				const bool max_number = lua_type(L, -1) == LUA_TNUMBER;
				max_values[axis] = max_number ? lua_tonumber(L, -1) : 0.0;
				lua_pop(L, 1);
				valid = valid && min_number && max_number;
			}
			if (valid) {
				const double z = std::floor((min_values[2] + max_values[2]) / 2.0);
				append(min_values[0] - 1.0, min_values[1] + 1.0, z);
				append(max_values[0] + 1.0, min_values[1] + 1.0, z);
			}
			lua_pop(L, 3);
		}
		for (const AreaRef &field : fields)
			luaL_unref(L, LUA_REGISTRYINDEX, field.ref);
	}
	lua_pop(L, 1);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_preempt_cleanup(lua_State *L)
{
	luaL_checkstack(L, 20, "native worker preempt cleanup stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 4) ||
			!lua_isuserdata(L, 5) || !lua_isnumber(L, 6)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int worker = 1;
	const int travel = 2;
	const int reason = 3;
	const int api = 4;
	const int retry_context = 5;
	const int now = 6;
	lua_getfield(L, travel, "job");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int job = absolute_index(L, -1);
	lua_getfield(L, travel, "village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, travel, "resident");
	const int resident = absolute_index(L, -1);
	lua_getfield(L, job, "target");
	const int target = absolute_index(L, -1);
	bool has_position = lua_istable(L, target);
	if (has_position) {
		for (const char *field : {"x", "y", "z"}) {
			lua_getfield(L, target, field);
			has_position = has_position && lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
	}
	const bool stale_target = lua_type(L, reason) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, reason)) == "stale_target";
	if (has_position && !stale_target) {
		if (!push_retry_key(L, village, job, resident, true))
			return lua_error(L);
		const int key = absolute_index(L, -1);
		lua_pushnumber(L, lua_tonumber(L, now) + 15.0);
		const int deadline = absolute_index(L, -1);
		if (!call_core(L, "native_village_retry_set", {retry_context, key, deadline}, 1))
			return lua_error(L);
		lua_pop(L, 3);
	}
	lua_getfield(L, api, "end_travel");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "worker end_travel callback is unavailable");
	lua_pushvalue(L, travel);
	lua_pushboolean(L, false);
	if (lua_pcall(L, 2, 0, 0) != 0)
		return lua_error(L);
	lua_pushnil(L);
	lua_setfield(L, worker, "travel");
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_gallery_retreat_step(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	const double now = luaL_checknumber(L, 3);
	const int worker = 1;
	const int api = 2;
	const int initialized = initialize_gallery_retreat(L, worker, api, 4, 5, 6);
	if (initialized < 0)
		return lua_error(L);
	const bool invalid_retained = initialized == 2;
	lua_getfield(L, worker, "gallery_retreat");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int retreat = absolute_index(L, -1);
	lua_getfield(L, retreat, "blocked");
	const bool blocked = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (blocked) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		lua_pushboolean(L, invalid_retained);
		return 2;
	}
	lua_pop(L, 1);
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	lua_getfield(L, retreat, "target");
	const int target = absolute_index(L, -1);
	if (movement_status(L, object, "arrived") &&
			object_near_target(L, api, object, target)) {
		if (push_village(L, api, worker)) {
			const int village = absolute_index(L, -1);
			lua_getfield(L, village, "residents");
			if (lua_istable(L, -1)) {
				const int residents = absolute_index(L, -1);
				lua_getfield(L, worker, "resident");
				lua_gettable(L, residents);
				if (lua_istable(L, -1)) {
					const int resident = absolute_index(L, -1);
					lua_getfield(L, resident, "gallery_retreat");
					if (!lua_isnil(L, -1)) {
						const int saved = absolute_index(L, -1);
						lua_pushnil(L);
						lua_setfield(L, resident, "gallery_retreat");
						lua_getfield(L, api, "_save");
						lua_pushvalue(L, village);
						lua_call(L, 1, 1);
						if (!lua_toboolean(L, -1)) {
							lua_pop(L, 1);
							lua_pushvalue(L, saved);
							lua_setfield(L, resident, "gallery_retreat");
							lua_pushnumber(L, now + 5.0);
							lua_setfield(L, retreat, "retry_at");
							lua_settop(L, 3);
							lua_pushboolean(L, true);
							return 1;
						}
						lua_pop(L, 1);
					}
				}
			}
		}
		lua_settop(L, target);
		set_movement_target(L, object, 0, true);
		lua_pushnil(L);
		lua_setfield(L, worker, "travel");
		lua_pushnil(L);
		lua_setfield(L, worker, "gallery_retreat");
		lua_pop(L, 2);
		lua_pushboolean(L, true);
		return 1;
	}
	if (movement_status(L, object, "moving")) {
		lua_pop(L, 2);
		lua_pushboolean(L, true);
		return 1;
	}
	lua_getfield(L, retreat, "retry_at");
	const double retry_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	if (now < retry_at) {
		lua_pop(L, 2);
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushnumber(L, now + 5.0);
	lua_setfield(L, retreat, "retry_at");
	bool valid = false;
	if (push_village(L, api, worker)) {
		const int village = absolute_index(L, -1);
		valid = return_path_valid(L, api, village, retreat, object) &&
				safe_target(L, api, target);
		lua_pop(L, 1);
	}
	if (valid) {
		set_movement_target(L, object, 0, true);
		set_movement_target(L, object, target, false);
	}
	lua_pop(L, 2);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_guard_patrol_select(lua_State *L)
{
	luaL_checkstack(L, 36, "native guard patrol selection stack");
	if (!lua_isuserdata(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_istable(L, 6) ||
			!lua_isnumber(L, 7))
		return luaL_error(L, "invalid native guard patrol selection arguments");
	const int object = 1;
	const int api = 2;
	const int village = 3;
	const int points = 4;
	const int position = 5;
	const int state = 6;
	const int now = 7;
	const std::size_t point_count = lua_objlen(L, points);
	if (point_count == 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, village, "meeting");
	const int meeting = absolute_index(L, -1);
	lua_getfield(L, village, "setup_actor");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = absolute_index(L, -1);
	auto near = [&](int first, int second, double radius) {
		lua_pushnumber(L, radius);
		const int radius_index = absolute_index(L, -1);
		if (!call_api(L, api, "near", {first, second, radius_index}, 1))
			return false;
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	auto find_standing = [&](int point) {
		if (!call_api(L, api, "find_standing", {point, actor}, 1))
			return 0;
		const int standing = absolute_index(L, -1);
		if (!lua_istable(L, standing)) {
			lua_pop(L, 1);
			return 0;
		}
		return standing;
	};
	auto inside = [&](int standing) {
		if (!call_api(L, api, "inside_village", {village, standing}, 1))
			return false;
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	lua_getfield(L, state, "cursor");
	const lua_Number saved_cursor = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	const bool batch_paths = push_core_function(L, "native_mob_has_ground_paths");
	if (batch_paths)
		lua_pop(L, 1);
	if (batch_paths) {
		lua_newtable(L);
		const int candidates = absolute_index(L, -1);
		lua_newtable(L);
		const int targets = absolute_index(L, -1);
		std::size_t candidate_count = 0;
		lua_Number cursor = saved_cursor;
		for (std::size_t i = 0; i < point_count; ++i) {
			cursor = std::fmod(cursor, static_cast<lua_Number>(point_count)) + 1.0;
			lua_rawgeti(L, points, static_cast<int>(cursor));
			const int point = absolute_index(L, -1);
			if (near(point, meeting, 32.0) && !near(point, position, 2.0)) {
				const int standing = find_standing(point);
				if (standing) {
					if (inside(standing) && near(standing, meeting, 32.0)) {
						++candidate_count;
						lua_createtable(L, 0, 2);
						const int candidate = absolute_index(L, -1);
						lua_pushvalue(L, standing);
						lua_setfield(L, candidate, "standing");
						lua_pushnumber(L, cursor);
						lua_setfield(L, candidate, "cursor");
						lua_rawseti(L, candidates, static_cast<int>(candidate_count));
						lua_pushvalue(L, standing);
						lua_rawseti(L, targets, static_cast<int>(candidate_count));
					}
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
		lua_pushnumber(L, cursor);
		lua_setfield(L, state, "cursor");
		if (candidate_count == 0) {
			lua_pushboolean(L, false);
			return 1;
		}
		const lua_Number scan_cursor = cursor;
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_mob_has_ground_paths");
		lua_remove(L, -2);
		lua_pushvalue(L, position);
		lua_pushvalue(L, targets);
		lua_pushinteger(L, 1);
		lua_pushinteger(L, 2);
		const bool batch_ok = lua_pcall(L, 4, 1, 0) == 0;
		int routes = batch_ok ? absolute_index(L, -1) : 0;
		bool routes_valid = batch_ok && lua_istable(L, routes) &&
							lua_objlen(L, routes) == candidate_count;
		if (routes_valid) {
			for (std::size_t i = 1; i <= candidate_count; ++i) {
				lua_rawgeti(L, routes, static_cast<int>(i));
				const bool valid = lua_type(L, -1) == LUA_TBOOLEAN;
				lua_pop(L, 1);
				if (!valid) {
					routes_valid = false;
					break;
				}
			}
		}
		if (!routes_valid) {
			lua_pop(L, 1);
			lua_newtable(L);
			routes = absolute_index(L, -1);
			for (std::size_t i = 1; i <= candidate_count; ++i) {
				lua_pushboolean(L, false);
				lua_rawseti(L, routes, static_cast<int>(i));
			}
			if (push_core_function(L, "native_mob_has_ground_path")) {
				const int path_function = absolute_index(L, -1);
				for (std::size_t i = 1; i <= candidate_count; ++i) {
					lua_rawgeti(L, targets, static_cast<int>(i));
					const int target = absolute_index(L, -1);
					lua_pushvalue(L, path_function);
					lua_pushvalue(L, position);
					lua_pushvalue(L, target);
					lua_pushinteger(L, 1);
					lua_pushinteger(L, 2);
					if (lua_pcall(L, 4, 1, 0) != 0)
						return lua_error(L);
					const bool reachable = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					lua_pushboolean(L, reachable);
					lua_rawseti(L, routes, static_cast<int>(i));
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			}
		}
		for (std::size_t i = 1; i <= candidate_count; ++i) {
			lua_rawgeti(L, routes, static_cast<int>(i));
			const bool reachable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!reachable)
				continue;
			lua_rawgeti(L, candidates, static_cast<int>(i));
			const int candidate = absolute_index(L, -1);
			lua_getfield(L, candidate, "standing");
			const int standing = absolute_index(L, -1);
			if (set_movement_target(L, object, standing, false)) {
				lua_getfield(L, candidate, "cursor");
				lua_setfield(L, state, "cursor");
				lua_pushvalue(L, standing);
				lua_setfield(L, state, "target");
				lua_pushvalue(L, now);
				lua_setfield(L, state, "started");
				lua_pushboolean(L, true);
				return 1;
			}
			lua_pop(L, 2);
		}
		lua_pushnumber(L, scan_cursor);
		lua_setfield(L, state, "cursor");
		lua_pushboolean(L, false);
		return 1;
	}
	for (std::size_t i = 0; i < point_count; ++i) {
		const lua_Number cursor = std::fmod(saved_cursor + static_cast<lua_Number>(i),
										  static_cast<lua_Number>(point_count)) +
								  1.0;
		lua_rawgeti(L, points, static_cast<int>(cursor));
		const int point = absolute_index(L, -1);
		lua_pushnumber(L, cursor);
		lua_setfield(L, state, "cursor");
		if (near(point, meeting, 32.0) && !near(point, position, 2.0)) {
			const int standing = find_standing(point);
			if (standing) {
				if (inside(standing) && near(standing, meeting, 32.0)) {
					lua_pushinteger(L, 1);
					const int path_mode = absolute_index(L, -1);
					lua_pushinteger(L, 2);
					const int path_radius = absolute_index(L, -1);
					if (!call_core(L, "native_mob_has_ground_path",
								{position, standing, path_mode, path_radius}, 1))
						return lua_error(L);
					const bool reachable = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					if (reachable && set_movement_target(L, object, standing, false)) {
						lua_pushvalue(L, standing);
						lua_setfield(L, state, "target");
						lua_pushvalue(L, now);
						lua_setfield(L, state, "started");
						lua_pushboolean(L, true);
						return 1;
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_guard_patrol_step(lua_State *L)
{
	luaL_checkstack(L, 24, "native guard patrol step stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_isnumber(L, 4))
		return luaL_error(L, "invalid native guard patrol step arguments");
	const int worker = 1;
	const int api = 2;
	const int patrols = 3;
	const int now = 4;
	lua_getfield(L, worker, "object");
	const int object = absolute_index(L, -1);
	if (!lua_isuserdata(L, object)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, object, "get_pos");
	const bool can_get_position = lua_isfunction(L, -1);
	lua_pop(L, 1);
	const bool can_move = push_core_function(L, "set_native_mob_task_target");
	if (can_move)
		lua_pop(L, 1);
	const bool can_status = push_core_function(L, "get_native_mob_task_status");
	if (can_status)
		lua_pop(L, 1);
	const bool can_path = push_core_function(L, "native_mob_has_ground_path");
	if (can_path)
		lua_pop(L, 1);
	const bool can_paths = push_core_function(L, "native_mob_has_ground_paths");
	if (can_paths)
		lua_pop(L, 1);
	lua_getfield(L, api, "find_standing");
	const bool can_stand = lua_isfunction(L, -1);
	lua_pop(L, 1);
	auto has_core_function = [&](const char *name) {
		const bool exists = push_core_function(L, name);
		if (exists)
			lua_pop(L, 1);
		return exists;
	};
	if (!can_get_position || !can_move || !can_status || (!can_path && !can_paths) ||
			!can_stand || !has_core_function("native_village_store_resident") ||
			!has_core_function("native_village_store_field") ||
			!has_core_function("native_village_store_job_count")) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, object);
	lua_gettable(L, patrols);
	const int state = lua_istable(L, -1) ? absolute_index(L, -1) : 0;
	const bool has_state = state != 0;
	lua_getfield(L, worker, "village");
	const int village_id = absolute_index(L, -1);
	lua_getfield(L, worker, "resident");
	const int resident_id = absolute_index(L, -1);
	if (!call_api(L, api, "get", {village_id}, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int village = absolute_index(L, -1);
	if (!lua_istable(L, village)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!call_core(L, "native_village_store_resident", {village_id, resident_id}, 1))
		return lua_error(L);
	const int resident = absolute_index(L, -1);
	if (!call_core(L, "native_village_store_job_count", {village_id}, 1))
		return lua_error(L);
	const int job_count = absolute_index(L, -1);
	lua_pushliteral(L, "alarm");
	const int alarm_field = absolute_index(L, -1);
	if (!call_core(L, "native_village_store_field", {village_id, alarm_field}, 1))
		return lua_error(L);
	const int alarm = absolute_index(L, -1);
	lua_getfield(L, worker, "travel");
	const bool has_travel = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	bool is_guard = false;
	if (lua_istable(L, resident)) {
		lua_getfield(L, resident, "role");
		is_guard = lua_type(L, -1) == LUA_TSTRING &&
				   std::string_view(lua_tostring(L, -1)) == "guard";
		lua_pop(L, 1);
	}
	const bool unavailable =
			has_travel || !lua_istable(L, resident) || !lua_isnumber(L, job_count) ||
			lua_tonumber(L, job_count) > 0.0 || !is_guard || lua_toboolean(L, alarm);
	if (unavailable) {
		if (has_state) {
			lua_getfield(L, state, "target");
			const bool has_target = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (has_target && !has_travel)
				set_movement_target(L, object, 0, true);
		}
		lua_pushvalue(L, object);
		lua_pushnil(L);
		lua_settable(L, patrols);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, worker, "pause_until");
	const bool paused = lua_isnumber(L, -1) && lua_tonumber(L, -1) > lua_tonumber(L, now);
	lua_pop(L, 1);
	if (paused) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (has_state) {
		lua_getfield(L, state, "target");
		const bool has_target = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!has_target) {
			lua_getfield(L, state, "not_before");
			const bool waiting = lua_tonumber(L, -1) > lua_tonumber(L, now);
			lua_pop(L, 1);
			if (waiting) {
				lua_pushboolean(L, false);
				return 1;
			}
		} else {
			lua_getfield(L, state, "started");
			const double started = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 1);
			if (movement_status(L, object, "moving") &&
					lua_tonumber(L, now) - started <= 90.0) {
				lua_pushboolean(L, true);
				return 1;
			}
			const bool arrived = movement_status(L, object, "arrived");
			set_movement_target(L, object, 0, true);
			if (arrived) {
				lua_pushnil(L);
				lua_setfield(L, state, "target");
				lua_pushnumber(L, lua_tonumber(L, now) + 12.0);
				lua_setfield(L, state, "not_before");
			} else {
				lua_pushvalue(L, object);
				lua_pushnil(L);
				lua_settable(L, patrols);
			}
			lua_pushboolean(L, false);
			return 1;
		}
	}
	if (!push_object_position(L, object)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int position = absolute_index(L, -1);
	if (!call_core(L, "native_mob_guard_patrol_points", {village_id}, 1))
		return lua_error(L);
	const int points = absolute_index(L, -1);
	if (lua_objlen(L, points) == 0) {
		lua_pushboolean(L, false);
		return 1;
	}
	int current_state = state;
	if (!has_state) {
		lua_newtable(L);
		current_state = absolute_index(L, -1);
		lua_pushinteger(L, 0);
		lua_setfield(L, current_state, "cursor");
		lua_pushnumber(L, 0.0);
		lua_setfield(L, current_state, "not_before");
		lua_pushvalue(L, object);
		lua_pushvalue(L, current_state);
		lua_settable(L, patrols);
	}
	if (!call_core(L, "native_mob_guard_patrol_select",
				{object, api, village, points, position, current_state, now}, 1))
		return lua_error(L);
	return 1;
}
