// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

int ModApiFmVillagePlanning::l_native_village_resident_count(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_Integer count = 0;
	lua_getfield(L, 1, "residents");
	if (lua_istable(L, -1)) {
		const int residents = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			++count;
			lua_pop(L, 1);
		}
	}
	lua_pushinteger(L, count);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_sector_houses_receipt(lua_State *L)
{
	luaL_checkstack(L, 16, "native sector house receipt stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	const int base = lua_gettop(L);
	const int api = absolute_index(L, 1);
	auto fail = [&](const std::string &message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	lua_getfield(L, api, "_sector_goal_data");
	if (!lua_istable(L, -1))
		return fail("sector house witness data is unavailable");
	const int data = absolute_index(L, -1);
	lua_createtable(L, 4, 0);
	const int houses = absolute_index(L, -1);
	lua_createtable(L, 4, 0);
	const int pending = absolute_index(L, -1);
	lua_Integer missing = 0;
	std::string missing_slots;
	for (lua_Integer slot = 1; slot <= 4; ++slot) {
		lua_getfield(L, data, "house_witness");
		if (!lua_isfunction(L, -1))
			return fail("sector house witness callback is unavailable");
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 3);
		lua_pushinteger(L, slot);
		if (lua_pcall(L, 3, 1, 0) != 0)
			return fail("sector house witness lookup failed");
		if (lua_toboolean(L, -1)) {
			lua_rawseti(L, houses, slot);
		} else {
			lua_pop(L, 1);
			lua_pushinteger(L, slot);
			lua_rawseti(L, pending, ++missing);
			if (!missing_slots.empty())
				missing_slots += ",";
			missing_slots += std::to_string(slot);
		}
	}
	if (missing > 0)
		return fail("habitable houses missing at slots " + missing_slots);
	lua_createtable(L, 0, 5);
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "verified");
	lua_pushliteral(L, "sector_houses");
	lua_setfield(L, -2, "kind");
	lua_getfield(L, 3, "id");
	lua_setfield(L, -2, "sector");
	lua_pushvalue(L, houses);
	lua_setfield(L, -2, "houses");
	lua_pushinteger(L, 4);
	lua_setfield(L, -2, "count");
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_request_sector_house(lua_State *L)
{
	luaL_checkstack(L, 24, "native sector house admission stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TNUMBER);
	const int base = lua_gettop(L);
	const int api = absolute_index(L, 1);
	const int village = absolute_index(L, 2);
	const int sector = absolute_index(L, 3);
	const lua_Integer slot = lua_tointeger(L, 4);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	lua_getfield(L, sector, "id");
	const int sector_id = absolute_index(L, -1);
	int previous_ref = LUA_REFNIL;
	double newest_sequence = -std::numeric_limits<double>::infinity();
	lua_getfield(L, village, "projects");
	if (lua_istable(L, -1)) {
		const int projects = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, projects) != 0) {
			if (lua_istable(L, -1)) {
				const int project = absolute_index(L, -1);
				lua_getfield(L, project, "sector_id");
				const bool same_sector = lua_rawequal(L, -1, sector_id) != 0;
				lua_pop(L, 1);
				lua_getfield(L, project, "sector_slot");
				const bool same_slot =
						lua_isnumber(L, -1) && lua_tointeger(L, -1) == slot;
				lua_pop(L, 1);
				lua_getfield(L, project, "id");
				const double sequence =
						lua_isnumber(L, -1) || lua_type(L, -1) == LUA_TSTRING
								? lua_tonumber(L, -1)
								: 0.0;
				lua_pop(L, 1);
				if (same_sector && same_slot && sequence > newest_sequence) {
					if (previous_ref != LUA_REFNIL)
						luaL_unref(L, LUA_REGISTRYINDEX, previous_ref);
					lua_pushvalue(L, project);
					previous_ref = luaL_ref(L, LUA_REGISTRYINDEX);
					newest_sequence = sequence;
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, api, "_sector_goal_data");
	if (!lua_istable(L, -1)) {
		if (previous_ref != LUA_REFNIL)
			luaL_unref(L, LUA_REGISTRYINDEX, previous_ref);
		return fail("sector plot data is unavailable");
	}
	lua_getfield(L, -1, "plots");
	if (!lua_isfunction(L, -1)) {
		if (previous_ref != LUA_REFNIL)
			luaL_unref(L, LUA_REGISTRYINDEX, previous_ref);
		return fail("sector plot selection is unavailable");
	}
	lua_pushvalue(L, village);
	lua_pushvalue(L, sector_id);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		if (previous_ref != LUA_REFNIL)
			luaL_unref(L, LUA_REGISTRYINDEX, previous_ref);
		return fail("sector plot selection failed");
	}
	lua_rawgeti(L, -1, slot);
	if (!lua_istable(L, -1)) {
		if (previous_ref != LUA_REFNIL)
			luaL_unref(L, LUA_REGISTRYINDEX, previous_ref);
		return fail("sector house plot is unavailable");
	}
	lua_getfield(L, -1, "origin");
	if (!lua_istable(L, -1)) {
		if (previous_ref != LUA_REFNIL)
			luaL_unref(L, LUA_REGISTRYINDEX, previous_ref);
		return fail("sector house origin is unavailable");
	}
	const int plot_origin = absolute_index(L, -1);
	bool grade_retry = false;
	if (previous_ref != LUA_REFNIL) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, previous_ref);
		const int previous = absolute_index(L, -1);
		const bool complete = [&]() {
			lua_getfield(L, previous, "complete");
			const bool result = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return result;
		}();
		const bool grade_failed = [&]() {
			lua_getfield(L, previous, "grade_failed");
			const bool result = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return result;
		}();
		const bool site_clearance = [&]() {
			lua_getfield(L, previous, "site_clearance");
			const bool result = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return result;
		}();
		if (!complete || (!grade_failed && !site_clearance)) {
			const char *message =
					grade_failed ? "alternate foundation failed after grading"
					: site_clearance
							? "site requires safe clearing or repair"
							: "construction, delivery or final inspection is pending";
			luaL_unref(L, LUA_REGISTRYINDEX, previous_ref);
			return fail(message);
		}
		if (grade_failed) {
			lua_getfield(L, previous, "sector_grade_retry");
			const bool already_retried = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (already_retried) {
				luaL_unref(L, LUA_REGISTRYINDEX, previous_ref);
				return fail("alternate foundation already failed");
			}
			lua_getfield(L, previous, "origin");
			const int old_origin = absolute_index(L, -1);
			lua_getfield(L, old_origin, "x");
			const double x = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, old_origin, "y");
			const double y = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, old_origin, "z");
			const double z = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_pop(L, 1);
			lua_createtable(L, 0, 3);
			lua_pushnumber(L, x);
			lua_setfield(L, -2, "x");
			lua_pushnumber(L, std::max(-31000.0, y - 3.0));
			lua_setfield(L, -2, "y");
			lua_pushnumber(L, z);
			lua_setfield(L, -2, "z");
			const int lowered_origin = absolute_index(L, -1);
			lua_pushvalue(L, lowered_origin);
			lua_setfield(L, absolute_index(L, plot_origin - 1), "origin");
			lua_pop(L, 1);
			grade_retry = true;
		}
		lua_pop(L, 1);
		luaL_unref(L, LUA_REGISTRYINDEX, previous_ref);
	}
	lua_getfield(L, village, "building_wood");
	const std::string wood =
			lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "default:wood";
	lua_pop(L, 1);
	lua_getfield(L, api, "_house_plank_templates");
	if (!lua_istable(L, -1))
		return fail("house template unavailable");
	lua_getfield(L, -1, wood.c_str());
	if (lua_type(L, -1) != LUA_TSTRING)
		return fail("house template unavailable");
	const std::string house_template = lua_tostring(L, -1);
	lua_pop(L, 2);
	lua_getfield(L, village, "id");
	if (lua_isnil(L, -1))
		lua_pushvalue(L, 2);
	const int actual_village_id = absolute_index(L, -1);
	lua_getfield(L, sector, "id");
	if (lua_isnil(L, -1))
		return fail("sector id is unavailable");
	const int actual_sector_id = absolute_index(L, -1);
	lua_getfield(L, api, "plan_goal_house");
	if (!lua_isfunction(L, -1))
		return fail("sector house planner is unavailable");
	lua_pushvalue(L, actual_village_id);
	lua_pushvalue(L, actual_sector_id);
	lua_pushinteger(L, slot);
	lua_getfield(L, absolute_index(L, plot_origin - 1), "origin");
	lua_pushlstring(L, house_template.data(), house_template.size());
	lua_pushboolean(L, grade_retry);
	if (lua_pcall(L, 6, 3, 0) != 0)
		return fail("sector house planner failed");
	return 3;
}

int ModApiFmVillagePlanning::l_native_village_recruit_sector_candidate(lua_State *L)
{
	luaL_checkstack(L, 20, "native sector recruitment candidate stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int base = lua_gettop(L);
	const int api = absolute_index(L, 1);
	const int village = absolute_index(L, 2);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	if (lua_getfield(L, village, "alarm"), lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return fail("village alarm is active");
	}
	lua_pop(L, 1);
	lua_getfield(L, village, "setup_actor");
	const std::string actor = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	lua_getfield(L, village, "id");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		return fail("village id is unavailable");
	}
	const int village_id = absolute_index(L, -1);
	lua_getfield(L, api, "get_food_reserve");
	if (!lua_isfunction(L, -1))
		return fail("food reserve lookup is unavailable");
	lua_pushvalue(L, village_id);
	lua_pushlstring(L, actor.data(), actor.size());
	lua_getfield(L, api, "_meal_values");
	lua_pushinteger(L, 3);
	if (lua_pcall(L, 4, 1, 0) != 0)
		return fail("food reserve lookup failed");
	const bool reliable = lua_istable(L, -1) && [&]() {
		lua_getfield(L, -1, "reliable");
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	}();
	lua_pop(L, 1);
	if (!reliable)
		return fail("food reserve is unresolved");
	lua_getfield(L, village, "beds");
	std::vector<std::string> ids;
	if (lua_istable(L, -1)) {
		const int beds = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, beds) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING)
				ids.emplace_back(lua_tostring(L, -2));
			else if (lua_type(L, -2) == LUA_TNUMBER)
				ids.emplace_back(std::to_string(lua_tonumber(L, -2)));
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	std::sort(ids.begin(), ids.end());
	for (const std::string &id : ids) {
		lua_getfield(L, village, "beds");
		lua_getfield(L, -1, id.c_str());
		const int bed = absolute_index(L, -1);
		const bool available = lua_istable(L, bed) && [&]() {
			lua_getfield(L, bed, "resident");
			const bool empty = !lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, bed, "usable");
			const bool usable = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			return empty && usable;
		}();
		if (available) {
			lua_getfield(L, api, "guest_bed_is_reserved");
			if (!lua_isfunction(L, -1))
				return fail("guest bed reservation check is unavailable");
			lua_pushvalue(L, village);
			lua_pushlstring(L, id.data(), id.size());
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
					lua_getfield(L, api, "recruit_resident");
					if (!lua_isfunction(L, -1))
						return fail("resident recruitment is unavailable");
					lua_pushvalue(L, village_id);
					lua_pushlstring(L, id.data(), id.size());
					if (lua_pcall(L, 2, 2, 0) != 0)
						return fail("resident recruitment failed");
					return 2;
				}
			}
		}
		lua_pop(L, 2);
	}
	return fail("no vacant usable bed");
}

int ModApiFmVillagePlanning::l_native_village_plan_default_housing(lua_State *L)
{
	luaL_checkstack(L, 24, "native default housing planning stack");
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
	const char *initial_fields[] = {"alarm", "bootstrap_clearance", "building_wood",
			"grade_plan", "meeting", "pending_house_plot", "perimeter_expansion_blocked",
			"plot_cursor", "population_cap", "projects", "residents", "room_extension",
			"sector_plot_order_version", "sectors"};
	if (!push_village(initial_fields, std::size(initial_fields)) || lua_isnil(L, -1))
		return fail("unknown village");
	const int village = absolute_index(L, -1);
	auto field_truthy = [&](int table, const char *name) {
		lua_getfield(L, table, name);
		const bool result = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return result;
	};
	if (field_truthy(village, "perimeter_expansion_blocked")) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "perimeter handoff blocks village housing expansion");
		return 2;
	}
	lua_getfield(L, village, "residents");
	const int residents = absolute_index(L, -1);
	bool homeless = false;
	double population = 0.0;
	if (lua_istable(L, residents)) {
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			population += 1.0;
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "bed");
				if (!lua_toboolean(L, -1))
					homeless = true;
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	if (homeless) {
		lua_settop(L, base);
		lua_getfield(L, api, "plan_initial_housing");
		if (!lua_isfunction(L, -1))
			return fail("starter housing planner is unavailable");
		lua_pushvalue(L, village_id);
		if (lua_pcall(L, 1, 3, 0) != 0)
			return fail("starter housing planner failed");
		return 3;
	}
	lua_getfield(L, village, "population_cap");
	const double capacity = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 4.0;
	lua_pop(L, 1);
	bool project_active = false;
	lua_getfield(L, village, "projects");
	if (lua_istable(L, -1)) {
		const int projects = absolute_index(L, -1);
		lua_pushnil(L);
		while (!project_active && lua_next(L, projects) != 0) {
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "complete");
				project_active = !lua_toboolean(L, -1);
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	if (population >= std::max(1.0, capacity - 1.0) && !field_truthy(village, "alarm") &&
			!field_truthy(village, "pending_house_plot") &&
			!field_truthy(village, "bootstrap_clearance") &&
			!field_truthy(village, "room_extension") && !project_active) {
		lua_getfield(L, api, "plan_sector_expansion");
		const bool has_expansion = lua_isfunction(L, -1);
		lua_pop(L, 1);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "settings");
		lua_remove(L, -2);
		bool auto_sectors = false;
		if (!lua_isnil(L, -1)) {
			const int settings = absolute_index(L, -1);
			lua_getfield(L, -1, "get_bool");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, settings);
				lua_pushliteral(L, "fm_village_auto_sectors");
				lua_pushboolean(L, true);
				if (lua_pcall(L, 3, 1, 0) == 0) {
					auto_sectors = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
				} else {
					lua_pop(L, 1);
				}
			} else {
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		if (has_expansion && auto_sectors) {
			lua_settop(L, base);
			lua_getfield(L, api, "plan_sector_expansion");
			if (!lua_isfunction(L, -1))
				return fail("sector expansion planner is unavailable");
			lua_pushvalue(L, village_id);
			if (lua_pcall(L, 1, 2, 0) != 0)
				return fail("sector expansion planner failed");
			if (!lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				lua_pushliteral(L, "sector expansion survey pending");
			}
			return 2;
		}
	}
	lua_getfield(L, village, "building_wood");
	const char *wood =
			lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "default:wood";
	std::string wood_name(wood);
	lua_pop(L, 1);
	lua_getfield(L, api, "_house_plank_templates");
	if (!lua_istable(L, -1))
		return fail("no matching house template for village timber");
	lua_getfield(L, -1, wood_name.c_str());
	if (lua_type(L, -1) != LUA_TSTRING)
		return fail("no matching house template for village timber");
	std::string template_name = lua_tostring(L, -1);
	lua_pop(L, 2);
	lua_getfield(L, api, "sector_housing_offsets");
	bool has_sector_offsets = false;
	std::size_t sector_offset_count = 0;
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village);
		if (lua_pcall(L, 1, 1, 0) == 0) {
			if (lua_istable(L, -1)) {
				sector_offset_count = lua_objlen(L, -1);
				has_sector_offsets = sector_offset_count > 0;
			}
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	} else {
		lua_pop(L, 1);
	}
	const bool try_sector_plot = has_sector_offsets && !project_active &&
								 !field_truthy(village, "pending_house_plot") &&
								 !field_truthy(village, "bootstrap_clearance") &&
								 !field_truthy(village, "grade_plan") &&
								 population < capacity;
	if (try_sector_plot) {
		lua_settop(L, base);
		lua_getfield(L, api, "plan_plot");
		if (!lua_isfunction(L, -1))
			return fail("sector house planner is unavailable");
		lua_pushvalue(L, village_id);
		lua_pushlstring(L, template_name.data(), template_name.size());
		if (lua_pcall(L, 2, 3, 0) != 0)
			return fail("sector house planner failed");
		if (lua_toboolean(L, base + 1))
			return 3;
		const bool has_plot_reason = lua_toboolean(L, base + 3) != 0;
		std::string plot_reason;
		if (has_plot_reason && lua_type(L, base + 3) == LUA_TSTRING)
			plot_reason = lua_tostring(L, base + 3);
		lua_settop(L, base);
		const char *refresh_fields[] = {"bootstrap_clearance", "grade_plan",
				"pending_house_plot", "plot_cursor", "sector_plot_order_version"};
		if (!push_village(refresh_fields, std::size(refresh_fields)) || lua_isnil(L, -1))
			return fail("village unavailable after sector plot survey");
		const int refreshed = absolute_index(L, -1);
		if (field_truthy(refreshed, "pending_house_plot") ||
				field_truthy(refreshed, "bootstrap_clearance") ||
				field_truthy(refreshed, "grade_plan")) {
			lua_settop(L, base);
			lua_pushnil(L);
			if (plot_reason.empty())
				lua_pushliteral(L, "preparing an admitted sector house plot");
			else
				lua_pushlstring(L, plot_reason.data(), plot_reason.size());
			return 2;
		}
		lua_getfield(L, refreshed, "plot_cursor");
		const double surveyed = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		lua_getfield(L, refreshed, "sector_plot_order_version");
		const bool wrong_order =
				lua_type(L, -1) != LUA_TNUMBER || lua_tonumber(L, -1) != 1.0;
		lua_pop(L, 1);
		if (wrong_order || surveyed < static_cast<double>(sector_offset_count)) {
			lua_settop(L, base);
			lua_pushnil(L);
			if (plot_reason.empty())
				lua_pushliteral(L, "surveying admitted sector house plots");
			else
				lua_pushlstring(L, plot_reason.data(), plot_reason.size());
			return 2;
		}
	}
	if (!field_truthy(village, "pending_house_plot")) {
		lua_getfield(L, api, "plan_room_extension");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, village_id);
			if (lua_pcall(L, 1, 2, 0) != 0)
				return fail("room extension planner failed");
			if (lua_toboolean(L, -2))
				return 2;
			lua_pop(L, 2);
		} else {
			lua_pop(L, 1);
		}
	}
	lua_settop(L, base);
	lua_getfield(L, api, "plan_plot");
	if (!lua_isfunction(L, -1))
		return fail("central house planner is unavailable");
	lua_pushvalue(L, village_id);
	lua_pushlstring(L, template_name.data(), template_name.size());
	if (lua_pcall(L, 2, 3, 0) != 0) {
		const char *detail = lua_tostring(L, -1);
		const std::string error = std::string("central house planner failed: ") +
								  (detail ? detail : "unknown error");
		return fail(error.c_str());
	}
	return 3;
}

int ModApiFmVillagePlanning::l_native_village_attach_build_job_goal(lua_State *L)
{
	luaL_checkstack(L, 24, "native build goal attachment stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	const int base = lua_gettop(L);
	auto fail = [&](const std::string &message) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	lua_getfield(L, 3, "step");
	if (lua_type(L, -1) != LUA_TNUMBER)
		return fail("invalid legacy build job");
	lua_getfield(L, 3, "goal_key");
	const bool has_goal_key = !lua_isnil(L, -1) && lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, 3, "goal_step");
	const bool has_goal_step = !lua_isnil(L, -1) && lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	auto save_village = [&]() {
		lua_getfield(L, 1, "_save");
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushvalue(L, 2);
		const bool called = lua_pcall(L, 1, 1, 0) == 0;
		const bool saved = called && lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return saved;
	};
	auto restore_job_goal = [&](int snapshot) {
		for (const char *field :
				{"goal_key", "goal_step", "goal_revision", "goal_step_revision"}) {
			lua_getfield(L, snapshot, field);
			lua_setfield(L, 3, field);
		}
	};
	auto restore_marked_step = [&](int change) {
		lua_getfield(L, change, "step");
		if (lua_istable(L, -1)) {
			const int step = absolute_index(L, -1);
			lua_getfield(L, change, "status");
			lua_setfield(L, step, "status");
			lua_getfield(L, change, "job_id");
			lua_setfield(L, step, "job_id");
		}
		lua_pop(L, 1);
		lua_getfield(L, change, "priority");
		lua_setfield(L, 3, "priority");
	};
	if (has_goal_key && has_goal_step) {
		lua_getfield(L, 2, "goals");
		if (lua_istable(L, -1)) {
			const int goals = absolute_index(L, -1);
			lua_getfield(L, 3, "goal_key");
			lua_gettable(L, goals);
			if (lua_istable(L, -1)) {
				const int goal = absolute_index(L, -1);
				lua_getfield(L, goal, "steps");
				if (lua_istable(L, -1)) {
					const int steps = absolute_index(L, -1);
					lua_getfield(L, 3, "goal_step");
					lua_gettable(L, steps);
					if (lua_istable(L, -1)) {
						const int step = absolute_index(L, -1);
						lua_getfield(L, goal, "revision");
						lua_getfield(L, 3, "goal_revision");
						const bool goal_revision_matches = lua_rawequal(L, -1, -2) != 0;
						lua_pop(L, 2);
						lua_getfield(L, step, "revision");
						lua_getfield(L, 3, "goal_step_revision");
						const bool step_revision_matches = lua_rawequal(L, -1, -2) != 0;
						lua_pop(L, 2);
						lua_getfield(L, step, "status");
						const char *status = lua_tostring(L, -1);
						const bool queued = status && std::strcmp(status, "queued") == 0;
						lua_pop(L, 1);
						lua_getfield(L, step, "job_id");
						lua_getfield(L, 3, "id");
						const bool job_matches = lua_rawequal(L, -1, -2) != 0;
						lua_pop(L, 2);
						if (goal_revision_matches && step_revision_matches && queued &&
								job_matches) {
							lua_getfield(L, 3, "priority");
							const int previous_priority = absolute_index(L, -1);
							const double current =
									lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
							lua_getfield(L, goal, "priority");
							const double priority = lua_type(L, -1) == LUA_TNUMBER
															? lua_tonumber(L, -1)
															: 0.0;
							lua_pop(L, 1);
							const double updated = std::max(current, priority);
							const bool changed =
									lua_type(L, previous_priority) != LUA_TNUMBER ||
									lua_tonumber(L, previous_priority) != updated;
							if (changed) {
								lua_pushnumber(L, updated);
								lua_setfield(L, 3, "priority");
								if (!save_village()) {
									lua_pushvalue(L, previous_priority);
									lua_setfield(L, 3, "priority");
									return fail(
											"could not update queued build goal priority");
								}
							}
							lua_pushboolean(L, true);
							return 1;
						}
					}
				}
			}
		}
		// Existing goal tags are authoritative. Do not silently retarget a stale
		// goal job to whichever build project currently owns the legacy step.
		lua_pushboolean(L, true);
		return 1;
	}

	lua_getfield(L, 2, "projects");
	if (!lua_istable(L, -1))
		return fail("build step is absent from its goal");
	const int projects = absolute_index(L, -1);
	lua_getfield(L, 3, "project");
	const int project_id = absolute_index(L, -1);
	lua_pushvalue(L, project_id);
	lua_gettable(L, projects);
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_getglobal(L, "tostring");
		lua_pushvalue(L, project_id);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return fail("invalid build project identifier");
		lua_gettable(L, projects);
	}
	if (!lua_istable(L, -1))
		return fail("build step is absent from its goal");
	const int project = absolute_index(L, -1);
	lua_getfield(L, 1, "_project_template");
	if (!lua_isfunction(L, -1))
		return fail("build project template lookup is unavailable");
	lua_pushvalue(L, project);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return fail("build project template lookup failed");
	const int template_definition = absolute_index(L, -1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_ensure_build_project_goal");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("build project goal construction is unavailable");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, project);
	lua_pushvalue(L, template_definition);
	lua_getfield(L, 3, "step");
	if (lua_pcall(L, 5, 2, 0) != 0)
		return fail("could not construct build project goal");
	if (lua_isnil(L, -2)) {
		const char *error_text = lua_tostring(L, -1);
		const std::string error =
				error_text ? error_text : "build step is absent from its goal";
		return fail(error);
	}
	const int key = absolute_index(L, -2);
	lua_getfield(L, 2, "goals");
	const int goals = absolute_index(L, -1);
	lua_pushvalue(L, key);
	lua_gettable(L, goals);
	if (!lua_istable(L, -1))
		return fail("build step is absent from its goal");
	const int goal = absolute_index(L, -1);
	lua_getfield(L, goal, "steps");
	if (!lua_istable(L, -1))
		return fail("build step is absent from its goal");
	const int steps = absolute_index(L, -1);
	lua_getfield(L, 3, "step");
	lua_getglobal(L, "tostring");
	lua_pushvalue(L, -2);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return fail("invalid build step identifier");
	size_t step_key_size = 0;
	const char *step_key_text = lua_tolstring(L, -1, &step_key_size);
	if (!step_key_text)
		return fail("invalid build step identifier");
	const std::string step_key(step_key_text, step_key_size);
	lua_pop(L, 1);
	lua_pushlstring(L, step_key.data(), step_key.size());
	lua_gettable(L, steps);
	if (!lua_istable(L, -1))
		return fail("build step is absent from its goal");
	const int step = absolute_index(L, -1);
	lua_createtable(L, 0, 4);
	const int old = absolute_index(L, -1);
	for (const char *field :
			{"goal_key", "goal_step", "goal_revision", "goal_step_revision"}) {
		lua_getfield(L, 3, field);
		lua_setfield(L, old, field);
	}
	lua_pushvalue(L, key);
	lua_setfield(L, 3, "goal_key");
	lua_pushlstring(L, step_key.data(), step_key.size());
	lua_setfield(L, 3, "goal_step");
	lua_getfield(L, goal, "revision");
	lua_setfield(L, 3, "goal_revision");
	lua_getfield(L, step, "revision");
	lua_setfield(L, 3, "goal_step_revision");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_mark_goal_job_queued");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		restore_job_goal(old);
		return fail("goal job linking is unavailable");
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 3, 2, 0) != 0) {
		restore_job_goal(old);
		return fail("could not link build goal job");
	}
	if (lua_isboolean(L, -2) && !lua_toboolean(L, -2)) {
		const char *error_text = lua_tostring(L, -1);
		const std::string error = error_text ? error_text : "goal step is unavailable";
		restore_job_goal(old);
		return fail(error);
	}
	const int change = absolute_index(L, -2);
	lua_getfield(L, 1, "_save");
	if (!lua_isfunction(L, -1)) {
		restore_marked_step(change);
		restore_job_goal(old);
		return fail("village storage is unavailable");
	}
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		restore_marked_step(change);
		restore_job_goal(old);
		return fail("could not save legacy build goal");
	}
	lua_pushboolean(L, true);
	return 1;
}
