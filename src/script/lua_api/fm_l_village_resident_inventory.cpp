// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace
{
bool push_core_function(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 1);
	return false;
}

bool valid_id(lua_State *L, int index)
{
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	std::size_t length = 0;
	const char *id = lua_tolstring(L, index, &length);
	if (length == 0 || length > 64)
		return false;
	for (std::size_t i = 0; i < length; ++i) {
		const char c = id[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
					(c >= '0' && c <= '9') || c == '_' || c == '-'))
			return false;
	}
	return true;
}

bool has_job_lease(lua_State *L, int village, int resident, int lease, int api)
{
	if (!lua_istable(L, lease) || !lua_istable(L, api))
		return false;
	lua_getfield(L, api, "has_job_lease");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	lua_getfield(L, lease, "job_id");
	lua_getfield(L, lease, "token");
	if (lua_pcall(L, 4, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool accepted = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return accepted;
}

bool resident_busy(lua_State *L, int village, int resident, int api)
{
	lua_getfield(L, api, "is_resident_busy");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return true;
	}
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return true;
	}
	const bool busy = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return busy;
}

bool push_store_resident(lua_State *L, int village, int resident)
{
	if (!push_core_function(L, "native_village_store_resident"))
		return false;
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	return lua_istable(L, -1);
}

bool persist_resident_fields(lua_State *L, int village, int resident, int fields)
{
	if (!push_core_function(L, "native_village_store_set_resident_fields"))
		return false;
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, fields);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return saved;
}

bool push_inventory_plan(lua_State *L, const char *function, int inventory, int item,
		int amount, bool harvest, int size)
{
	if (!push_core_function(L, function))
		return false;
	lua_pushvalue(L, inventory);
	lua_pushvalue(L, item);
	const bool stow = std::string_view(function) == "native_village_apply_stow_plan";
	if (stow) {
		lua_pushinteger(L, size);
		lua_pushboolean(L, harvest);
	} else {
		lua_pushinteger(L, amount);
	}
	const int arguments = stow ? 4 : 3;
	if (lua_pcall(L, arguments, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	return lua_istable(L, -1);
}

bool store_job_fields(lua_State *L, int village, int job, int fields)
{
	if (!push_core_function(L, "native_village_store_set_job_fields"))
		return false;
	lua_pushvalue(L, village);
	lua_pushvalue(L, job);
	lua_pushvalue(L, fields);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return saved;
}

void push_empty_array(lua_State *L)
{
	lua_createtable(L, 0, 0);
}

void push_string_array(lua_State *L, const char *a, const char *b, const char *c,
		const char *d, const char *e)
{
	const char *values[] = {a, b, c, d, e};
	lua_createtable(L, 5, 0);
	for (int i = 0; i < 5; ++i) {
		lua_pushstring(L, values[i]);
		lua_rawseti(L, -2, i + 1);
	}
}

bool push_build_batch(lua_State *L, int resident, int projects, int api, int *steps_index,
		int *first_step)
{
	*steps_index = 0;
	*first_step = 1;
	lua_getfield(L, resident, "build_batch");
	const int batch = lua_gettop(L);
	if (!lua_istable(L, batch)) {
		lua_pop(L, 1);
		return false;
	}
	if (!push_core_function(L, "get_gametime")) {
		lua_pop(L, 1);
		return false;
	}
	if (lua_pcall(L, 0, 1, 0) != 0 || !lua_isnumber(L, -1)) {
		if (!lua_isnone(L, -1))
			lua_pop(L, 1);
		lua_pop(L, 1);
		return false;
	}
	const lua_Number now = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, batch, "until_time");
	const bool live = lua_isnumber(L, -1) && now <= lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!live) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, batch, "project");
	lua_gettable(L, projects);
	const int project = lua_gettop(L);
	if (!lua_istable(L, project)) {
		lua_pop(L, 2);
		return false;
	}
	lua_getfield(L, project, "complete");
	const bool complete = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, project, "next_step");
	const bool next_valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
							lua_tonumber(L, -1) >= 1 &&
							std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
	if (next_valid)
		*first_step = static_cast<int>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	if (complete || !next_valid) {
		lua_pop(L, 2);
		return false;
	}
	lua_getfield(L, api, "_project_template");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 3);
		return false;
	}
	lua_pushvalue(L, project);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		if (!lua_isnone(L, -1))
			lua_pop(L, 1);
		lua_pop(L, 2);
		return false;
	}
	const int build_template = lua_gettop(L);
	lua_getfield(L, build_template, "steps");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 4);
		return false;
	}
	*steps_index = lua_gettop(L);
	return true;
}

void push_bool(lua_State *L, bool value)
{
	lua_pushboolean(L, value);
}
} // namespace

int ModApiFmMob::l_native_village_resident_inventory_stow(lua_State *L)
{
	luaL_checkstack(L, 32, "native resident inventory stow stack");
	if (!valid_id(L, 1) || !valid_id(L, 2) || !lua_istable(L, 4) ||
			lua_type(L, 5) != LUA_TSTRING)
		return 0;
	const std::string_view mode(lua_tostring(L, 5));
	const bool harvest = mode == "harvest";
	const bool idle = mode == "idle";
	if (mode != "job" && !harvest && !idle)
		return 0;
	const bool lease_valid = !idle && has_job_lease(L, 1, 2, 3, 4);
	if ((!idle && !lease_valid) || (idle && resident_busy(L, 1, 2, 4))) {
		push_bool(L, false);
		return 1;
	}
	if (!push_store_resident(L, 1, 2) || !lua_istable(L, -1)) {
		push_bool(L, false);
		return 1;
	}
	const int resident = lua_gettop(L);
	lua_getfield(L, resident, "transfer");
	const bool transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	const bool carried = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
	const int carried_index = lua_gettop(L);
	if (transfer || !carried) {
		push_bool(L, false);
		return 1;
	}
	int job = 0;
	bool quarry_cargo = false;
	if (harvest) {
		lua_getfield(L, 3, "job_id");
		job = lua_gettop(L);
		if (!push_core_function(L, "native_village_store_job_fields")) {
			push_bool(L, false);
			return 1;
		}
		lua_pushvalue(L, 1);
		lua_pushvalue(L, job);
		push_string_array(
				L, "kind", "harvest_phase", "resident", "cargo_collected", "area_id");
		if (lua_pcall(L, 3, 1, 0) != 0 || !lua_istable(L, -1)) {
			if (!lua_isnone(L, -1))
				lua_pop(L, 1);
			push_bool(L, false);
			return 1;
		}
		const int saved_job = lua_gettop(L);
		lua_getfield(L, saved_job, "kind");
		const bool is_gather = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "gather";
		lua_pop(L, 1);
		lua_getfield(L, saved_job, "harvest_phase");
		const bool harvested = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "harvested";
		lua_pop(L, 1);
		lua_getfield(L, saved_job, "resident");
		const bool owned = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 2);
		lua_pop(L, 1);
		lua_getfield(L, saved_job, "area_id");
		lua_getfield(L, 4, "quarry_descent_area_id");
		quarry_cargo = lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING &&
					   lua_equal(L, -2, -1);
		lua_pop(L, 2);
		if (!is_gather || !harvested || !owned) {
			push_bool(L, false);
			return 1;
		}
	}
	lua_getfield(L, resident, "inventory");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int inventory = lua_gettop(L);
	if (!push_inventory_plan(L, "native_village_apply_stow_plan", inventory,
				carried_index, 0, harvest, 8)) {
		push_bool(L, false);
		return 1;
	}
	const int planned_inventory = lua_gettop(L);
	lua_createtable(L, 0, quarry_cargo ? 3 : 2);
	lua_pushvalue(L, planned_inventory);
	lua_setfield(L, -2, "inventory");
	lua_pushliteral(L, "");
	lua_setfield(L, -2, "carried");
	if (quarry_cargo) {
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "quarry_cargo");
	}
	const int updates = lua_gettop(L);
	if (!persist_resident_fields(L, 1, 2, updates)) {
		push_bool(L, false);
		return 1;
	}
	if (harvest) {
		lua_createtable(L, 0, 1);
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "cargo_collected");
		const int updates = lua_gettop(L);
		if (!store_job_fields(L, 1, job, updates)) {
			push_bool(L, false);
			return 1;
		}
	}
	push_bool(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_resident_inventory_take(lua_State *L)
{
	luaL_checkstack(L, 28, "native resident inventory take stack");
	if (!valid_id(L, 1) || !valid_id(L, 2) || lua_type(L, 4) != LUA_TSTRING ||
			!lua_istable(L, 6) || !has_job_lease(L, 1, 2, 3, 6)) {
		push_bool(L, false);
		return 1;
	}
	const lua_Number requested = lua_isnumber(L, 5) ? lua_tonumber(L, 5) : 1;
	if (!std::isfinite(requested) || requested > 65535) {
		push_bool(L, false);
		return 1;
	}
	const lua_Number normalized = std::max(1.0, std::floor(requested));
	if (!push_store_resident(L, 1, 2) || !lua_istable(L, -1)) {
		push_bool(L, false);
		return 1;
	}
	const int resident = lua_gettop(L);
	lua_getfield(L, resident, "transfer");
	const bool transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	const bool carrying = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
	lua_pop(L, 1);
	if (transfer || carrying) {
		push_bool(L, false);
		return 1;
	}
	lua_getfield(L, resident, "inventory");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int inventory = lua_gettop(L);
	if (!push_inventory_plan(L, "native_village_apply_take_plan", inventory, 4,
				static_cast<int>(normalized), false, 0)) {
		push_bool(L, false);
		return 1;
	}
	const int plan = lua_gettop(L);
	lua_getfield(L, plan, "inventory");
	const int updated_inventory = lua_gettop(L);
	lua_getfield(L, plan, "taken");
	const int taken = lua_gettop(L);
	if (!lua_istable(L, updated_inventory) || lua_type(L, taken) != LUA_TSTRING) {
		push_bool(L, false);
		return 1;
	}
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, updated_inventory);
	lua_setfield(L, -2, "inventory");
	lua_pushvalue(L, taken);
	lua_setfield(L, -2, "carried");
	const int updates = lua_gettop(L);
	push_bool(L, persist_resident_fields(L, 1, 2, updates));
	return 1;
}

int ModApiFmMob::l_native_village_resident_inventory_stage(lua_State *L)
{
	luaL_checkstack(L, 40, "native resident inventory delivery stack");
	if (!valid_id(L, 1) || !valid_id(L, 2) || !lua_istable(L, 4) ||
			!has_job_lease(L, 1, 2, 3, 4)) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (!push_store_resident(L, 1, 2) || !lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int resident = lua_gettop(L);
	lua_getfield(L, resident, "transfer");
	const bool transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	const bool carrying = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
	lua_pop(L, 1);
	if (transfer || carrying) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, resident, "inventory");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int inventory = lua_gettop(L);
	if (!push_core_function(L, "native_village_store_field")) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "projects");
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int projects = lua_gettop(L);
	int steps = 0;
	int first_step = 1;
	const bool has_batch =
			lua_istable(L, projects) &&
			push_build_batch(L, resident, projects, 4, &steps, &first_step);
	if (!push_core_function(L, "native_mob_resident_inventory_counts")) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, inventory);
	push_empty_array(L);
	lua_pushinteger(L, 8);
	lua_pushnil(L);
	if (has_batch)
		lua_pushvalue(L, steps);
	else
		lua_pushnil(L);
	if (has_batch)
		lua_pushinteger(L, first_step);
	else
		lua_pushnil(L);
	if (lua_pcall(L, 6, 1, 0) != 0 || !lua_istable(L, -1)) {
		if (!lua_isnone(L, -1))
			lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int summary = lua_gettop(L);
	lua_getfield(L, summary, "deliverable_index");
	const bool index_valid = lua_isnumber(L, -1) && lua_tonumber(L, -1) >= 0 &&
							 std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
	const lua_Integer index = index_valid ? lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	if (!index_valid) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (index == 0) {
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_getfield(L, summary, "deliverable_item");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int carried = lua_gettop(L);
	lua_createtable(L, static_cast<int>(lua_objlen(L, inventory)), 0);
	const int updated = lua_gettop(L);
	for (std::size_t slot = 1; slot <= lua_objlen(L, inventory); ++slot) {
		if (static_cast<lua_Integer>(slot) == index) {
			lua_pushliteral(L, "");
		} else {
			lua_rawgeti(L, inventory, static_cast<int>(slot));
		}
		lua_rawseti(L, updated, static_cast<int>(slot));
	}
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, carried);
	lua_setfield(L, -2, "carried");
	lua_pushvalue(L, updated);
	lua_setfield(L, -2, "inventory");
	const int updates = lua_gettop(L);
	lua_pushboolean(L, persist_resident_fields(L, 1, 2, updates));
	if (!lua_toboolean(L, -1))
		return 1;
	lua_pop(L, 1);
	lua_pushboolean(L, true);
	lua_pushboolean(L, true);
	return 2;
}

int ModApiFmMob::l_native_village_resident_inventory_pending_count(lua_State *L)
{
	luaL_checkstack(L, 32, "native resident pending delivery count stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushinteger(L, 0);
		return 1;
	}
	const int village = 1;
	const int resident = 2;
	const int api = 3;
	lua_getfield(L, village, "projects");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int projects = lua_gettop(L);
	int steps = 0;
	int first_step = 1;
	const bool has_batch =
			push_build_batch(L, resident, projects, api, &steps, &first_step);
	lua_getfield(L, resident, "inventory");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int inventory = lua_gettop(L);
	if (!push_core_function(L, "native_mob_resident_inventory_counts")) {
		lua_pushinteger(L, 0);
		return 1;
	}
	lua_pushvalue(L, inventory);
	push_empty_array(L);
	lua_pushinteger(L, 8);
	lua_pushnil(L);
	if (has_batch)
		lua_pushvalue(L, steps);
	else
		lua_pushnil(L);
	if (has_batch)
		lua_pushinteger(L, first_step);
	else
		lua_pushnil(L);
	if (lua_pcall(L, 6, 1, 0) != 0 || !lua_istable(L, -1)) {
		if (!lua_isnone(L, -1))
			lua_pop(L, 1);
		lua_pushinteger(L, 0);
		return 1;
	}
	lua_getfield(L, -1, "eligible_deliverable_count");
	const lua_Number count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	const lua_Integer result =
			std::isfinite(count) && count >= 0 && std::floor(count) == count
					? static_cast<lua_Integer>(count)
					: 0;
	lua_pushinteger(L, result);
	return 1;
}

int ModApiFmMob::l_native_village_resident_inventory_query(lua_State *L)
{
	luaL_checkstack(L, 24, "native resident inventory query stack");
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	const std::string_view operation(lua_tostring(L, 1));
	if (operation == "delivery_available") {
		if (!lua_istable(L, 2)) {
			lua_pushnil(L);
			return 1;
		}
		const int job = 2;
		const int resident = 3;
		const int resident_id = 4;
		const int village = 5;
		const int api = 6;
		lua_getfield(L, job, "kind");
		const bool delivery = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "deliver";
		lua_pop(L, 1);
		lua_getfield(L, job, "inventory_delivery");
		const bool enabled = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!delivery || !enabled) {
			lua_pushnil(L);
			return 1;
		}
		if (!lua_istable(L, resident) || lua_type(L, resident_id) != LUA_TSTRING) {
			lua_pushboolean(L, false);
			return 1;
		}
		lua_getfield(L, job, "resident");
		const bool owner =
				lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, resident_id);
		lua_pop(L, 1);
		lua_getfield(L, resident, "transfer");
		const bool transfer = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (!owner || transfer) {
			lua_pushboolean(L, false);
			return 1;
		}
		lua_getfield(L, resident, "carried");
		const bool carrying = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
		lua_pop(L, 1);
		if (carrying) {
			lua_pushboolean(L, true);
			return 1;
		}
		if (!lua_istable(L, village) || !lua_istable(L, api) ||
				!push_core_function(
						L, "native_village_resident_inventory_pending_count")) {
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushvalue(L, village);
		lua_pushvalue(L, resident);
		lua_pushvalue(L, api);
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		const bool available = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
		lua_pushboolean(L, available);
		return 1;
	}
	if (operation != "summary" && operation != "count" && operation != "has_free_slot" &&
			operation != "quarry_full" && operation != "item_count" &&
			operation != "item_counts" && operation != "can_store") {
		lua_pushnil(L);
		return 1;
	}
	auto push_default = [&]() {
		if (operation == "summary" || operation == "item_counts")
			lua_pushnil(L);
		else if (operation == "has_free_slot" || operation == "quarry_full" ||
				 operation == "can_store")
			lua_pushboolean(L, false);
		else
			lua_pushinteger(L, 0);
	};
	if (!lua_istable(L, 2)) {
		push_default();
		return 1;
	}
	if (operation == "can_store") {
		if (lua_type(L, 3) != LUA_TSTRING) {
			lua_pushboolean(L, false);
			return 1;
		}
		const lua_Number count = lua_isnumber(L, 4) ? lua_tonumber(L, 4) : 1;
		if (!std::isfinite(count)) {
			lua_pushboolean(L, false);
			return 1;
		}
		lua_getfield(L, 2, "inventory");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
		}
		const int inventory = lua_gettop(L);
		if (!push_core_function(L, "native_mob_resident_inventory_can_store")) {
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushvalue(L, inventory);
		lua_pushvalue(L, 3);
		lua_pushnumber(L, std::max(1.0, std::floor(count)));
		lua_pushinteger(L, 8);
		if (lua_pcall(L, 4, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		const bool accepted =
				lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1) != 0;
		lua_pushboolean(L, accepted);
		return 1;
	}
	if (operation == "quarry_full" && lua_istable(L, 3)) {
		lua_getfield(L, 3, "deliverable_count");
		const bool has_items = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
		lua_pop(L, 1);
		lua_getfield(L, 3, "has_free_slot");
		const bool free_slot = lua_toboolean(L, -1) != 0;
		lua_pushboolean(L, has_items && !free_slot);
		return 1;
	}
	int names = 3;
	if (operation == "count" || operation == "has_free_slot" || operation == "summary" ||
			operation == "quarry_full") {
		push_empty_array(L);
		names = lua_gettop(L);
	} else if (operation == "item_count") {
		if (lua_type(L, 3) != LUA_TSTRING) {
			lua_pushinteger(L, 0);
			return 1;
		}
		lua_createtable(L, 1, 0);
		lua_pushvalue(L, 3);
		lua_rawseti(L, -2, 1);
		names = lua_gettop(L);
	} else if (operation != "item_counts") {
		lua_pushnil(L);
		return 1;
	} else if (!lua_istable(L, names)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 2, "inventory");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int inventory = lua_gettop(L);
	if (!push_core_function(L, "native_mob_resident_inventory_counts")) {
		push_default();
		return 1;
	}
	lua_pushvalue(L, inventory);
	lua_pushvalue(L, names);
	lua_pushinteger(L, 8);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushnil(L);
	if (lua_pcall(L, 6, 1, 0) != 0 || !lua_istable(L, -1)) {
		if (!lua_isnone(L, -1))
			lua_pop(L, 1);
		push_default();
		return 1;
	}
	const int summary = lua_gettop(L);
	if (operation == "summary" || operation == "item_counts")
		return 1;
	if (operation == "has_free_slot") {
		lua_getfield(L, summary, "has_free_slot");
		return 1;
	}
	if (operation == "quarry_full") {
		lua_getfield(L, summary, "deliverable_count");
		const bool has_items = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
		lua_pop(L, 1);
		lua_getfield(L, summary, "has_free_slot");
		const bool free_slot = lua_toboolean(L, -1) != 0;
		lua_pushboolean(L, has_items && !free_slot);
		return 1;
	}
	if (operation == "item_count") {
		lua_getfield(L, summary, lua_tostring(L, 3));
		const lua_Number count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
		lua_pushinteger(L,
				std::isfinite(count) && count >= 0 ? static_cast<lua_Integer>(count) : 0);
		return 1;
	}
	lua_getfield(L, summary, "deliverable_count");
	const lua_Number count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pushinteger(
			L, std::isfinite(count) && count >= 0 ? static_cast<lua_Integer>(count) : 0);
	return 1;
}
