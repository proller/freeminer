// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_job_cargo_common.h"

int ModApiFmMob::l_native_mob_villager_collect_claim_candidates(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (!lua_isnoneornil(L, 3) && !lua_isfunction(L, 3))
		return claim_selection_error(L, "invalid claim eligibility callback");
	luaL_checktype(L, 4, LUA_TFUNCTION);
	if (!lua_isnoneornil(L, 5) && !lua_isfunction(L, 5))
		return claim_selection_error(L, "invalid claim gather callback");
	luaL_checktype(L, 6, LUA_TSTRING);
	luaL_checktype(L, 7, LUA_TSTRING);
	luaL_checktype(L, 8, LUA_TTABLE);
	luaL_checktype(L, 9, LUA_TTABLE);
	if (!lua_isnoneornil(L, 10) && !lua_isuserdata(L, 10))
		return claim_selection_error(L, "invalid claim worker object");
	luaL_checktype(L, 11, LUA_TBOOLEAN);
	const int base = lua_gettop(L);
	if (!call_native_core(L, "native_mob_job_claim_candidates",
				{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, 2)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native job claim candidates failed");
	}
	const int candidates = lua_gettop(L) - 1;
	const int unavailable = lua_gettop(L);
	if (!lua_istable(L, candidates) || !lua_istable(L, unavailable) ||
			lua_objlen(L, candidates) != lua_objlen(L, 1) ||
			lua_objlen(L, unavailable) > 4) {
		lua_settop(L, base);
		return claim_selection_error(L, "native job claim candidates failed");
	}
	return 2;
}

int ModApiFmMob::l_native_mob_villager_claim(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);	// village id
	luaL_checktype(L, 2, LUA_TSTRING);	// resident id
	luaL_checktype(L, 3, LUA_TNUMBER);	// lease duration
	luaL_checktype(L, 5, LUA_TTABLE);	// origin
	luaL_checktype(L, 6, LUA_TBOOLEAN); // route aware
	luaL_checktype(L, 9, LUA_TTABLE);	// API
	for (int index : {10, 11, 12, 13, 14, 15, 16, 17})
		luaL_checktype(L, index, LUA_TFUNCTION);
	if (!lua_isnoneornil(L, 4) && !lua_isfunction(L, 4))
		return claim_selection_error(L, "invalid claim eligibility callback");
	if (!lua_isnoneornil(L, 7) && !lua_isuserdata(L, 7))
		return claim_selection_error(L, "invalid claim worker object");
	if (!lua_isnoneornil(L, 8) && !lua_istable(L, 8) && !lua_isuserdata(L, 8))
		return claim_selection_error(L, "invalid claim brain");

	const int base = lua_gettop(L);
	const int village_id = 1;
	const int resident_id = 2;
	const int duration = 3;
	const int eligible = 4;
	const int origin = 5;
	const int route_aware = 6;
	const int object = 7;
	const int brain = 8;
	const int api = 9;
	const int copy = 13;
	const int save = 14;
	const int cargo_available = 15;
	const int route_cost = 16;
	const int cancel_routes = 17;

	if (!call_native_core(L, "native_mob_villager_claim_context",
				{village_id, resident_id, duration, api, 10, 11, 12, origin}, 5)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim context failed");
	}
	const int context = base + 1;
	if (lua_isnil(L, context)) {
		const char *error_text = lua_tostring(L, context + 1);
		const std::string error = error_text ? error_text : "native claim context failed";
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	const int active = context + 2;
	const int now = context + 3;
	const int normalized_origin = context + 4;
	lua_getfield(L, context, "residents");
	const int context_residents = lua_gettop(L);
	lua_getfield(L, context_residents, lua_tostring(L, resident_id));
	const int context_resident = lua_gettop(L);
	if (!call_native_core(L, "native_mob_villager_prepare_claim",
				{village_id, resident_id, context, context_resident, api, 10}, 3)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim preparation failed");
	}
	const int prepared_village = base + 8;
	const int prepared_resident = base + 9;
	if (lua_isnil(L, prepared_village)) {
		const char *error_text = lua_tostring(L, prepared_village + 1);
		const std::string error =
				error_text ? error_text : "native claim preparation failed";
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}

	lua_getfield(L, prepared_village, "jobs");
	const int jobs = lua_gettop(L);
	const int resident = prepared_resident;
	lua_pushnil(L);
	const int ignored_job_id = lua_gettop(L);
	if (!call_native_core(L, "native_mob_villager_job_states",
				{jobs, active, resident_id, resident, now, ignored_job_id,
						prepared_village, object, api},
				9)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native job claim state failed");
	}
	const int state = base + 21;
	const int state_error = base + 20;
	const int wielded_hoe = base + 19;
	if (!lua_isnil(L, state_error)) {
		const char *error_text = lua_tostring(L, state_error);
		const std::string error =
				error_text ? error_text : "native job claim state failed";
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_getfield(L, api, "can_worker_gather");
	const int gather = lua_gettop(L);
	if (!lua_isfunction(L, gather))
		lua_pushnil(L);
	const int gather_callback = lua_gettop(L);
	const int candidate_result_base = lua_gettop(L);
	if (!call_native_core(L, "native_mob_villager_collect_claim_candidates",
				{jobs, state, eligible, cargo_available, gather_callback, resident_id,
						village_id, resident, prepared_village, object, wielded_hoe},
				2)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native job claim candidates failed");
	}
	const int candidates = candidate_result_base + 1;
	const int unavailable = candidate_result_base + 2;
	if (!lua_istable(L, candidates) || !lua_istable(L, unavailable)) {
		const char *error_text = lua_tostring(L, unavailable);
		const std::string error =
				error_text ? error_text : "native job claim candidates failed";
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	const int selection_result_base = lua_gettop(L);
	if (!call_native_core(L, "native_mob_villager_select_claim",
				{candidates, resident, prepared_village, normalized_origin, route_aware,
						brain, api, route_cost, cancel_routes, object, village_id,
						resident_id},
				2)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim selection failed");
	}
	const int best = selection_result_base + 1;
	const int selection_error = selection_result_base + 2;
	if (lua_isnil(L, best)) {
		const char *error_text = lua_tostring(L, selection_error);
		const std::string error =
				error_text ? error_text : "native claim selection failed";
		if (error == "no available job") {
			std::string message = "no available job [";
			const size_t count = lua_objlen(L, unavailable);
			for (size_t index = 1; index <= count; ++index) {
				if (index != 1)
					message += ",";
				lua_rawgeti(L, unavailable, static_cast<int>(index));
				const char *reason = lua_tostring(L, -1);
				message += reason ? reason : "?";
				lua_pop(L, 1);
			}
			message += "]";
			lua_settop(L, base);
			lua_pushnil(L);
			lua_pushlstring(L, message.data(), message.size());
			return 2;
		}
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	const int commit_result_base = lua_gettop(L);
	if (!call_native_core(L, "native_mob_villager_claim_commit",
				{village_id, resident_id, best, prepared_village, resident, save}, 2)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim commit failed");
	}
	const int committed = commit_result_base + 1;
	const int commit_error = commit_result_base + 2;
	if (!lua_toboolean(L, committed)) {
		const char *error_text = lua_tostring(L, commit_error);
		const std::string error = error_text ? error_text : "native claim commit failed";
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_getfield(L, best, "id");
	const int job_id = lua_gettop(L);
	lua_getfield(L, best, "target");
	const int target = lua_gettop(L);
	lua_getfield(L, best, "work_pos");
	const int work_pos = lua_gettop(L);
	const int lease_result_base = lua_gettop(L);
	if (!call_native_core(L, "native_mob_acquire_lease",
				{village_id, active, resident_id, job_id, duration, target, work_pos,
						now},
				2)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native lease admission failed");
	}
	const int token = lease_result_base + 1;
	const int lease_error = lease_result_base + 2;
	if (!lua_isnumber(L, token) || lua_tonumber(L, token) < 1 ||
			std::floor(lua_tonumber(L, token)) != lua_tonumber(L, token)) {
		const char *error_text = lua_tostring(L, lease_error);
		const std::string error = error_text ? error_text : "unknown error";
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushfstring(L, "native lease admission failed: %s", error.c_str());
		return 2;
	}
	const lua_Integer token_value = lua_tointeger(L, token);
	lua_newtable(L);
	const int lease = lua_gettop(L);
	lua_pushvalue(L, resident_id);
	lua_setfield(L, lease, "resident");
	auto copy_field = [&](const char *name) {
		lua_getfield(L, best, name);
		const int value = lua_gettop(L);
		lua_pushvalue(L, copy);
		lua_pushvalue(L, value);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 2);
			return false;
		}
		lua_setfield(L, lease, name);
		lua_pop(L, 1);
		return true;
	};
	if (!copy_field("target") || !copy_field("work_pos")) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim position copy failed");
	}
	lua_pushnumber(L, lua_tonumber(L, now) + lua_tonumber(L, duration));
	lua_setfield(L, lease, "expires");
	lua_pushinteger(L, token_value);
	lua_setfield(L, lease, "token");
	lua_pushvalue(L, job_id);
	lua_pushvalue(L, lease);
	lua_settable(L, active);

	lua_pushvalue(L, copy);
	lua_pushvalue(L, best);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim result copy failed");
	}
	lua_pushinteger(L, token_value);
	return 2;
}

int ModApiFmMob::l_native_mob_villager_select_claim(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);	 // candidates
	luaL_checktype(L, 2, LUA_TTABLE);	 // resident
	luaL_checktype(L, 3, LUA_TTABLE);	 // village
	luaL_checktype(L, 4, LUA_TTABLE);	 // origin
	luaL_checktype(L, 5, LUA_TBOOLEAN);	 // route aware
	luaL_checktype(L, 7, LUA_TTABLE);	 // api
	luaL_checktype(L, 8, LUA_TFUNCTION); // route cost callback
	luaL_checktype(L, 9, LUA_TFUNCTION); // route cancel callback
	const int base = lua_gettop(L);
	const int candidates = absolute_index(L, 1);
	const int resident = absolute_index(L, 2);
	const int village = absolute_index(L, 3);
	const int origin = absolute_index(L, 4);
	const bool route_aware = lua_toboolean(L, 5);
	const int brain = absolute_index(L, 6);
	const int api = absolute_index(L, 7);
	const int route_cost = absolute_index(L, 8);
	const int cancel_routes = absolute_index(L, 9);

	// Obtain optional neural category. A missing or failing brain is advisory.
	lua_pushnil(L);
	const int neural_category = lua_gettop(L);
	if (lua_istable(L, brain) || lua_isuserdata(L, brain)) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_brain_job_category");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, brain);
			lua_pushvalue(L, candidates);
			lua_pushvalue(L, 10); // object
			lua_pushinteger(L, 0);
			if (lua_pcall(L, 4, 4, 0) == 0) {
				const int selected = lua_gettop(L) - 3;
				const bool has_model = lua_toboolean(L, selected + 2);
				if (has_model) {
					lua_pushvalue(L, selected);
					lua_replace(L, neural_category);
					if (!lua_isnil(L, selected + 1)) {
						lua_getglobal(L, "core");
						lua_getfield(L, -1, "log");
						lua_remove(L, -2);
						if (lua_isfunction(L, -1)) {
							lua_pushliteral(L, "action");
							std::string message =
									"[freeminer_villagers] event=brain_job_category village=";
							message += value_text(L, 11);
							message += " resident=";
							message += value_text(L, 12);
							message += " selected=";
							message += value_text(L, selected);
							message += " proposed=";
							message += value_text(L, selected + 1);
							message += " committed=";
							message += lua_toboolean(L, selected + 3) ? "true" : "false";
							lua_pushlstring(L, message.data(), message.size());
							if (lua_pcall(L, 2, 0, 0) != 0)
								lua_pop(L, 1);
						} else {
							lua_pop(L, 1);
						}
					}
					lua_pop(L, 4);
				} else {
					lua_pop(L, 4);
				}
			} else {
				lua_pop(L, 1);
			}
		} else {
			lua_pop(L, 1);
		}
	}

	// Inherited priorities are supplied by the mob API when available.
	lua_getfield(L, api, "inherited_job_priorities");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
	} else {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int inherited = lua_gettop(L);

	bool has_route = false;
	if (route_aware) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_mob_ground_path_costs");
		has_route = lua_isfunction(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "native_mob_has_ground_path");
		has_route = has_route || lua_isfunction(L, -1);
		lua_pop(L, 2);
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_plan_claim");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim planner unavailable");
	}
	lua_pushvalue(L, candidates);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, inherited);
	lua_pushvalue(L, origin);
	lua_pushboolean(L, has_route);
	if (lua_pcall(L, 5, 2, 0) != 0) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim planning failed");
	}
	const int plan = lua_gettop(L) - 1;
	if (!lua_istable(L, plan)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim planning failed");
	}
	lua_getfield(L, plan, "candidates");
	const int planned_candidates = lua_gettop(L);
	lua_getfield(L, plan, "route_targets");
	const int route_targets = lua_gettop(L);
	if (!lua_istable(L, planned_candidates) || !lua_istable(L, route_targets) ||
			lua_objlen(L, planned_candidates) != lua_objlen(L, candidates) ||
			lua_objlen(L, route_targets) > 4) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim planning failed");
	}

	const size_t route_count = lua_objlen(L, route_targets);
	if (route_count > 1) {
		lua_pushvalue(L, route_cost);
		lua_pushvalue(L, origin);
		lua_pushvalue(L, route_targets);
		lua_pushvalue(L, 10); // object
		const bool route_call_ok = lua_pcall(L, 3, 1, 0) == 0;
		if (!route_call_ok) {
			lua_pop(L, 1);
			lua_newtable(L);
		} else if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
	} else {
		lua_pushvalue(L, cancel_routes);
		lua_pushvalue(L, 10);
		if (lua_pcall(L, 1, 0, 0) != 0)
			lua_pop(L, 1);
		lua_newtable(L);
	}
	const int route_costs = lua_gettop(L);

	const int has_cargo = [&]() {
		lua_getfield(L, resident, "transfer");
		bool result = !lua_isnil(L, -1) && lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!result) {
			lua_getfield(L, resident, "carried");
			result = lua_isstring(L, -1) && lua_tostring(L, -1)[0] != '\0';
			lua_pop(L, 1);
		}
		return result;
	}();
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_rank_claim");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim planner unavailable");
	}
	lua_pushvalue(L, planned_candidates);
	lua_pushvalue(L, route_costs);
	lua_pushvalue(L, inherited);
	lua_pushvalue(L, resident);
	lua_pushboolean(L, has_cargo);
	lua_pushvalue(L, neural_category);
	if (lua_pcall(L, 6, 1, 0) != 0) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim ranking failed");
	}
	if (lua_isnil(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "no available job");
		return 2;
	}
	if (!lua_isnumber(L, -1) || lua_tonumber(L, -1) < 1 ||
			std::floor(lua_tonumber(L, -1)) != lua_tonumber(L, -1)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim ranking failed");
	}
	const lua_Integer index = lua_tointeger(L, -1);
	lua_pop(L, 1);
	lua_rawgeti(L, planned_candidates, index);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim ranking failed");
	}
	lua_getfield(L, -1, "available");
	const bool available = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!available) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim ranking failed");
	}
	lua_getfield(L, -1, "job");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return claim_selection_error(L, "native claim ranking failed");
	}
	return 1;
}

int ModApiFmMob::l_native_mob_in_quarry(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	const auto read_axis = [L](int table, const char *axis,
								   std::optional<double> &value) {
		lua_getfield(L, table, axis);
		if (lua_type(L, -1) == LUA_TNUMBER) {
			const double parsed = lua_tonumber(L, -1);
			if (std::isfinite(parsed))
				value = parsed;
		}
		lua_pop(L, 1);
		return value.has_value();
	};
	std::optional<double> px, py, pz;
	if (!read_axis(2, "x", px) || !read_axis(2, "y", py) || !read_axis(2, "z", pz)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 1, "quarry_descent");
	if (lua_istable(L, -1)) {
		const int plan = lua_gettop(L);
		lua_getfield(L, plan, "entry");
		const int entry = lua_gettop(L);
		std::optional<double> ex, ey, ez, dx, dz, steps;
		const bool plan_valid = lua_istable(L, entry) && read_axis(entry, "x", ex) &&
								read_axis(entry, "y", ey) && read_axis(entry, "z", ez) &&
								read_axis(plan, "dx", dx) && read_axis(plan, "dz", dz) &&
								read_axis(plan, "steps", steps) && *steps >= 0 &&
								*steps <= 8 && std::floor(*steps) == *steps;
		lua_pop(L, 1);
		if (plan_valid) {
			for (int step = 0; step <= static_cast<int>(*steps); ++step) {
				const double ox = *px - (*ex + step * *dx);
				const double oy = *py - (*ey - step);
				const double oz = *pz - (*ez + step * *dz);
				if (ox * ox + oy * oy + oz * oz <= 6.25) {
					lua_pop(L, 1);
					lua_pushboolean(L, true);
					return 1;
				}
			}
		}
		lua_pop(L, 1);
	}
	const double rounded[] = {
			std::floor(*px + 0.5), std::floor(*py + 0.5), std::floor(*pz + 0.5)};
	lua_getfield(L, 1, "resource_areas");
	if (lua_istable(L, -1)) {
		const int areas = lua_gettop(L);
		const std::size_t count = lua_objlen(L, areas);
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, areas, static_cast<int>(i));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int area = lua_gettop(L);
			lua_getfield(L, area, "id");
			const bool matches = lua_type(L, -1) == LUA_TSTRING &&
								 std::string_view(lua_tostring(L, -1)) ==
										 std::string_view(lua_tostring(L, 3));
			lua_pop(L, 1);
			bool inside = matches;
			for (int axis = 0; axis < 3 && inside; ++axis) {
				const char *name = axis == 0 ? "x" : axis == 1 ? "y" : "z";
				lua_getfield(L, area, "min");
				if (lua_istable(L, -1))
					lua_getfield(L, -1, name);
				else
					lua_pushnil(L);
				const bool valid_min = lua_type(L, -1) == LUA_TNUMBER &&
									   std::isfinite(lua_tonumber(L, -1));
				const double minimum = valid_min ? lua_tonumber(L, -1) : 0.0;
				lua_pop(L, 2);
				lua_getfield(L, area, "max");
				if (lua_istable(L, -1))
					lua_getfield(L, -1, name);
				else
					lua_pushnil(L);
				const bool valid_max = lua_type(L, -1) == LUA_TNUMBER &&
									   std::isfinite(lua_tonumber(L, -1));
				const double maximum = valid_max ? lua_tonumber(L, -1) : 0.0;
				lua_pop(L, 2);
				inside = valid_min && valid_max && rounded[axis] >= minimum &&
						 rounded[axis] <= maximum;
			}
			if (inside) {
				lua_pop(L, 2);
				lua_pushboolean(L, true);
				return 1;
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_quarry_cargo_decision(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (lua_type(L, 3) != LUA_TBOOLEAN) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 2, "deliverable_count");
	if (lua_type(L, -1) != LUA_TNUMBER) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const lua_Number count = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "has_free_slot");
	if (lua_type(L, -1) != LUA_TBOOLEAN || !std::isfinite(count) || count < 0 ||
			std::floor(count) != count) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const bool has_free_slot = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "quarry_cargo");
	const bool in_return_state = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "carried");
	const bool has_carried =
			!lua_isnil(L, -1) && lua_toboolean(L, -1) &&
			!(lua_type(L, -1) == LUA_TSTRING && lua_tostring(L, -1)[0] == '\0');
	lua_pop(L, 1);
	const bool has_cargo = count > 0 || has_carried;
	const bool full_batch = count > 0 && !has_free_slot;
	const bool in_quarry = lua_toboolean(L, 3);
	const char *action = "none";
	bool return_needed = false;
	if (in_return_state) {
		if (has_cargo) {
			return_needed = full_batch;
		} else {
			action = "clear";
		}
	} else if (has_cargo && in_quarry) {
		action = "set";
		return_needed = full_batch;
	}
	lua_createtable(L, 0, 2);
	lua_pushstring(L, action);
	lua_setfield(L, -2, "action");
	lua_pushboolean(L, return_needed);
	lua_setfield(L, -2, "return_needed");
	return 1;
}

int ModApiFmMob::l_native_mob_delivery_handoffs(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checktype(L, 3, LUA_TSTRING);
	const int jobs = 1;
	const int resident = 2;
	const int carried = 3;
	const auto count = static_cast<std::size_t>(lua_objlen(L, jobs));
	lua_createtable(L, static_cast<int>(count), 0);
	const int results = lua_gettop(L);
	std::size_t result_count = 0;

	auto is_kind = [&](int job, std::string_view kind) {
		lua_getfield(L, job, "kind");
		const bool matches = lua_type(L, -1) == LUA_TSTRING &&
							 std::string_view(lua_tostring(L, -1)) == kind;
		lua_pop(L, 1);
		return matches;
	};
	auto belongs_to_resident = [&](int job) {
		lua_getfield(L, job, "resident");
		const bool matches = lua_equal(L, -1, resident);
		lua_pop(L, 1);
		return matches;
	};
	auto matches_actor = [&](int producer, int delivery) {
		lua_getfield(L, producer, "actor");
		lua_getfield(L, delivery, "actor");
		const bool matches = lua_equal(L, -1, -2);
		lua_pop(L, 2);
		return matches;
	};
	auto output_matches = [&](int producer) {
		if (is_kind(producer, "process")) {
			lua_getfield(L, producer, "processed");
			const bool matches = lua_equal(L, -1, carried);
			lua_pop(L, 1);
			return matches;
		}
		if (!is_kind(producer, "cook"))
			return false;
		lua_getfield(L, producer, "phase");
		const bool ready = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "to_stock";
		lua_pop(L, 1);
		if (!ready)
			return false;
		lua_getfield(L, producer, "output");
		const bool matches = lua_equal(L, -1, carried);
		lua_pop(L, 1);
		return matches;
	};

	const auto actor_key = [&](int job, std::string *key) {
		lua_getfield(L, job, "actor");
		if (lua_isnil(L, -1)) {
			key->assign(1, '\0');
			lua_pop(L, 1);
			return true;
		}
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			return false;
		}
		size_t length = 0;
		const char *actor = lua_tolstring(L, -1, &length);
		key->clear();
		key->push_back('\1');
		key->append(std::to_string(length));
		key->push_back(':');
		key->append(actor, length);
		lua_pop(L, 1);
		return true;
	};
	const auto not_delivered = [&](int producer) {
		lua_getfield(L, producer, "delivery_complete");
		const bool result = !lua_toboolean(L, -1);
		lua_pop(L, 1);
		return result;
	};
	const auto append_handoff = [&](int producer) {
		lua_createtable(L, 0, 2);
		const int candidate = lua_gettop(L);
		lua_getfield(L, producer, "actor");
		lua_setfield(L, candidate, "actor");
		lua_getfield(L, producer, "id");
		lua_setfield(L, candidate, "source_job_id");
		lua_rawseti(L, results, static_cast<int>(++result_count));
	};

	// The old selector scanned every producer for every unlinked delivery.
	// Keep the first producer per actor so job ordering remains unchanged.
	std::unordered_map<std::string, std::size_t> first_producer_by_actor;
	first_producer_by_actor.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, jobs, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int producer = lua_gettop(L);
		if (output_matches(producer) && belongs_to_resident(producer) &&
				not_delivered(producer)) {
			std::string key;
			if (actor_key(producer, &key))
				first_producer_by_actor.try_emplace(std::move(key), i);
		}
		lua_pop(L, 1);
	}
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, jobs, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int delivery = lua_gettop(L);
		const bool candidate_delivery =
				is_kind(delivery, "deliver") && belongs_to_resident(delivery) && [&]() {
					lua_getfield(L, delivery, "source_job_id");
					const bool unlinked = !lua_toboolean(L, -1);
					lua_pop(L, 1);
					return unlinked;
				}();
		if (candidate_delivery) {
			std::string key;
			if (actor_key(delivery, &key)) {
				auto found = first_producer_by_actor.find(key);
				if (found != first_producer_by_actor.end()) {
					lua_rawgeti(L, jobs, static_cast<int>(found->second));
					append_handoff(-1);
					lua_pop(L, 1);
				}
			} else {
				// Preserve Lua equality semantics for unusual non-string actor values.
				for (std::size_t j = 1; j <= count; ++j) {
					lua_rawgeti(L, jobs, static_cast<int>(j));
					if (!lua_istable(L, -1)) {
						lua_pop(L, 1);
						continue;
					}
					const int producer = lua_gettop(L);
					if (output_matches(producer) && belongs_to_resident(producer) &&
							not_delivered(producer) &&
							matches_actor(producer, delivery)) {
						append_handoff(producer);
						lua_pop(L, 1);
						break;
					}
					lua_pop(L, 1);
				}
			}
		}
		lua_pop(L, 1);
	}
	return 1;
}
