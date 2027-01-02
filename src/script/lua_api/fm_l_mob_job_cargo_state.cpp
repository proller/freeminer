// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_job_cargo_common.h"

int ModApiFmMob::l_native_mob_job_cargo_state(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	const int jobs = 1;
	const int resident = 2;
	const int resident_id = 3;
	const int job_count = static_cast<int>(lua_objlen(L, jobs));
	lua_getfield(L, resident, "carried");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int carried = lua_gettop(L);
	if (lua_type(L, carried) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const std::string_view carried_text(lua_tostring(L, carried));
	const bool has_carried = !carried_text.empty();
	ItemStack carried_stack;
	if (has_carried)
		carried_stack = read_item(L, carried, getGameDef(L)->idef());

	auto truthy = [&](int table, const char *field) {
		lua_getfield(L, table, field);
		const bool result = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return result;
	};
	auto is_nil = [&](int table, const char *field) {
		lua_getfield(L, table, field);
		const bool result = lua_isnil(L, -1);
		lua_pop(L, 1);
		return result;
	};
	auto equals = [&](int table, const char *field, int value) {
		lua_getfield(L, table, field);
		const bool result = lua_equal(L, -1, value);
		lua_pop(L, 1);
		return result;
	};
	auto equals_text = [&](int table, const char *field, std::string_view text) {
		lua_getfield(L, table, field);
		const bool result = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == text;
		lua_pop(L, 1);
		return result;
	};
	auto equals_field = [&](int left, const char *left_field, int right,
								const char *right_field) {
		lua_getfield(L, left, left_field);
		lua_getfield(L, right, right_field);
		const bool result = lua_equal(L, -1, -2);
		lua_pop(L, 2);
		return result;
	};
	auto is_kind = [&](int job, std::string_view kind) {
		return equals_text(job, "kind", kind);
	};
	auto is_resident = [&](int job) { return equals(job, "resident", resident_id); };
	auto resident_optional = [&](int job) {
		return !truthy(job, "resident") || is_resident(job);
	};
	auto stack_is = [&](std::string_view name, u16 count) {
		return carried_stack.name == name && carried_stack.count == count;
	};
	auto text_or_default_matches = [&](int table, const char *field,
										   std::string_view fallback,
										   std::string_view actual) {
		lua_getfield(L, table, field);
		const bool result =
				lua_toboolean(L, -1)
						? (lua_type(L, -1) == LUA_TSTRING &&
								  std::string_view(lua_tostring(L, -1)) == actual)
						: fallback == actual;
		lua_pop(L, 1);
		return result;
	};

	lua_getfield(L, resident, "transfer");
	const int transfer = lua_gettop(L);
	const bool has_transfer = lua_toboolean(L, transfer);
	if (has_transfer && !lua_istable(L, transfer)) {
		lua_pop(L, 2);
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, resident, "inventory");
	const int inventory = lua_gettop(L);
	if (lua_toboolean(L, inventory) && !lua_istable(L, inventory)) {
		lua_pop(L, 3);
		lua_pushnil(L);
		return 1;
	}
	const std::size_t inventory_count =
			lua_istable(L, inventory) ? lua_objlen(L, inventory) : 0;
	bool has_deliverable_inventory = false;
	if (lua_istable(L, inventory)) {
		IItemDefManager *itemdef = getGameDef(L)->idef();
		for (std::size_t i = 1; i <= inventory_count; ++i) {
			lua_rawgeti(L, inventory, static_cast<int>(i));
			if (lua_type(L, -1) == LUA_TSTRING) {
				ItemStack stack = read_item(L, -1, itemdef);
				if (!stack.empty() && stack.getDefinition(itemdef).type != ITEM_TOOL)
					has_deliverable_inventory = true;
			}
			lua_pop(L, 1);
			if (has_deliverable_inventory)
				break;
		}
	}
	lua_pop(L, 1);
	lua_createtable(L, job_count, 0);
	const int results = lua_gettop(L);

	for (int i = 1; i <= job_count; ++i) {
		lua_rawgeti(L, jobs, i);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 3);
			lua_pushnil(L);
			return 1;
		}
		const int job = lua_gettop(L);
		bool available = true;
		// Loose-drop pickup uses the exact carried-item transfer, not resident
		// inventory. Full inventories are delivered after pickup by the handler.
		if (available && has_transfer) {
			const bool transfer_job_matches = !truthy(transfer, "job_id") ||
											  equals_field(transfer, "job_id", job, "id");
			if (!is_resident(job) || !transfer_job_matches)
				available = false;
		}

		if (has_carried) {
			if (available) {
				if (is_kind(job, "deliver")) {
					available = is_resident(job);
					bool matched_return = false;
					if (available) {
						lua_pushnil(L);
						while (lua_next(L, jobs) != 0) {
							const int pending = lua_gettop(L);
							if (lua_istable(L, pending) &&
									truthy(pending, "returning_seed") &&
									equals(pending, "resident", resident_id) &&
									equals(pending, "return_item", carried)) {
								matched_return = true;
								available = equals_field(job, "actor", pending, "actor");
								if (available && truthy(job, "returning_seed_job"))
									available = equals_field(
											job, "returning_seed_job", pending, "id");
								if (available && truthy(pending, "return_delivery_id"))
									available = equals_field(
											pending, "return_delivery_id", job, "id");
								lua_pop(L, 2);
								break;
							}
							lua_pop(L, 1);
						}
					}
					if (available && !matched_return)
						available = true;
				} else if (is_kind(job, "gather")) {
					available = equals_text(job, "harvest_phase", "harvested") &&
								(equals(job, "harvest_resident", resident_id) ||
										is_resident(job));
				} else if (is_kind(job, "build")) {
					if (truthy(job, "build_item"))
						available =
								is_resident(job) && equals(job, "build_item", carried);
					else
						available = resident_optional(job) &&
									equals_text(job, "item", carried_stack.name) &&
									carried_stack.count == 1;
				} else if (is_kind(job, "path_repair_fill")) {
					available = is_resident(job) && equals(job, "fill_item", carried) &&
								carried_stack.count == 1;
				} else if (is_kind(job, "cook") || is_kind(job, "return_fuel")) {
					available = is_resident(job);
					if (available) {
						lua_getfield(L, job, "pending");
						const bool pending_matches =
								lua_istable(L, -1) &&
								(equals(-1, "carry_before", carried) ||
										equals(-1, "carry_after", carried));
						lua_pop(L, 1);
						if (pending_matches) {
							available = true;
						} else if (is_kind(job, "return_fuel")) {
							available = equals_text(job, "phase", "to_stock") &&
										equals(job, "item", carried);
						} else {
							const bool phase_nil = is_nil(job, "phase");
							available =
									((phase_nil ||
											 equals_text(job, "phase", "to_input")) &&
											equals(job, "input_item", carried)) ||
									((equals_text(job, "phase", "fuel_pickup") ||
											 equals_text(job, "phase", "to_fuel")) &&
											equals(job, "fuel_item", carried)) ||
									(equals_text(job, "phase", "to_stock") &&
											(equals(job, "output", carried) ||
													(truthy(job, "delivery_complete") &&
															carried_text.empty())));
						}
					}
				} else if (is_kind(job, "process")) {
					available = is_resident(job) && equals(job, "processed", carried);
				} else if (is_kind(job, "prepare_soil")) {
					available = is_resident(job) && carried_stack.count == 1 &&
								text_or_default_matches(job, "crop_seed",
										"farming:seed_wheat", carried_stack.name);
				} else if (is_kind(job, "clear_water")) {
					available = is_resident(job) &&
								(equals(job, "bucket_before", carried) ||
										equals(job, "bucket_after", carried) ||
										(!truthy(job, "bucket_before") &&
												text_or_default_matches(job, "tool_item",
														"bucket:bucket_empty",
														carried_stack.name)));
				} else if (is_kind(job, "replant")) {
					available = !truthy(job, "returning_seed") &&
								resident_optional(job) &&
								(equals(job, "seed_before", carried) ||
										(!truthy(job, "seed_before") &&
												equals_text(job, "sapling",
														carried_stack.name) &&
												carried_stack.count == 1));
				} else if (is_kind(job, "plant_wheat")) {
					available = !truthy(job, "returning_seed") &&
								resident_optional(job) &&
								((equals_text(job, "plant_phase", "prepared") &&
										 is_resident(job) &&
										 equals(job, "seed_before", carried)) ||
										(!truthy(job, "plant_phase") &&
												stack_is("farming:seed_wheat", 1)));
				} else if (is_kind(job, "plant_crop")) {
					available = !truthy(job, "returning_seed") && is_resident(job) &&
								((equals_text(job, "plant_phase", "prepared") &&
										 equals(job, "seed_before", carried)) ||
										(!truthy(job, "plant_phase") &&
												equals_text(job, "seed_name",
														carried_stack.name) &&
												carried_stack.count == 1));
				} else {
					available = false;
				}
			}
		} else if (available) {
			available = !is_kind(job, "gather") || is_resident(job) || !has_transfer;
			if (available && is_kind(job, "deliver") && truthy(job, "inventory_delivery"))
				available = is_resident(job) && has_deliverable_inventory;
			if (available && is_kind(job, "build") && truthy(job, "build_item"))
				available = !has_transfer &&
							equals_field(resident, "carried", job, "build_item");
			if (available && is_kind(job, "replant")) {
				const bool seed_before_nil = is_nil(job, "seed_before");
				available =
						(equals_text(job, "plant_phase", "committed") &&
								resident_optional(job) && !has_transfer) ||
						(!seed_before_nil && !has_transfer &&
								equals_field(resident, "carried", job, "seed_before")) ||
						(seed_before_nil && !has_transfer);
			}
			if (available && is_kind(job, "plant_wheat"))
				available = !truthy(job, "returning_seed") &&
							!truthy(job, "plant_phase") && !has_transfer &&
							stack_is("farming:seed_wheat", 1);
			if (available && is_kind(job, "plant_crop"))
				available = !truthy(job, "returning_seed") && !has_transfer &&
							((equals_text(job, "plant_phase", "committed") &&
									 carried_stack.empty()) ||
									(!truthy(job, "plant_phase") &&
											equals_text(job, "seed_name",
													carried_stack.name) &&
											carried_stack.count == 1));
		}
		lua_pop(L, 1);
		lua_pushboolean(L, available);
		lua_rawseti(L, results, i);
	}
	lua_remove(L, transfer);
	lua_remove(L, carried);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_job_state(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checknumber(L, 4);
	if (!lua_isnoneornil(L, 5) && lua_type(L, 5) != LUA_TNUMBER) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checktype(L, 6, LUA_TBOOLEAN);

	lua_newtable(L);
	const int result = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_job_dependency_state);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 4);
	if (lua_isnoneornil(L, 5))
		lua_pushnil(L);
	else
		lua_pushvalue(L, 5);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_pop(L, 2);
		lua_pushnil(L);
		return 1;
	}
	lua_setfield(L, result, "dependencies");

	if (lua_type(L, 7) == LUA_TUSERDATA && lua_type(L, 8) == LUA_TSTRING) {
		lua_pushcfunction(L, ModApiFmVillagePlanning::l_native_village_retry_states);
		lua_pushvalue(L, 7);
		lua_pushvalue(L, 8);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 4);
		if (lua_pcall(L, 5, 1, 0) == 0)
			lua_setfield(L, result, "retry");
		else
			lua_pop(L, 1);
	}

	if (lua_toboolean(L, 6)) {
		lua_pushcfunction(L, l_native_mob_job_cargo_state);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 3);
		if (lua_pcall(L, 3, 1, 0) != 0) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		lua_setfield(L, result, "cargo");
	}

	const std::size_t job_count = lua_objlen(L, 1);
	if (job_count > 512) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	std::vector<std::string> build_items;
	std::vector<std::size_t> build_job_indices;
	std::vector<std::size_t> cargo_job_indices;
	std::unordered_set<std::string> seen_items;
	int cargo_state_table = 0;
	if (lua_toboolean(L, 6)) {
		lua_getfield(L, result, "cargo");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		cargo_state_table = lua_gettop(L);
	}
	for (std::size_t i = 1; i <= job_count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, cargo_state_table ? 3 : 2);
			lua_pushnil(L);
			return 1;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "kind");
		const std::string_view kind = lua_type(L, -1) == LUA_TSTRING
											  ? std::string_view(lua_tostring(L, -1))
											  : std::string_view{};
		const bool is_build = kind == "build";
		lua_pop(L, 1);
		if (is_build) {
			bool resident_matches = true;
			for (const char *field : {"resident", "assigned_resident"}) {
				lua_getfield(L, job, field);
				resident_matches = resident_matches &&
								   (!lua_toboolean(L, -1) || lua_equal(L, -1, 3));
				lua_pop(L, 1);
			}
			if (resident_matches) {
				lua_getfield(L, job, "item");
				if (lua_type(L, -1) == LUA_TSTRING) {
					build_job_indices.push_back(i);
					size_t length = 0;
					const char *item = lua_tolstring(L, -1, &length);
					std::string name(item, length);
					if (seen_items.insert(name).second)
						build_items.push_back(std::move(name));
				}
				lua_pop(L, 1);
			}
		}
		if (cargo_state_table) {
			lua_rawgeti(L, cargo_state_table, static_cast<int>(i));
			const bool cargo_ready = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (cargo_ready && kind != "deliver") {
				bool resident_matches = true;
				for (const char *field : {"resident", "assigned_resident"}) {
					lua_getfield(L, job, field);
					resident_matches = resident_matches &&
									   (!lua_toboolean(L, -1) || lua_equal(L, -1, 3));
					lua_pop(L, 1);
				}
				if (resident_matches)
					cargo_job_indices.push_back(i);
			}
		}
		lua_pop(L, 1);
	}
	if (cargo_state_table)
		lua_pop(L, 1);
	lua_createtable(L, static_cast<int>(build_job_indices.size()), 0);
	for (std::size_t i = 0; i < build_job_indices.size(); ++i) {
		lua_pushinteger(L, static_cast<lua_Integer>(build_job_indices[i]));
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_setfield(L, result, "build_jobs");
	lua_createtable(L, static_cast<int>(cargo_job_indices.size()), 0);
	for (std::size_t i = 0; i < cargo_job_indices.size(); ++i) {
		lua_pushinteger(L, static_cast<lua_Integer>(cargo_job_indices[i]));
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_setfield(L, result, "cargo_jobs");
	lua_createtable(L, static_cast<int>(build_items.size()), 0);
	for (std::size_t i = 0; i < build_items.size(); ++i) {
		lua_pushlstring(L, build_items[i].data(), build_items[i].size());
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_setfield(L, result, "build_items");
	return 1;
}

int ModApiFmMob::l_native_mob_worker_has_usable_cargo_job(lua_State *L)
{
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TSTRING);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	const std::size_t job_count = lua_objlen(L, 1);
	if (job_count > 512 || lua_objlen(L, 2) != job_count || lua_objlen(L, 3) != job_count)
		return fail("invalid worker cargo job-state arrays");
	const std::size_t candidate_count = lua_objlen(L, 4);
	if (candidate_count > job_count)
		return fail("worker cargo candidate list is oversized");
	std::size_t previous_index = 0;
	for (std::size_t candidate = 1; candidate <= candidate_count; ++candidate) {
		lua_rawgeti(L, 4, static_cast<int>(candidate));
		const bool valid_index =
				lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) >= 1 &&
				lua_tonumber(L, -1) <= static_cast<lua_Number>(job_count) &&
				std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
		const std::size_t index =
				valid_index ? static_cast<std::size_t>(lua_tointeger(L, -1)) : 0;
		lua_pop(L, 1);
		if (!valid_index || index <= previous_index)
			return fail("invalid worker cargo candidate index");
		previous_index = index;
		lua_rawgeti(L, 3, static_cast<int>(index));
		const bool cargo_ready = lua_isboolean(L, -1) && lua_toboolean(L, -1);
		const bool cargo_state_valid = lua_isboolean(L, -1);
		lua_pop(L, 1);
		if (!cargo_state_valid)
			return fail("malformed worker cargo state");
		if (!cargo_ready)
			continue;
		lua_rawgeti(L, 1, static_cast<int>(index));
		if (!lua_istable(L, -1))
			return fail("invalid worker cargo job");
		const int job = lua_gettop(L);
		lua_getfield(L, job, "kind");
		const bool delivery = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "deliver";
		lua_pop(L, 1);
		bool resident_matches = !delivery;
		for (const char *field : {"resident", "assigned_resident"}) {
			lua_getfield(L, job, field);
			resident_matches =
					resident_matches && (!lua_toboolean(L, -1) || lua_equal(L, -1, 5));
			lua_pop(L, 1);
		}
		if (!resident_matches) {
			lua_pop(L, 1);
			continue;
		}
		// Keep the Lua policy callback ahead of retry/dependency checks, matching
		// the worker's existing order (the callback may enqueue a tool prerequisite).
		lua_pushvalue(L, 6);
		lua_pushvalue(L, job);
		if (lua_pcall(L, 1, 2, 0) != 0) {
			lua_pop(L, 2);
			return fail("worker cargo eligibility callback failed");
		}
		const bool eligible = lua_toboolean(L, -2) != 0;
		lua_pop(L, 2);
		if (eligible) {
			lua_rawgeti(L, 2, static_cast<int>(index));
			if (!lua_istable(L, -1))
				return fail("malformed worker dependency state");
			const int dependency = lua_gettop(L);
			lua_getfield(L, dependency, "retry_ready");
			const bool retry_ready = lua_isboolean(L, -1) && lua_toboolean(L, -1);
			const bool retry_valid = lua_isboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, dependency, "dependencies_ready");
			const bool dependencies_ready = lua_isboolean(L, -1) && lua_toboolean(L, -1);
			const bool dependencies_valid = lua_isboolean(L, -1);
			lua_pop(L, 2);
			if (!retry_valid || !dependencies_valid)
				return fail("malformed worker dependency readiness");
			if (retry_ready && dependencies_ready) {
				lua_pushboolean(L, true);
				return 1;
			}
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_has_needed_build_material(lua_State *L)
{
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TSTRING);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	const std::size_t job_count = lua_objlen(L, 1);
	if (job_count > 512 || lua_objlen(L, 2) != job_count)
		return fail("invalid worker build job-state arrays");
	const std::size_t candidate_count = lua_objlen(L, 3);
	if (candidate_count > job_count)
		return fail("worker build candidate list is oversized");
	std::size_t previous_index = 0;
	for (std::size_t candidate = 1; candidate <= candidate_count; ++candidate) {
		lua_rawgeti(L, 3, static_cast<int>(candidate));
		const bool valid_index =
				lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) >= 1 &&
				lua_tonumber(L, -1) <= static_cast<lua_Number>(job_count) &&
				std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
		const std::size_t index =
				valid_index ? static_cast<std::size_t>(lua_tointeger(L, -1)) : 0;
		lua_pop(L, 1);
		if (!valid_index || index <= previous_index)
			return fail("invalid worker build candidate index");
		previous_index = index;
		lua_rawgeti(L, 1, static_cast<int>(index));
		if (!lua_istable(L, -1))
			return fail("invalid worker build job");
		const int job = lua_gettop(L);
		lua_getfield(L, job, "kind");
		const bool is_build = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "build";
		lua_pop(L, 1);
		lua_getfield(L, job, "item");
		if (!is_build || lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 2);
			return fail("malformed worker build candidate");
		}
		size_t item_length = 0;
		const char *item = lua_tolstring(L, -1, &item_length);
		const std::string item_name(item, item_length);
		lua_pop(L, 1);
		bool resident_matches = true;
		for (const char *field : {"resident", "assigned_resident"}) {
			lua_getfield(L, job, field);
			resident_matches =
					resident_matches && (!lua_toboolean(L, -1) || lua_equal(L, -1, 5));
			lua_pop(L, 1);
		}
		if (!resident_matches) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, 4, item_name.c_str());
		const bool count_valid = lua_type(L, -1) == LUA_TNUMBER &&
								 lua_tonumber(L, -1) >= 0 &&
								 std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1);
		const bool has_material = count_valid && lua_tonumber(L, -1) > 0;
		lua_pop(L, 1);
		if (!count_valid) {
			lua_pop(L, 1);
			return fail("malformed worker inventory material count");
		}
		if (!has_material) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushvalue(L, 6);
		lua_pushvalue(L, job);
		if (lua_pcall(L, 1, 2, 0) != 0) {
			lua_pop(L, 2);
			return fail("worker build eligibility callback failed");
		}
		const bool eligible = lua_toboolean(L, -2) != 0;
		lua_pop(L, 2);
		if (eligible) {
			lua_rawgeti(L, 2, static_cast<int>(index));
			if (!lua_istable(L, -1))
				return fail("malformed worker dependency state");
			lua_getfield(L, -1, "dependencies_ready");
			const bool dependencies_valid = lua_isboolean(L, -1);
			const bool dependencies_ready = lua_toboolean(L, -1) != 0;
			lua_pop(L, 2);
			if (!dependencies_valid)
				return fail("malformed worker dependency readiness");
			if (dependencies_ready) {
				lua_pushboolean(L, true);
				return 1;
			}
		}
		lua_pop(L, 1);
	}
	lua_pushboolean(L, false);
	return 1;
}
