// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <string>
#include <string_view>

namespace
{
bool callCoreBuilderMaterial(lua_State *L, int api, int village, int village_id, int job)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_builder_has_material");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, api);
	lua_pushvalue(L, village);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, job);
	lua_call(L, 4, 1);
	const bool result = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return result;
}

bool callApi(lua_State *L, int api, const char *name, int arguments, int results)
{
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, arguments + 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}
} // namespace

int ModApiFmMob::l_native_mob_plan_build_processing_dependency(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_istable(L, 6)) {
		lua_pushnil(L);
		lua_pushboolean(L, false);
		return 2;
	}
	luaL_checkstack(L, 32, "build processing dependency stack");
	const int api = 1, village = 2, village_id = 3, bills = 4, available = 5,
			  production_tools = 6;
	lua_getfield(L, village, "setup_actor");
	const int setup_actor = lua_gettop(L);
	lua_getfield(L, village, "jobs");
	const int jobs = lua_istable(L, -1) ? lua_gettop(L) : 0;
	bool waiting = false;
	for (std::size_t bill_index = 1, bill_count = lua_objlen(L, bills);
			bill_index <= bill_count; ++bill_index) {
		lua_rawgeti(L, bills, static_cast<lua_Integer>(bill_index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int bill = lua_gettop(L);
		lua_getfield(L, bill, "actor");
		const bool active_bill = lua_equal(L, -1, setup_actor);
		lua_pop(L, 1);
		if (!active_bill) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushnil(L);
		while (lua_next(L, bill)) {
			const int iteration_top = lua_gettop(L);
			const bool output_key = lua_type(L, -2) == LUA_TSTRING &&
									std::string_view(lua_tostring(L, -2)) != "actor" &&
									std::string_view(lua_tostring(L, -2)) != "project";
			const bool positive =
					lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) > 0;
			if (output_key && positive) {
				const std::string output(lua_tostring(L, -2));
				bool supplied = false;
				if (jobs) {
					lua_getfield(L, bill, "project");
					const int project = lua_gettop(L);
					for (std::size_t i = 1, count = lua_objlen(L, jobs); i <= count;
							++i) {
						lua_rawgeti(L, jobs, static_cast<lua_Integer>(i));
						if (!lua_istable(L, -1)) {
							lua_pop(L, 1);
							continue;
						}
						const int job = lua_gettop(L);
						lua_getfield(L, job, "kind");
						const bool build =
								lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "build";
						lua_pop(L, 1);
						lua_getfield(L, job, "project");
						const bool same_project = lua_equal(L, -1, project);
						lua_pop(L, 1);
						lua_getfield(L, job, "item");
						const bool same_output =
								lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == output;
						lua_pop(L, 1);
						if (build && same_project && same_output &&
								callCoreBuilderMaterial(L, api, village, village_id, job))
							supplied = true;
						lua_pop(L, 1);
						if (supplied)
							break;
					}
					lua_pop(L, 1);
				}
				bool has_slot = false;
				if (!supplied) {
					lua_pushvalue(L, village_id);
					lua_getfield(L, bill, "actor");
					lua_pushlstring(L, output.data(), output.size());
					if (callApi(L, api, "find_unreserved_stockpile_slot", 3, 1)) {
						has_slot = !lua_isnil(L, -1);
						lua_pop(L, 1);
					}
				}
				if (!supplied && !has_slot) {
					lua_getfield(L, production_tools, "recipes_for_output");
					if (lua_isfunction(L, -1)) {
						lua_pushlstring(L, output.data(), output.size());
						lua_pushvalue(L, village);
						lua_call(L, 2, 1);
					} else {
						lua_pop(L, 1);
						lua_pushnil(L);
					}
					if (lua_istable(L, -1)) {
						const int recipes = lua_gettop(L);
						bool has_partial = false;
						for (std::size_t r = 1, count = lua_objlen(L, recipes);
								r <= count; ++r) {
							lua_rawgeti(L, recipes, static_cast<lua_Integer>(r));
							if (!lua_istable(L, -1)) {
								lua_pop(L, 1);
								continue;
							}
							const int inputs = lua_gettop(L);
							bool enough = true, has_ingredient = false;
							lua_pushnil(L);
							while (lua_next(L, inputs)) {
								if (lua_type(L, -2) == LUA_TSTRING &&
										lua_isnumber(L, -1)) {
									const lua_Number required = lua_tonumber(L, -1);
									lua_getfield(L, available, lua_tostring(L, -2));
									const lua_Number have = lua_tonumber(L, -1);
									lua_pop(L, 1);
									if (have > 0)
										has_ingredient = true;
									if (have < required)
										enough = false;
								}
								lua_pop(L, 1);
							}
							if (enough) {
								lua_pushvalue(L, inputs);
								lua_pushlstring(L, output.data(), output.size());
								const bool found_recipe =
										callApi(L, api, "find_processing_recipe", 2, 1);
								if (found_recipe && !lua_isnil(L, -1)) {
									const int recipe = lua_gettop(L);
									lua_pushvalue(L, village_id);
									lua_getfield(L, bill, "actor");
									lua_pushvalue(L, recipe);
									if (callApi(L, api, "queue_processing", 3, 1) &&
											!lua_isnil(L, -1)) {
										const int process = lua_gettop(L);
										lua_getfield(
												L, api, "link_existing_job_prerequisite");
										if (lua_isfunction(L, -1) && jobs) {
											for (std::size_t j = 1,
															 n = lua_objlen(L, jobs);
													j <= n; ++j) {
												lua_rawgeti(L, jobs,
														static_cast<lua_Integer>(j));
												if (!lua_istable(L, -1)) {
													lua_pop(L, 1);
													continue;
												}
												const int job = lua_gettop(L);
												lua_getfield(L, job, "kind");
												const bool build =
														lua_type(L, -1) == LUA_TSTRING &&
														std::string_view(lua_tostring(
																L, -1)) == "build";
												lua_pop(L, 1);
												lua_getfield(L, job, "actor");
												const bool actor_matches =
														lua_equal(L, -1, setup_actor);
												lua_pop(L, 1);
												lua_getfield(L, job, "item");
												const bool item_matches =
														lua_type(L, -1) == LUA_TSTRING &&
														std::string_view(lua_tostring(
																L, -1)) == output;
												lua_pop(L, 1);
												lua_getfield(L, job, "build_item");
												const bool has_build_item =
														!lua_isnil(L, -1);
												lua_pop(L, 1);
												if (build && actor_matches &&
														item_matches && !has_build_item) {
													lua_pushvalue(L, village_id);
													lua_getfield(L, job, "id");
													lua_pushvalue(L, process);
													lua_call(L, 3, 1);
													lua_pop(L, 1);
												}
												lua_pop(L, 1);
											}
										} else
											lua_pop(L, 1);
										lua_pushvalue(L, process);
										lua_pushboolean(L, waiting);
										return 2;
									}
									lua_pop(L, 1);
								}
								if (found_recipe && lua_isnil(L, -1))
									lua_pop(L, 1);
							} else if (has_ingredient) {
								has_partial = true;
							}
							lua_pop(L, 1);
						}
						waiting = waiting || has_partial;
					}
					lua_pop(L, 1);
				}
			}
			lua_settop(L, iteration_top);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	lua_pushboolean(L, waiting);
	return 2;
}
